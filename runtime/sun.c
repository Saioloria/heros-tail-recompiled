#include "sun.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "bounce.h"
#include "gpu/disc_textures.h"
#include "gpu/grass.h"
#include "gpu/sunlight.h"
#include "gpu/water.h"
#include "land.h"
#include "meadow.h"
#include "recomp_types.h"
#include "shore.h"
#include "style.h"
#include "sun_map.h"

/* docs/game-notes/archives.md */
enum {
    ARCHIVE_FILE = 0x14, FILE_BEGINS = 0x47454F4D, FILE_REFERENCES = 0x5C, FILE_MODELS = 0x64, REFERENCE_ROW = 16, MODEL_ROW = 20, LOADED = 0x0C,
    LEVEL_HASH = 0xDC, LEVEL_PART = 0xE0, LEVEL_ARCHIVE = 0xE4, NOT_LOADED = 0xFFFFFFFF, MOST_MAPS = 200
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

/* The title and the shop are loaded beside whatever is played, and look as on the disc. */
enum { TITLE = 0x01000029, SHOP = 0x0100003D };

typedef struct {
    uint32_t level, part;
    const struct Sun *sun;
    Land land;
    SunLevel *made;             /* NULL when it did not work */
    bool lit;                   /* its corners are to be painted anew */
    SunPaint *paint;
    bool grows;                 /* it is to have grass */
    bool flows;                 /* its water is to be ours */
    WaterLevel *water;
    Meadow *meadow;
    GrassLevel *grass, *grass_lit;      /* the second knows how open the ground is */
    uint64_t pieces;            /* tells whether other ones are loaded than when they were placed last */
    int slot;
} Work;

enum { TUFTS = 9 };         /* to a square unit of a meadow */

static char disc_folder[1100];
/* The sun comes first. The thread goes on with the land until it is finished, and then lets go of it. */
static SDL_AtomicInt ready, finished, stopped;
static SDL_AtomicInt all_lit;             /* nothing that is loaded waits for its light */
static Work *working, *shown[SUN_LEVELS];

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
            work->made = sunlight_make(&map, corners, work->land.mesh_count, sun_map_share(&work->land, &map, (const uint8_t (*)[4])corners), work->sun->kind == NIGHT);
        else if (corners)
            work->made = sunlight_make(NULL, corners, work->land.mesh_count, (SunShare){ 1, 0 }, false);
        fprintf(stderr, "[SUN] 0x%08X:0x%08X: %u triangles, a map of %u x %u after %.0f ms\n", work->level, work->part, work->land.triangle_count,
                map.width, map.height, (double)(SDL_GetTicksNS() - start) / 1e6);
    } else if (work->part || !file) {
        fprintf(stderr, "[SUN] 0x%08X:0x%08X cannot be read from the disc\n", work->level, work->part);
    }
    if (work->made && work->grows) {
        const Uint64 begun = SDL_GetTicksNS();

        work->meadow = meadow_make(&work->land, map.nearness ? &map : NULL, (const uint8_t (*)[4])corners, TUFTS);
        work->grass = grass_make(work->meadow);
        if (work->meadow)
            fprintf(stderr, "[GRASS] 0x%08X: %u tufts after %.0f ms\n", work->level, work->meadow->point_count, (double)(SDL_GetTicksNS() - begun) / 1e6);
    }
    if (work->made && work->flows && work->land.water_count) {
        const Uint64 begun = SDL_GetTicksNS();
        Shore *shore = shore_make(&work->land);

        work->water = water_make(shore, work->land.waters, work->land.water_count);
        fprintf(stderr, "[WATER] 0x%08X: %u pictures, a shore of %u x %u after %.0f ms\n", work->level, work->land.water_count, shore ? shore->width : 0,
                shore ? shore->height : 0, (double)(SDL_GetTicksNS() - begun) / 1e6);
        shore_free(shore);
    }
    sun_map_free(&map);
    SDL_free(file);
    SDL_SetAtomicInt(&ready, 1);
    if (work->made && work->lit) {
        Bounce *bounce = bounce_make(&work->land, &stopped);

        if (bounce && work->grass && bounce_ground(bounce)) {
            meadow_open(work->meadow, bounce_ground(bounce));
            work->grass_lit = grass_make(work->meadow);
        }
        work->paint = sunlight_paint_make(bounce);
    }
    SDL_SetAtomicInt(&finished, 1);
    return 0;
}

static void drop(Work **work)
{
    if (!*work)
        return;
    land_free(&(*work)->land);
    meadow_free((*work)->meadow);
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
static void place_pieces(Work *work, uint32_t file)
{
    uint64_t state = file;
    SunPlace *places;

    water_place(work->slot, file);
    for (uint32_t i = 0; i < work->land.mesh_count; i++)
        state = state * 31 + loaded(file, work->land.meshes[i].table, work->land.meshes[i].row);
    if (state == work->pieces)
        return;
    work->pieces = state;
    places = SDL_malloc(work->land.mesh_count * sizeof *places);
    if (!places)
        return;
    for (uint32_t i = 0, count = 0; i <= work->land.mesh_count; i++) {
        const LandMesh *mesh = &work->land.meshes[i];
        uint32_t at;

        if (i == work->land.mesh_count) {
            sunlight_place(work->slot, places, count);
        } else if ((at = loaded(file, mesh->table, mesh->row)) != 0) {
            places[count] = (SunPlace){ .first = at + mesh->offset, .count = mesh->count, .corner = mesh->corner, .mesh = i, .healed = mesh->healed, .full = mesh->full };
            memcpy(places[count++].matrix, mesh->matrix, sizeof mesh->matrix);
        }
    }
}

typedef struct { uint32_t level, part; const struct Sun *sun; } Wanted;

static void want(Wanted *wanted, int *count, uint32_t level, uint32_t part)
{
    for (int i = 0; i < *count; i++)
        if (wanted[i].level == level)
            return;
    if (level == SHOP || level == TITLE)
        return;
    if (level && *count < SUN_LEVELS)
        wanted[(*count)++] = (Wanted){ level, part, style_part(SETTING_STYLE_SUN) ? sun_of(level, part) : NULL };
}

/* The level that is played comes first, then those the game has loaded beside it: the next one, and the passage to it. */
static int find_wanted(const LevelAddresses *game, Wanted *wanted)
{
    const uint32_t played = MEM32(game->maps + 4 * MEM32(game->number)), maps = SDL_min(MEM32(game->map_count), (uint32_t)MOST_MAPS);
    int count = 0;

    /* The part is 0 until the level is loaded. Most levels have only one, and their map is made meanwhile. */
    if (played)
        want(wanted, &count, MEM32(played + LEVEL_HASH), MEM32(played + LEVEL_PART));
    for (uint32_t i = 0; i < maps; i++) {
        const uint32_t map = MEM32(game->maps + 4 * i);

        if (map && MEM32(map + LEVEL_ARCHIVE) != NOT_LOADED && MEM32(map + LEVEL_ARCHIVE) == MEM32(map + LEVEL_HASH))
            want(wanted, &count, MEM32(map + LEVEL_HASH), MEM32(map + LEVEL_PART));
    }
    return count;
}

static bool is_made_as(const Work *work, const Wanted *wanted, bool lights, bool grows, bool flows)
{
    return work->level == wanted->level && (!wanted->part || work->part == wanted->part) && (work->sun || !wanted->sun) && (work->lit || !lights)
           && (work->grows || !grows) && (work->flows || !flows);
}

static void begin(const Wanted *wanted, int slot, bool lit, bool grows, bool flows)
{
    SDL_Thread *thread;

    working = SDL_calloc(1, sizeof *working);
    if (!working)
        return;
    *working = (Work){ .level = wanted->level, .part = wanted->part, .sun = wanted->sun, .lit = lit, .grows = grows, .flows = flows, .slot = slot };
    SDL_SetAtomicInt(&stopped, 0);
    thread = SDL_CreateThread(make, "sun", working);
    if (!thread)
        make(working);
    SDL_DetachThread(thread);
}

/* Only the meshes are needed once all is made. */
static void slim(Land *land)
{
    SDL_free(land->triangles);
    SDL_free(land->corners);
    SDL_free(land->glows);
    SDL_free(land->sheets);
    land->sheets = NULL;
    land->triangles = NULL;
    land->corners = NULL;
    land->glows = NULL;
}

static void take_what_is_made(void)
{
    if (SDL_GetAtomicInt(&ready)) {
        SDL_SetAtomicInt(&ready, 0);
        shown[working->slot] = working;
        sunlight_show(working->slot, working->made);
        grass_show(working->slot, working->grass);
        water_show(working->slot, working->water);
    }
    if (SDL_GetAtomicInt(&finished)) {
        SDL_SetAtomicInt(&finished, 0);
        if (shown[working->slot] != working) {
            sunlight_paint_free(working->paint);
            grass_free(working->grass_lit);
            drop(&working);
            return;
        }
        if (working->grass_lit)
            grass_show(working->slot, working->grass_lit);
        if (working->paint)
            sunlight_paint_anew(working->slot, working->paint);
        slim(&working->land);
        meadow_free(working->meadow);
        working->meadow = NULL;
        working = NULL;
    }
}

void sun_frame(const LevelAddresses *game)
{
    const bool lights = style_part(SETTING_STYLE_LIGHT) != PART_OFF, grows = style_part(SETTING_STYLE_GRASS) != PART_OFF;
    const bool flows = style_part(SETTING_STYLE_WATER) != PART_OFF;
    Wanted wanted[SUN_LEVELS];
    int count = find_wanted(game, wanted), free_slot = -1;
    bool known[SUN_LEVELS] = { false };

    if (!lights && !grows && !flows && !style_part(SETTING_STYLE_SUN))
        count = 0;
    take_what_is_made();
    for (int slot = 0; slot < SUN_LEVELS; slot++) {
        Work *work = shown[slot];
        int is = 0;

        while (work && is < count && !is_made_as(work, &wanted[is], lights, grows, flows))
            is++;
        if (work && is == count) {
            sunlight_show(slot, NULL);
            grass_show(slot, NULL);
            water_show(slot, NULL);
            if (work == working)
                SDL_SetAtomicInt(&stopped, 1);
            else
                drop(&shown[slot]);
            work = shown[slot] = NULL;
        }
        if (work) {
            const uint32_t file = wanted[is].part ? file_of(game, work->level) : 0;

            known[is] = true;
            if (work->made && file)
                place_pieces(work, file);
        } else if (!working || working->slot != slot) {
            free_slot = slot;
        }
    }
    for (int i = 0; i < count && !working && free_slot >= 0; i++)
        if (!known[i] && (wanted[i].sun || lights || grows || flows))
            begin(&wanted[i], free_slot, lights, grows, flows);
    SDL_SetAtomicInt(&all_lit, count && !working);
}

bool sun_is_ready(void)
{
    return SDL_GetAtomicInt(&all_lit);
}
