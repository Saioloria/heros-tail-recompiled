#include "sun.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "bounce.h"
#include "gpu/disc_textures.h"
#include "gpu/sunlight.h"
#include "land.h"
#include "recomp_types.h"
#include "style.h"
#include "sun_map.h"

/* docs/game-notes/archives.md */
enum {
    ARCHIVE_FILE = 0x14, FILE_BEGINS = 0x47454F4D, FILE_REFERENCES = 0x5C, FILE_MODELS = 0x64, REFERENCE_ROW = 16, MODEL_ROW = 20, LOADED = 0x0C,
    LEVEL_HASH = 0xDC, LEVEL_PART = 0xE0
};

/* The sun stands on the side to which the walls are painted a little brighter, in degrees: 0 along x, 90 along z. A level that is
 * not here lies below the ground, or has nothing painted that would tell. */
enum { DAY, NIGHT, SHELL };                         /* below the stars, and with a sky around it that is part of the level */
static const struct Sun { uint32_t level, part; float direction, height; int kind; } suns[] = {
    { 0x01000037, 0, -34, 52, DAY }, /* Dragon Village */
    { 0x01000039, 0, 76, 52, DAY }, /* Dragon Swamp */
    { 0x0100003A, 0, 114, 52, DAY }, /* Dragon Shores */
    { 0x0100003B, 0, -60, 52, DAY }, /* The Beach */
    { 0x0100005B, 0x0500000B, -45, 52, SHELL }, /* Cloud City */
    { 0x0100005B, 0x0500000C, -45, 52, SHELL },
    { 0x010000EC, 0, -42, 52, DAY }, /* Watery Tomb */
    { 0x01000038, 0, -112, 52, DAY }, /* Frostbite Village */
    { 0x0100005C, 0, -110, 52, DAY }, /* Mountain Pass */
    { 0x01000059, 0, 127, 52, DAY }, /* Ice Citadel */
    { 0x0100005D, 0, -91, 52, NIGHT }, /* Stormy Beach */
    { 0x0100005E, 0, -87, 52, DAY }, /* Volcano Ascent */
    { 0x01000093, 0, 99, 52, DAY }, /* the minigames below the open sky */
    { 0x01000098, 0, -113, 52, DAY },
    { 0x010000D7, 0, -177, 52, DAY },
    { 0x010000BE, 0, -120, 52, DAY },
    { 0x0100009A, 0, 31, 52, DAY },
    { 0x010000BF, 0, -95, 52, NIGHT },
    { 0x010000A3, 0, -13, 52, DAY }
};

/* Rooms without a roof, which nobody sees in the game but the sun would shine into: the middle, how far around, from where to
 * where up. */
static const struct { uint32_t level; float x, z, around, low, high; } rooms[] = {
    { 0x01000037, 173, -17, 21, -10, 16.5f }        /* the professor's laboratory in Dragon Village */
};

typedef struct {
    uint32_t level, part;
    const struct Sun *sun;
    Land land;
    SunLevel *made;             /* NULL when it did not work */
    bool lit;                   /* its corners are to be painted anew */
    SunPaint *paint;
} Work;

static char disc_folder[1100];
/* The sun comes first. The thread goes on with the land until it is finished, and then lets go of it. */
static SDL_AtomicInt ready, finished, stopped;
static Work *working, *shown;

void sun_use_disc(const char *game_folder)
{
    SDL_strlcpy(disc_folder, game_folder, sizeof disc_folder);
}

static const struct Sun *sun_of(uint32_t level, uint32_t part)
{
    for (size_t i = 0; i < SDL_arraysize(suns); i++)
        if (suns[i].level == level && (!suns[i].part || suns[i].part == part))
            return &suns[i];
    return NULL;
}

static int SDLCALL make(void *data)
{
    Work *work = data;
    const Uint64 start = SDL_GetTicksNS();
    uint32_t size = 0;
    uint8_t *file = disc_archive(disc_folder, work->level, &size), (*corners)[4] = NULL;
    SunMap map = { 0 };

    if (file && land_read(file, size, work->part, &work->land)) {
        work->part = work->land.part;
        if (work->sun && work->sun->kind == SHELL)
            land_open(&work->land);
        for (size_t i = 0; i < SDL_arraysize(rooms); i++)
            if (rooms[i].level == work->level)
                land_close(&work->land, rooms[i].x, rooms[i].z, rooms[i].around, rooms[i].low, rooms[i].high);
        corners = sun_map_corners(&work->land);
        if (corners && work->sun && sun_map_make(&work->land, work->sun->direction, work->sun->height, &map))
            work->made = sunlight_make(&map, corners, sun_map_share(&work->land, &map, (const uint8_t (*)[4])corners), work->sun->kind == NIGHT);
        else if (corners)
            work->made = sunlight_make(NULL, corners, (SunShare){ 1, 0 }, false);
        fprintf(stderr, "[SUN] 0x%08X:0x%08X: %u triangles, a map of %u x %u after %.0f ms\n", work->level, work->part, work->land.triangle_count,
                map.width, map.height, (double)(SDL_GetTicksNS() - start) / 1e6);
    } else if (work->part || !file) {
        fprintf(stderr, "[SUN] 0x%08X:0x%08X cannot be read from the disc\n", work->level, work->part);
    }
    sun_map_free(&map);
    SDL_free(file);
    SDL_SetAtomicInt(&ready, 1);
    if (work->made && work->lit)
        work->paint = sunlight_paint_make(bounce_make(&work->land, &stopped));
    SDL_SetAtomicInt(&finished, 1);
    return 0;
}

static void drop(Work **work)
{
    if (!*work)
        return;
    land_free(&(*work)->land);
    SDL_free(*work);
    *work = NULL;
}

static uint32_t file_of(const LevelAddresses *game, uint32_t level)
{
    const uint32_t list = MEM32(game->archives), count = list ? MEM32(game->archives - 4) : 0;

    for (uint32_t i = 0; i < count && i < 4096; i++)
        if (MEM32(list + 8 * i) == level) {
            const uint32_t archive = MEM32(list + 8 * i + 4), at = archive ? MEM32(archive + ARCHIVE_FILE) : 0;

            return at && MEM32(at) == FILE_BEGINS ? at : 0;
        }
    return 0;
}

static uint32_t loaded(uint32_t file, PieceTable table, uint32_t row)
{
    const uint32_t at = file + (table == PIECE_MODEL ? FILE_MODELS : FILE_REFERENCES);

    return MEM32(at + 4 + MEM32(at + 4) + (table == PIECE_MODEL ? MODEL_ROW : REFERENCE_ROW) * row + LOADED);
}

/* In the same frame in which a piece was loaded, or it would be seen without the sun first. */
static void place_pieces(uint32_t file, bool anew)
{
    static uint64_t before;
    uint64_t state = file;
    SunPlace *places;

    for (uint32_t i = 0; i < shown->land.mesh_count; i++)
        state = state * 31 + loaded(file, shown->land.meshes[i].table, shown->land.meshes[i].row);
    if (state == before && !anew)
        return;
    before = state;
    places = SDL_malloc(shown->land.mesh_count * sizeof *places);
    if (!places)
        return;
    for (uint32_t i = 0, count = 0; i <= shown->land.mesh_count; i++) {
        const LandMesh *mesh = &shown->land.meshes[i];
        uint32_t at;

        if (i == shown->land.mesh_count) {
            sunlight_place(places, count);
        } else if ((at = loaded(file, mesh->table, mesh->row)) != 0) {
            places[count] = (SunPlace){ .first = at + mesh->offset, .count = mesh->count, .corner = mesh->corner, .full = mesh->full };
            memcpy(places[count++].matrix, mesh->matrix, sizeof mesh->matrix);
        }
    }
}

static void begin(uint32_t level, uint32_t part, const struct Sun *sun, bool lit)
{
    SDL_Thread *thread;

    working = SDL_calloc(1, sizeof *working);
    if (!working)
        return;
    *working = (Work){ .level = level, .part = part, .sun = sun, .lit = lit };
    SDL_SetAtomicInt(&stopped, 0);
    thread = SDL_CreateThread(make, "sun", working);
    if (!thread)
        make(working);
    SDL_DetachThread(thread);
}

void sun_frame(const LevelAddresses *game)
{
    const uint32_t map = MEM32(game->maps + 4 * MEM32(game->number));
    const uint32_t level = map ? MEM32(map + LEVEL_HASH) : 0, part = map ? MEM32(map + LEVEL_PART) : 0;
    /* The part is 0 until the level is loaded. Most levels have only one, and their map is made meanwhile. */
    const struct Sun *sun = sun_of(level, part);
    const uint32_t file = part ? file_of(game, level) : 0;
    const bool shines = sun && style_part(SETTING_STYLE_SUN), lights = style_part(SETTING_STYLE_LIGHT) != PART_OFF;
    bool anew = false;

    if (SDL_GetAtomicInt(&ready)) {
        SDL_SetAtomicInt(&ready, 0);
        drop(&shown);
        shown = working;
        sunlight_show(shown->made);
        anew = true;
    }
    if (SDL_GetAtomicInt(&finished)) {
        SDL_SetAtomicInt(&finished, 0);
        if (shown != working) {
            sunlight_paint_free(working->paint);
            drop(&working);
        } else if (shown->paint) {
            sunlight_paint_anew(shown->paint);
        }
        working = NULL;
    }
    if (shown && !working && shown->land.triangles) {
        /* Only the meshes are needed from now on. */
        SDL_free(shown->land.triangles);
        SDL_free(shown->land.corners);
        SDL_free(shown->land.glows);
        shown->land.triangles = NULL;
        shown->land.corners = NULL;
        shown->land.glows = NULL;
    }
    if (shown && (shown->level != level || (part && shown->part != part) || (shines && !shown->sun) || (lights && !shown->lit))) {
        sunlight_show(NULL);
        if (shown == working)
            SDL_SetAtomicInt(&stopped, 1);
        else
            drop(&shown);
        shown = NULL;
    }
    if (shown && shown->made && file)
        place_pieces(file, anew);
    if (!shown && !working && level && (shines || lights))
        begin(level, part, shines ? sun : NULL, lights);
}
