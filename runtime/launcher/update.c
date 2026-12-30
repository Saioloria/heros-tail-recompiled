#include "update.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "../folders.h"
#include "../log.h"
#include "../settings.h"
#include "../version.h"
#include "system_tools.h"

/* The notes of each release end with "<!-- build sha=abc1234 time=1766248061 version=v0.1.0 -->", which the CI writes.
 * Newer is what was committed later than this program's own commit. */
#define RELEASES "https://api.github.com/repos/fthomys/heros-tail-recompiled/releases"
#define PROJECT "https://github.com/fthomys/heros-tail-recompiled/"
#define PROGRAM "heros-tail-recompiled"

static SDL_AtomicInt state, cancelled;
static SDL_Thread *thread;
static UpdateChannel channel;
static char folder[1100];       /* for what is downloaded */
static char version[96], page[400], address[1200], file[1400], checksum[65], error[600];
static Sint64 size;

static void fail(const char *why, const char *detail)
{
    if (SDL_GetAtomicInt(&cancelled)) {
        log_line(LOG_INFO, "update", "cancelled");
        SDL_SetAtomicInt(&state, UPDATE_CANCELLED);
        return;
    }
    SDL_snprintf(error, sizeof error, "%s%s%s", why, detail && *detail ? ": " : "", detail ? detail : "");
    log_line(LOG_WARN, "update", "%s", error);
    SDL_SetAtomicInt(&state, UPDATE_FAILED);
}

static bool exists(const char *path)
{
    return SDL_GetPathInfo(path, NULL);
}

/* A stand-in for GitHub, for tests. */
static const char *stand_in(void)
{
    const char *url = SDL_getenv("HT_UPDATE_URL");

    return url && *url ? url : NULL;
}

/* From version.txt, which tools/package.py puts beside the program. */
static const char *package_version(void)
{
    static char found[96];
    static bool read;
    char path[1200], *text;

    if (read)
        return found;
    read = true;
    SDL_snprintf(path, sizeof path, "%sversion.txt", SDL_GetBasePath());
    text = exists(path) ? SDL_LoadFile(path, NULL) : NULL;
    if (text) {
        SDL_strlcpy(found, text, sizeof found);
        found[strcspn(found, "\r\n")] = 0;
        SDL_free(text);
    }
    return found;
}

/* A tag with a hyphen, such as v0.2.0-rc1, is not a stable version. */
static bool is_stable(const char *name)
{
    return name[0] == 'v' && !strchr(name, '-');
}

/* It puts every release in place itself, and a second updater would change files under it. */
static bool by_recomplauncher(void)
{
    const char *set = SDL_getenv("RECOMPLAUNCHER");

    return set && !strcmp(set, "1");
}

bool update_packaged(void)
{
    const char *name = package_version();

    if (by_recomplauncher())
        return false;
    return stand_in() || name[0] == 'v' || !strncmp(name, "nightly", 7);
}

UpdateChannel update_channel(void)
{
    const int chosen = setting(SETTING_UPDATES);

    if (!update_packaged())
        return UPDATES_OFF;
    if (chosen != UPDATES_AS_PACKAGE)
        return (UpdateChannel)chosen;
    return is_stable(package_version()) ? UPDATES_STABLE : UPDATES_NIGHTLY;
}

#if !defined(_WIN32) && !defined(__APPLE__)
/* The folder of an unpacked tar.gz, and the one in it where the new version is unpacked. */
static void package_folders(char *now, char *fresh, size_t room)
{
    SDL_strlcpy(now, SDL_GetBasePath(), room);
    for (size_t length = strlen(now); length > 1 && now[length - 1] == '/'; length--)
        now[length - 1] = 0;
    SDL_snprintf(fresh, room, "%s/.update", now);
}

/* Versions up to v0.1.4 changed places with the whole folder and left theirs beside the new one. */
static void remove_whole_folders(const char *now)
{
    const char *name = strrchr(now, '/') ? strrchr(now, '/') + 1 : now;
    char path[1300], inside[1400];

    SDL_snprintf(path, sizeof path, "%.*s.%s.new", (int)(name - now), now, name);
    remove_tree(path);
    SDL_snprintf(path, sizeof path, "%s.old", now);
    SDL_snprintf(inside, sizeof inside, "%s/version.txt", path);
    if (!exists(inside))
        return;
    /* Somebody who updates by hand may have called it that, with everything of theirs in it. */
    SDL_snprintf(inside, sizeof inside, "%s/" PORTABLE, path);
    if (!exists(inside))
        remove_tree(path);
}
#endif

static const char *package_suffix(void)
{
#if defined(__aarch64__) || defined(_M_ARM64)
#define MACHINE "arm64"
#else
#define MACHINE "x86_64"
#endif
#ifdef _WIN32
    return "-windows-" MACHINE "-setup.exe";
#elif defined(__APPLE__)
    return "-macos-" MACHINE ".dmg";
#else
    return program_appimage() ? "-linux-" MACHINE ".AppImage" : "-linux-" MACHINE ".tar.gz";
#endif
}

#ifndef _WIN32
static bool writable_parent(const char *path)
{
    char parent[1300], *end;

    SDL_strlcpy(parent, path, sizeof parent);
    end = strrchr(parent, '/');
    if (!end)
        return access(".", W_OK) == 0;
    *end = 0;
    return access(*parent ? parent : "/", W_OK) == 0;
}
#endif

bool update_possible(void)
{
#ifdef _WIN32
    char path[1200];

    /* The installer leaves its counterpart beside the program, a zip has none. */
    SDL_snprintf(path, sizeof path, "%sunins000.exe", SDL_GetBasePath());
    return stand_in() || exists(path);
#elif defined(__APPLE__)
    char app[1200];

    return program_app(app, sizeof app) && writable_parent(app);
#else
    char now[1200], fresh[1200];

    if (program_appimage())
        return writable_parent(program_appimage());
    package_folders(now, fresh, sizeof now);
    return access(now, W_OK) == 0;
#endif
}

/* Until it ends or the update is cancelled. */
static bool run(const char *const *arguments)
{
    return tool_run(arguments, &cancelled);
}

#ifndef __APPLE__
static bool start_alone(const char *const *arguments)
{
    SDL_Process *process = tool_launch(arguments, true);

    SDL_DestroyProcess(process);
    return process != NULL;
}
#endif

static bool fetch(const char *from, const char *to, const char *accept)
{
    char why[400] = "";
    const Fetched result = tool_fetch(from, to, accept, &cancelled, why, sizeof why);

    if (result != FETCHED)
        fail(result == FETCH_FAILED ? "GitHub cannot be reached" : "The download did not start", why);
    return result == FETCHED;
}

static const char *blanks(const char *at)
{
    return at + strspn(at, " \t\r\n");
}

/* Behind a value; NULL where the text ends before it does. */
static const char *json_end(const char *at)
{
    int depth = 0;

    do {
        at = blanks(at);
        if (*at == '"') {
            for (at++; *at != '"'; at++) {
                if (*at == '\\')
                    at++;
                if (!*at)
                    return NULL;
            }
            at++;
        } else if (*at == '{' || *at == '[') {
            depth++;
            at++;
        } else if (*at == '}' || *at == ']') {
            depth--;
            at++;
        } else if (*at == ',' || *at == ':') {
            at++;
        } else if (*at) {
            at += strcspn(at, ",:{}[]\" \t\r\n");
        } else {
            return NULL;
        }
    } while (depth > 0);
    return at;
}

static const char *json_member(const char *object, const char *name)
{
    const size_t length = strlen(name);

    object = object ? blanks(object) : "";
    while (*object == '{' || *object == ',') {
        const char *key = blanks(object + 1), *end = *key == '"' ? json_end(key) : NULL, *value;

        if (!end)
            return NULL;
        value = blanks(end);
        if (*value != ':')
            return NULL;
        value = blanks(value + 1);
        if ((size_t)(end - key) == length + 2 && !strncmp(key + 1, name, length))
            return value;
        end = json_end(value);
        object = end ? blanks(end) : "";
    }
    return NULL;
}

/* A text without escapes, as names, addresses and checksums are. */
static bool json_text(const char *value, char *out, size_t room)
{
    const size_t length = value && *value == '"' ? strcspn(value + 1, "\"\\") : 0;

    if (!length || value[1 + length] != '"' || length >= room)
        return false;
    SDL_strlcpy(out, value + 1, length + 1);
    return true;
}

static bool read_asset(const char *asset)
{
    const char *suffix = package_suffix();
    char name[200], digest[80];
    const char *bytes = json_member(asset, "size");

    /* The name becomes a file in our folder. */
    if (!json_text(json_member(asset, "name"), name, sizeof name) || strlen(name) < strlen(suffix)
        || strcmp(name + strlen(name) - strlen(suffix), suffix) || strpbrk(name, "/\\:"))
        return false;
    if (!json_text(json_member(asset, "browser_download_url"), address, sizeof address)
        || (!stand_in() && strncmp(address, PROJECT, strlen(PROJECT)))
        || !json_text(json_member(asset, "digest"), digest, sizeof digest) || strncmp(digest, "sha256:", 7) || !bytes) {
        address[0] = 0;
        return false;
    }
    SDL_strlcpy(checksum, digest + 7, sizeof checksum);
    size = SDL_strtoll(bytes, NULL, 10);
    SDL_snprintf(file, sizeof file, "%s%s", folder, name);
    return true;
}

static bool read_release(const char *release)
{
    const char *notes = json_member(release, "body"), *end = notes ? json_end(notes) : NULL, *mark = NULL;
    const char *assets = json_member(release, "assets");
    char commit[48] = "";
    long long when = 0;

    version[0] = address[0] = page[0] = 0;
    for (const char *at = notes; end && (at = strstr(at, "build sha=")) && at < end; at++)
        mark = at;
    if (!mark || sscanf(mark, "build sha=%47s time=%lld version=%95s", commit, &when, version) != 3) {
        fail("The release does not say which build it is", NULL);
        return false;
    }
    if (!json_text(json_member(release, "html_url"), page, sizeof page) || strncmp(page, PROJECT, strlen(PROJECT)))
        SDL_strlcpy(page, PROJECT "releases", sizeof page);
    while (assets && (*assets == '[' || *assets == ',')) {
        assets = blanks(assets + 1);
        if (*assets != '{' || read_asset(assets))
            break;
        assets = json_end(assets);
        assets = assets ? blanks(assets) : NULL;
    }
    log_line(LOG_INFO, "update", "%s offers %s (%s), this is %s", channel == UPDATES_NIGHTLY ? "nightly" : "stable", version,
             commit, version_revision());
    SDL_SetAtomicInt(&state, address[0] && when > version_committed() ? UPDATE_OFFERED : UPDATE_NONE);
    return true;
}

static int SDLCALL look(void *unused)
{
    char url[500], answer[1200], *text;

    (void)unused;
    SDL_snprintf(url, sizeof url, "%s/%s", stand_in() ? stand_in() : RELEASES,
                 channel == UPDATES_NIGHTLY ? "tags/nightly" : "latest");
    SDL_snprintf(answer, sizeof answer, "%srelease.json", folder);
    if (!fetch(url, answer, "application/vnd.github+json"))
        return 0;
    text = SDL_LoadFile(answer, NULL);
    SDL_RemovePath(answer);
    if (text)
        read_release(text);
    else
        fail("GitHub's answer cannot be read", SDL_GetError());
    SDL_free(text);
    return 0;
}

void update_tidy(const char *user_dir)
{
    SDL_snprintf(folder, sizeof folder, "%s/update/", user_dir);
#if !defined(_WIN32) && !defined(__APPLE__)
    if (update_packaged()) {
        char now[1200], fresh[1200], path[1300];

        if (program_appimage()) {
            SDL_snprintf(path, sizeof path, "%s.old", program_appimage());
            SDL_RemovePath(path);
        } else {
            package_folders(now, fresh, sizeof now);
            remove_tree(fresh);
            remove_whole_folders(now);
        }
    }
#endif
    if (update_packaged() && exists(folder))
        remove_tree(folder);
}

#ifdef _WIN32
static bool install(void)
{
    char into[1200];
    const char *const arguments[] = { file, "/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-", "/CLOSEAPPLICATIONS",
                                      into, "/RELAUNCH=1", NULL };

    SDL_snprintf(into, sizeof into, "/DIR=%s", SDL_GetBasePath());
    into[strlen(into) - 1] = 0;
    if (!start_alone(arguments))
        fail("The installer does not start", SDL_GetError());
    return SDL_GetAtomicInt(&state) == UPDATE_INSTALLING;
}
#elif defined(__APPLE__)
static SDL_EnumerationResult SDLCALL find_app(void *found, const char *in, const char *name)
{
    const size_t length = strlen(name);

    if (length < 5 || strcmp(name + length - 4, ".app"))
        return SDL_ENUM_CONTINUE;
    SDL_snprintf(found, 1400, "%s%s", in, name);
    return SDL_ENUM_SUCCESS;
}

static bool install(void)
{
    char now[1200], volume[1200], app[1400] = "", fresh[1300], old[1300], inside[1500];
    bool copied;

    if (!program_app(now, sizeof now)) {
        fail("This program is not inside an app", NULL);
        return false;
    }
    SDL_snprintf(volume, sizeof volume, "%svolume", folder);
    SDL_snprintf(fresh, sizeof fresh, "%s.new", now);
    SDL_snprintf(old, sizeof old, "%s.old", now);
    SDL_CreateDirectory(volume);
    remove_tree(fresh);
    remove_tree(old);
    run((const char *const[]){ "hdiutil", "attach", "-quiet", "-nobrowse", "-readonly", "-noautoopen", "-mountpoint",
                               volume, file, NULL });
    SDL_EnumerateDirectory(volume, find_app, app);
    copied = app[0] && run((const char *const[]){ "ditto", app, fresh, NULL });
    run((const char *const[]){ "hdiutil", "detach", "-quiet", volume, NULL });
    SDL_snprintf(inside, sizeof inside, "%s/Contents/MacOS/" PROGRAM, fresh);
    if (!copied || !exists(inside)) {
        fail("The download cannot be opened", NULL);
        return false;
    }
    if (rename(now, old) || rename(fresh, now)) {
        /* Back to the old one, or the player would be left with none. */
        rename(old, now);
        fail("The app cannot be replaced", now);
        return false;
    }
    remove_tree(old);
    /* Nothing of the environment reaches what `open` starts. */
    return run((const char *const[]){ "open", "-n", now, "--args", "--user-dir", SDL_getenv("HT_USER_DIR"), "--home",
                                      SDL_getenv("HT_LAUNCHER_HOME"), NULL });
}
#else
static bool cannot_replace(const char *what)
{
    fail("The program cannot be replaced", what);
    return false;
}

/* What is at the top of the package. */
typedef struct { char names[32][128]; int count; } Entries;

static SDL_EnumerationResult SDLCALL take_name(void *data, const char *in, const char *name)
{
    Entries *entries = data;

    (void)in;
    if (entries->count == (int)SDL_arraysize(entries->names) || strlen(name) >= sizeof entries->names[0])
        return SDL_ENUM_FAILURE;
    SDL_strlcpy(entries->names[entries->count++], name, sizeof entries->names[0]);
    return SDL_ENUM_CONTINUE;
}

static bool change_place(const char *from, const char *to, const char *name)
{
    char source[1500], target[1500];

    SDL_snprintf(source, sizeof source, "%s/%s", from, name);
    SDL_snprintf(target, sizeof target, "%s/%s", to, name);
    return !exists(source) || !rename(source, target);
}

/* Piece by piece, so that whatever else is in the folder, such as the player's own files, is never touched. */
static bool replace_pieces(const char *now, const char *inside, const char *old)
{
    Entries entries = { .count = 0 };
    int done = 0;
    bool good = SDL_CreateDirectory(old) && SDL_EnumerateDirectory(inside, take_name, &entries);

    while (good && done < entries.count) {
        const char *name = entries.names[done++];

        good = change_place(now, old, name) && change_place(inside, now, name);
    }
    if (good)
        return true;
    /* Back to the old one, or the player would be left with half of each. */
    while (done-- > 0) {
        char path[1500];

        SDL_snprintf(path, sizeof path, "%s/%s", old, entries.names[done]);
        if (!exists(path))
            continue;
        change_place(now, inside, entries.names[done]);
        change_place(old, now, entries.names[done]);
    }
    return cannot_replace(now);
}

static bool install(void)
{
    char now[1200], fresh[1200], old[1300], program[1400], inside[1300];

    if (program_appimage()) {
        const char *image = program_appimage();

        SDL_snprintf(old, sizeof old, "%s.old", image);
        if (chmod(file, 0755)) {
            fail("The download cannot be made a program", NULL);
            return false;
        }
        if (rename(image, old) || rename(file, image)) {
            rename(old, image);
            return cannot_replace(image);
        }
        SDL_strlcpy(program, image, sizeof program);
    } else {
        package_folders(now, fresh, sizeof now);
        remove_tree(fresh);
        SDL_CreateDirectory(fresh);
        SDL_snprintf(inside, sizeof inside, "%s/" PROGRAM, fresh);
        SDL_snprintf(old, sizeof old, "%s/old", fresh);
        SDL_snprintf(program, sizeof program, "%s/" PROGRAM, inside);
        if (!run((const char *const[]){ "tar", "-xzf", file, "-C", fresh, NULL }) || !exists(program)) {
            fail("The download cannot be unpacked", NULL);
            return false;
        }
        if (!replace_pieces(now, inside, old))
            return false;
        SDL_snprintf(program, sizeof program, "%s/" PROGRAM, now);
    }
    /* Should this fail, the new one is in its place all the same. */
    start_alone((const char *const[]){ program, NULL });
    return true;
}
#endif

static int SDLCALL load_and_install(void *unused)
{
    (void)unused;
    if (!fetch(address, file, "application/octet-stream"))
        return 0;
    if (!file_has_sha256(file, checksum)) {
        SDL_RemovePath(file);
        fail("The download is damaged", NULL);
        return 0;
    }
    SDL_SetAtomicInt(&state, UPDATE_INSTALLING);
    log_line(LOG_INFO, "update", "putting %s in place", version);
    if (install())
        SDL_SetAtomicInt(&state, UPDATE_RESTART);
    return 0;
}

static void in_background(SDL_ThreadFunction work, UpdateState now)
{
    SDL_CreateDirectory(folder);
    SDL_SetAtomicInt(&cancelled, 0);
    SDL_SetAtomicInt(&state, now);
    thread = SDL_CreateThread(work, "update", NULL);
    if (!thread)
        fail("No thread", SDL_GetError());
}

static bool works(UpdateState now)
{
    return now == UPDATE_LOOKING || now == UPDATE_LOADING || now == UPDATE_INSTALLING;
}

UpdateState update_state(void)
{
    const UpdateState now = (UpdateState)SDL_GetAtomicInt(&state);

    if (thread && !works(now)) {
        SDL_WaitThread(thread, NULL);
        thread = NULL;
    }
    return now;
}

static void stop(void)
{
    if (!thread)
        return;
    if (SDL_GetAtomicInt(&state) != UPDATE_INSTALLING)
        SDL_SetAtomicInt(&cancelled, 1);
    SDL_WaitThread(thread, NULL);
    thread = NULL;
}

void update_look(const char *user_dir)
{
    if (works(update_state())) {
        if (SDL_GetAtomicInt(&state) != UPDATE_LOOKING)
            return;
        stop();
    }
    SDL_SetAtomicInt(&state, UPDATE_NONE);
    channel = update_channel();
    if (channel == UPDATES_OFF)
        return;
    SDL_snprintf(folder, sizeof folder, "%s/update/", user_dir);
    in_background(look, UPDATE_LOOKING);
}

void update_start(const char *home_dir, const char *user_dir)
{
    if (update_state() != UPDATE_OFFERED)
        return;
    if (!update_possible()) {
        if (!SDL_OpenURL(page))
            log_line(LOG_WARN, "update", "cannot open %s: %s", page, SDL_GetError());
        return;
    }
#if !defined(_WIN32) && !defined(__APPLE__)
    /* On the same disk, so that it only has to be renamed. */
    if (program_appimage())
        SDL_snprintf(file, sizeof file, "%s.new", program_appimage());
#endif
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "HT_USER_DIR", user_dir, true);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "HT_LAUNCHER_HOME", home_dir, true);
    in_background(load_and_install, UPDATE_LOADING);
}

void update_cancel(void)
{
    if (SDL_GetAtomicInt(&state) == UPDATE_LOADING)
        SDL_SetAtomicInt(&cancelled, 1);
}

void update_close(void)
{
    stop();
    /* Once more: right after an update its installer was still in use. */
    if (folder[0] && update_packaged() && SDL_GetAtomicInt(&state) != UPDATE_RESTART)
        remove_tree(folder);
}

const char *update_version(void)
{
    return version;
}

const char *update_error(void)
{
    return error;
}

float update_progress(int *done, int *all)
{
    SDL_PathInfo info;
    const Uint64 loaded = SDL_GetPathInfo(file, &info) ? info.size : 0;

    *done = (int)(loaded >> 20);
    *all = (int)(size >> 20);
    return size > 0 ? SDL_min((float)loaded / (float)size, 1.0f) : 0;
}
