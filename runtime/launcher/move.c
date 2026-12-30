#include "move.h"

#include <string.h>

#include <SDL3/SDL.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "system_tools.h"

/* What has to stay free beside the copy. */
enum { SPARE_MB = 64 };

static SDL_AtomicInt state, cancelled;
/* In kilobytes, so that they fit. */
static SDL_AtomicInt copied, all;
static Sint64 bytes_copied;
static SDL_Thread *thread;
static char from[1100], to[1100], draft[1100], error[1400];

static bool exists(const char *path)
{
    return SDL_GetPathInfo(path, NULL);
}

/* The copy has this name until it is whole. */
static void draft_of(const char *path, char *out, size_t room)
{
    SDL_snprintf(out, room, "%s.new", path);
}

static SDL_EnumerationResult SDLCALL find_any(void *found, const char *in, const char *name)
{
    (void)in;
    (void)name;
    *(bool *)found = true;
    return SDL_ENUM_SUCCESS;
}

bool move_is_free(const char *path)
{
    SDL_PathInfo info;
    bool found = false;

    if (!SDL_GetPathInfo(path, &info))
        return true;
    return info.type == SDL_PATHTYPE_DIRECTORY && SDL_EnumerateDirectory(path, find_any, &found) && !found;
}

bool move_can_write(const char *path)
{
    char probe[1100];

    draft_of(path, probe, sizeof probe);
    remove_tree(probe);
    return SDL_CreateDirectory(probe) && SDL_RemovePath(probe);
}

/* ---- on the thread ---- */

static bool goes_on(Sint64 now)
{
    SDL_SetAtomicInt(&copied, (int)(now >> 10));
    return !SDL_GetAtomicInt(&cancelled);
}

/* With its times: those of the saved games are shown. */
#ifdef _WIN32
static DWORD CALLBACK on_part(LARGE_INTEGER size, LARGE_INTEGER done, LARGE_INTEGER stream_size, LARGE_INTEGER stream_done, DWORD stream,
                              DWORD reason, HANDLE source, HANDLE target, LPVOID unused)
{
    (void)size, (void)stream_size, (void)stream_done, (void)stream, (void)reason, (void)source, (void)target, (void)unused;
    return goes_on(bytes_copied + done.QuadPart) ? PROGRESS_CONTINUE : PROGRESS_CANCEL;
}

static bool copy_file(const char *file, const char *copy)
{
    wchar_t *source = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", file, strlen(file) + 1);
    wchar_t *target = (wchar_t *)SDL_iconv_string("UTF-16LE", "UTF-8", copy, strlen(copy) + 1);
    const bool good = source && target && CopyFileExW(source, target, on_part, NULL, NULL, 0);

    if (!good)
        SDL_SetError("Windows error %lu", GetLastError());
    SDL_free(source);
    SDL_free(target);
    return good;
}
#else
static bool copy_file(const char *file, const char *copy)
{
    static char part[1 << 20];
    const int in = open(file, O_RDONLY);
    struct stat about;
    Sint64 done = 0;
    ssize_t size = -1;
    int out = -1;
    bool good;

    if (in >= 0 && !fstat(in, &about))
        out = open(copy, O_WRONLY | O_CREAT | O_TRUNC, (about.st_mode & 0777) | S_IWUSR);
    while (out >= 0 && goes_on(bytes_copied + done) && (size = read(in, part, sizeof part)) > 0) {
        errno = ENOSPC;
        if (write(out, part, (size_t)size) != size)
            break;
        done += size;
    }
    good = !size;
    if (!good)
        SDL_SetError("%s", strerror(errno));
    if (out >= 0) {
#ifdef __APPLE__
        const struct timespec times[2] = { about.st_atimespec, about.st_mtimespec };
#else
        const struct timespec times[2] = { about.st_atim, about.st_mtim };
#endif
        /* Not every drive keeps them. */
        futimens(out, times);
        if (close(out) && good)
            good = SDL_SetError("%s", strerror(errno));
    }
    if (in >= 0)
        close(in);
    return good;
}
#endif

/* Without a target it only counts. */
typedef struct { const char *target; Sint64 bytes; } Copy;
static bool copy_tree(const char *source, Copy *copy);

static SDL_EnumerationResult SDLCALL copy_one(void *data, const char *in, const char *name)
{
    Copy *copy = data, inside = { NULL, 0 };
    char source[1600], target[1600];
    bool good;

    SDL_snprintf(source, sizeof source, "%s%s", in, name);
    if (copy->target) {
        SDL_snprintf(target, sizeof target, "%s/%s", copy->target, name);
        inside.target = target;
    }
    good = copy_tree(source, &inside);
    copy->bytes += inside.bytes;
    return good ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
}

static bool failed_at(const char *path)
{
    if (!error[0])
        SDL_snprintf(error, sizeof error, "%s: %s", path, SDL_GetError());
    return false;
}

static bool copy_tree(const char *source, Copy *copy)
{
    SDL_PathInfo info, made;

    if (SDL_GetAtomicInt(&cancelled))
        return false;
    /* A link that leads nowhere now may lead somewhere again, and would be gone with the old folder. */
    if (!SDL_GetPathInfo(source, &info))
        return failed_at(source);
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        if (copy->target && !SDL_CreateDirectory(copy->target))
            return failed_at(copy->target);
        return SDL_EnumerateDirectory(source, copy_one, copy) || failed_at(source);
    }
    copy->bytes = (Sint64)info.size;
    if (!copy->target)
        return true;
    if (info.type != SDL_PATHTYPE_FILE || !copy_file(source, copy->target))
        return failed_at(source);
    if (!SDL_GetPathInfo(copy->target, &made) || made.size != info.size) {
        SDL_SetError("the copy is not whole");
        return failed_at(source);
    }
    bytes_copied += copy->bytes;
    return true;
}

static MoveState copy_over(void)
{
    Copy count = { NULL, 0 }, copy = { draft, 0 };
    char parent[1100], *end;
    Sint64 room;

    if (!copy_tree(from, &count))
        return MOVE_FAILED;
    SDL_SetAtomicInt(&all, (int)(count.bytes >> 10));
    SDL_strlcpy(parent, to, sizeof parent);
    if ((end = SDL_max(strrchr(parent, '/'), strrchr(parent, '\\'))) != NULL)
        end[1] = 0;
    room = free_space(parent);
    if (room >= 0 && room < count.bytes + ((Sint64)SPARE_MB << 20))
        return MOVE_NO_ROOM;
    remove_tree(draft);
    bytes_copied = 0;
    if (!copy_tree(from, &copy))
        return MOVE_FAILED;
#ifndef _WIN32
    /* A drive that is pulled out right afterwards has it all. */
    sync();
#endif
    return SDL_RenamePath(draft, to) || failed_at(to) ? MOVE_DONE : MOVE_FAILED;
}

static int SDLCALL move_all(void *unused)
{
    MoveState result = MOVE_DONE;

    (void)unused;
    if (!move_is_free(to)) {
        SDL_SetError("something is there already");
        failed_at(to);
        result = MOVE_FAILED;
    } else {
        /* An empty folder, or nothing. */
        SDL_RemovePath(to);
        /* Another drive needs a copy, and so does a folder that a program on Windows has open. */
        if (!SDL_RenamePath(from, to)) {
            result = copy_over();
            if (result == MOVE_DONE)
                remove_tree(from);
            else
                remove_tree(draft);
        }
    }
    if (result == MOVE_FAILED && SDL_GetAtomicInt(&cancelled))
        result = MOVE_CANCELLED;
    SDL_SetAtomicInt(&state, result);
    return 0;
}

/* ---- */

void move_start(const char *source, const char *target)
{
    if (move_state() == MOVE_RUNS)
        return;
    SDL_strlcpy(from, source, sizeof from);
    SDL_strlcpy(to, target, sizeof to);
    draft_of(to, draft, sizeof draft);
    error[0] = 0;
    SDL_SetAtomicInt(&copied, 0);
    SDL_SetAtomicInt(&all, 0);
    SDL_SetAtomicInt(&cancelled, 0);
    SDL_SetAtomicInt(&state, MOVE_RUNS);
    thread = SDL_CreateThread(move_all, "move", NULL);
    if (!thread) {
        failed_at(from);
        SDL_SetAtomicInt(&state, MOVE_FAILED);
    }
}

MoveState move_state(void)
{
    const MoveState now = (MoveState)SDL_GetAtomicInt(&state);

    if (thread && now != MOVE_RUNS) {
        SDL_WaitThread(thread, NULL);
        thread = NULL;
    }
    return now;
}

void move_cancel(void)
{
    SDL_SetAtomicInt(&cancelled, 1);
}

float move_progress(int *done_mb, int *all_mb)
{
    const int now = SDL_GetAtomicInt(&copied), whole = SDL_GetAtomicInt(&all);

    *done_mb = now >> 10;
    *all_mb = whole >> 10;
    return whole > 0 ? SDL_min((float)now / (float)whole, 1.0f) : 0;
}

const char *move_error(void)
{
    return error;
}

void move_close(void)
{
    move_cancel();
    SDL_WaitThread(thread, NULL);
    thread = NULL;
}
