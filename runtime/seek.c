#include "seek.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "engine.h"
#include "pace.h"
#include "recomp_types.h"

/* The figure that is played, its body, which has a place, and where that was before, by which the game knows how fast it goes. */
enum { BODY = 0x4, SPEED = 0x6B0, STATE = 0x7EC, PLACE_BEFORE = 0x874 };
enum { PLACE = 0xC8, FACING = 0xDC };
/* Before what a player has learned. */
enum { GEMS = -0x20 };
enum { MEMORY = 64 * 1024 * 1024, MIRRORED = 0x7FFFFFFF };

void seek_frame(uint32_t figure, uint32_t frame_time, uint32_t learned)
{
    static const char *print, *places, *moves, *gems;
    static bool looked;
    /* While a level begins again, the figure that is known is already gone. */
    const uint32_t kept = figure ? MEM32(figure + BODY) : 0, body = (kept & MIRRORED) < MEMORY - FACING ? kept : 0;
    char *end;

    if (!looked) {
        print = getenv("HT_FIGURE");
        places = getenv("HT_PLACE");
        moves = getenv("HT_LEARNED");
        gems = getenv("HT_GEMS");
        looked = true;
    }
    if (moves && body)
        MEM32(learned) |= (uint32_t)strtoul(moves, NULL, 0);
    if (gems && body) {
        MEM32(learned + GEMS) = (uint32_t)strtoul(gems, NULL, 0);
        gems = NULL;
    }
    if (places && body && SDL_GetTicks() >= strtoul(places, &end, 10)) {
        for (uint32_t i = 0; i < 3 && *end == ':'; i++)
            MEMF(body + PLACE + 4 * i) = MEMF(figure + PLACE_BEFORE + 4 * i) = strtof(end + 1, &end);
        if (*end == ':')
            MEMF(body + FACING) = strtof(end + 1, &end);
        places = *end == ',' ? end + 1 : NULL;
    }
    if (print && body)
        fprintf(stderr, "[FIGURE] %.3f at %.4f %.4f %.4f facing %.4f state %X speed %.4f length %.4f\n",
                (double)SDL_GetTicksNS() / SDL_NS_PER_MS, MEMF(body + PLACE), MEMF(body + PLACE + 4), MEMF(body + PLACE + 8),
                MEMF(body + FACING), MEM32(figure + STATE), MEMF(figure + SPEED), MEMF(frame_time));
}

/* HT_GO=60000:0x01000039,90000:0x0100005B:0x0500000C goes to those maps after so many milliseconds. */
static void go(const LevelChange *game)
{
    enum { FIRST_START = 0x4A000000 };
    static const char *ways;
    static bool looked;
    uint32_t wanted[3] = { 0, FIRST_START, 0 };
    char *end;

    if (!looked) {
        ways = getenv("HT_GO");
        looked = true;
    }
    if (!ways || SDL_GetTicks() < strtoul(ways, &end, 10) || *end != ':')
        return;
    wanted[0] = (uint32_t)strtoul(end + 1, &end, 0);
    if (*end == ':')
        wanted[2] = (uint32_t)strtoul(end + 1, &end, 0);
    /* As the game's own triggers do: it says no while another change is on its way. */
    if (!engine_call(game->ready, game->mode, 0, NULL) || !engine_call(game->go, game->mode, 3, wanted))
        return;
    fprintf(stderr, "[MAP] on to 0x%08X at %.1f s\n", wanted[0], (double)SDL_GetTicks() / 1000);
    ways = *end == ',' ? end + 1 : NULL;
}

void seek_level(const LevelChange *game)
{
    enum { MAP_HASH = 0xDC, PART = 0xE0 };
    static uint32_t level, part;
    const uint32_t map = MEM32(game->maps + 4 * MEM32(game->number));

    pace_level(map && MEM32(map + PART) ? MEM32(map + MAP_HASH) : 0, map ? MEM32(map + PART) : 0);
    /* The part is 0 until the level is loaded. */
    if (map && MEM32(map + PART) && (MEM32(map + MAP_HASH) != level || MEM32(map + PART) != part)) {
        level = MEM32(map + MAP_HASH);
        part = MEM32(map + PART);
        fprintf(stderr, "[MAP] 0x%08X:0x%08X begins at %.1f s\n", level, part, (double)SDL_GetTicks() / 1000);
    }
    go(game);
}

void seek_extras(uint32_t unlocked)
{
    enum { ALL = 0xFF, LISTS = 2 };

    if (!getenv("HT_EXTRAS"))
        return;
    MEM16(unlocked) = ALL;
    MEM8(unlocked + LISTS) = 1;
}

void seek_pads(uint32_t places)
{
    enum { COUNT = 0x10, FIRST = 0x14, SIZE = 0x20, FLAGS = 0x14, KIND = 0x18, PAD = 0x4A000012, ON = 1 };
    static bool done;

    if (done || !getenv("HT_PADS"))
        return;
    done = true;
    for (uint32_t i = 0, place = places + FIRST; i < MEM32(places + COUNT); i++, place += SIZE)
        if (MEM32(place + KIND) == PAD)
            MEM8(place + FLAGS) |= ON;
}

static bool objects_wanted(void)
{
    static int wanted = -1;

    if (wanted < 0)
        wanted = getenv("HT_OBJECTS") != NULL;
    return wanted;
}

void seek_effect(void)
{
    if (objects_wanted())
        fprintf(stderr, "[EFFECT] %.1f %08X %08X\n", (double)SDL_GetTicksNS() / SDL_NS_PER_MS, MEM32(g_esp), MEM32(g_esp + 8));
}

/* HT_POKE=33000:Dynamo:0x43C:0.05:5000,40000:Vase:item+0xCC:+4 writes into every object of a class. */
static void poke(uint32_t object, uint32_t item, const char *name, double now, uint32_t *done)
{
    enum { MOST = 32 };
    static struct { double from, until; char name[48]; uint32_t at, bits; float value; bool in_item, once, add, raw; } pokes[MOST];
    static int count = -1;

    if (count < 0) {
        const char *next = getenv("HT_POKE");
        int length = 0;
        char *end;

        for (count = 0; next && *next && count < MOST; count++) {
            pokes[count].from = strtod(next, &end);
            if (sscanf(end, ":%47[^:]:%n", pokes[count].name, &length) != 1)
                break;
            next = end + length;
            pokes[count].in_item = !strncmp(next, "item+", 5);
            pokes[count].at = (uint32_t)strtoul(next + (pokes[count].in_item ? 5 : 0), &end, 0);
            if (*end != ':')
                break;
            next = end + 1;
            pokes[count].add = *next == '+';
            pokes[count].raw = !strncmp(next, "0x", 2);
            if (pokes[count].raw)
                pokes[count].bits = (uint32_t)strtoul(next, &end, 0);
            else
                pokes[count].value = strtof(next, &end);
            pokes[count].once = *end != ':';
            pokes[count].until = pokes[count].once ? 1e12 : pokes[count].from + strtod(end + 1, &end);
            next = *end == ',' ? end + 1 : NULL;
        }
    }
    for (int i = 0; i < count; i++) {
        const uint32_t to = (pokes[i].in_item ? item : object) + pokes[i].at;

        if (now < pokes[i].from || now >= pokes[i].until || (*done >> i & 1) || strcmp(name, pokes[i].name))
            continue;
        if (pokes[i].raw)
            MEM32(to) = pokes[i].bits;
        else
            MEMF(to) = pokes[i].value + (pokes[i].add ? MEMF(to) : 0);
        if (pokes[i].once)
            *done |= 1u << i;
    }
}

/* HT_PEEK=Dynamo:0x418:0x498>0x28 writes what is there in every object of a class, in every frame; > goes on at the pointer there. */
static void peek(uint32_t object, const char *name, double now)
{
    static const char *wanted;
    static bool looked;
    const size_t length = strlen(name);
    char *end;

    if (!looked) {
        wanted = getenv("HT_PEEK");
        looked = true;
    }
    if (!wanted || strncmp(wanted, name, length) || wanted[length] != ':')
        return;
    fprintf(stderr, "[PEEK] %.1f %08X", now, object);
    for (const char *next = wanted + length; *next == ':'; next = end) {
        uint32_t at = object + (uint32_t)strtoul(next + 1, &end, 0);

        while (*end == '>' && MEM32(at))
            at = MEM32(at) + (uint32_t)strtoul(end + 1, &end, 0);
        fprintf(stderr, " %g/%X", MEMF(at), MEM32(at));
    }
    fputc('\n', stderr);
}

void seek_object(void)
{
    enum { ITEM = 0x4, VALUES = 7, ROOM = 1024, PAUSE = 8 /* ms */ };
    static struct { uint32_t object, poked; double at; float values[VALUES]; } known[ROOM];
    const uint32_t object = g_ecx;
    const double now = (double)SDL_GetTicksNS() / SDL_NS_PER_MS;
    uint32_t item, slot = object / 16 % ROOM;
    float most = 0;
    char name[64];

    if (!objects_wanted() || !(item = MEM32(object + ITEM)))
        return;
    for (int i = 0; known[slot].object && known[slot].object != object; i++, slot = (slot + 1) % ROOM)
        if (i == ROOM)
            return;
    engine_name(object, name, sizeof name);
    poke(object, item, name, now, &known[slot].poked);
    peek(object, name, now);
    /* The place with its fourth number, and the three angles after it. */
    for (uint32_t i = 0; i < VALUES; i++)
        most = SDL_max(most, SDL_fabsf(MEMF(item + PLACE + 4 * i) - known[slot].values[i]));
    if (known[slot].object && (most < 0.0005f || now - known[slot].at < PAUSE))
        return;
    known[slot].object = object;
    known[slot].at = now;
    for (uint32_t i = 0; i < VALUES; i++)
        known[slot].values[i] = MEMF(item + PLACE + 4 * i);
    fprintf(stderr, "[OBJECT] %.1f %08X %s at %.4f %.4f %.4f turned %.4f %.4f %.4f\n", now, object, name, MEMF(item + PLACE),
            MEMF(item + PLACE + 4), MEMF(item + PLACE + 8), MEMF(item + PLACE + 16), MEMF(item + PLACE + 20), MEMF(item + PLACE + 24));
}
