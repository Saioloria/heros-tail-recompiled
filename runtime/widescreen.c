#include "widescreen.h"

#include <math.h>

#include <SDL3/SDL_atomic.h>

#include "engine.h"
#include "gpu/grass.h"
#include "imports.h"
#include "library_host.h"
#include "recomp_types.h"
#include "settings.h"

enum { DISPLAY_WIDTH = 0xA, DISPLAY_HEIGHT = 0xC, HEIGHT = 40000, PART_X = 0x4, PART_Y = 0x8, PART_WIDTH = 0xC };

static SDL_AtomicInt width;         /* for HEIGHT, 0 for what the game has itself */
static SDL_AtomicInt beside;        /* how much wider the picture is on each side, of the 1280 in 4:3 */

void widescreen_set(float shape)
{
    const float usual = 4.0f / 3.0f;

    SDL_SetAtomicInt(&width, shape > usual ? (int)((float)HEIGHT * usual * usual / shape + 0.5f) : 0);
    SDL_SetAtomicInt(&beside, shape > usual ? (int)(640 * (shape / usual - 1) + 0.5f) : 0);
}

int widescreen_beside(void)
{
    return SDL_GetAtomicInt(&beside) / 2;
}

void widescreen_camera(uint32_t original, uint32_t display)
{
    const uint32_t object = MEM32(display);
    const uint16_t w = MEM16(object + DISPLAY_WIDTH), h = MEM16(object + DISPLAY_HEIGHT);
    const int wanted = SDL_GetAtomicInt(&width);

    /* What it sees goes onto a texture from the corner, and that is never squeezed (gpu/wide.c). */
    const bool for_later = !MEM32(g_ecx + PART_X) && !MEM32(g_ecx + PART_Y) && MEM32(g_ecx + PART_WIDTH) < w;

    /* The function divides these two and reads them nowhere else. */
    if (wanted && !for_later) {
        MEM16(object + DISPLAY_WIDTH) = (uint16_t)wanted;
        MEM16(object + DISPLAY_HEIGHT) = HEIGHT;
    }
    library_original(original);
    MEM16(object + DISPLAY_WIDTH) = w;
    MEM16(object + DISPLAY_HEIGHT) = h;
}

void widescreen_sees(uint32_t original)
{
    enum { CAMERA = 0x22C, ANGLE = 0x18, EYE = 0x1C, AIM = 0x2C, ROOM = 640 };
    const uint32_t camera = MEM32(g_ecx + CAMERA), place = ARGUMENT(0);
    const float more = (float)SDL_GetAtomicInt(&beside);
    float ahead[3], there[3], length, level, forward, right, up, high, wide;

    grass_spares((const float[3]){ MEMF(place), MEMF(place + 4), MEMF(place + 8) });
    library_original(original);
    if (!camera || more == 0 || g_eax & 0xFF)
        return;
    for (uint32_t i = 0; i < 3; i++) {
        ahead[i] = MEMF(camera + AIM + 4 * i) - MEMF(camera + EYE + 4 * i);
        there[i] = MEMF(place + 4 * i) - MEMF(camera + EYE + 4 * i);
    }
    length = sqrtf(ahead[0] * ahead[0] + ahead[1] * ahead[1] + ahead[2] * ahead[2]);
    level = sqrtf(ahead[0] * ahead[0] + ahead[2] * ahead[2]);
    if (length <= 0 || level <= 0)
        return;
    /* The camera never rolls to the side. */
    forward = (there[0] * ahead[0] + there[1] * ahead[1] + there[2] * ahead[2]) / length;
    right = (there[0] * ahead[2] - there[2] * ahead[0]) / level;
    up = (there[1] * level * level - ahead[1] * (there[0] * ahead[0] + there[2] * ahead[2])) / (level * length);
    /* The game's own planes, which leave some room around the picture, as a thing is drawn around its place. */
    high = tanf(0.6f * MEMF(camera + ANGLE));
    wide = tanf(0.75f * MEMF(camera + ANGLE)) * (1 + more / ROOM);
    if (forward > 0 && fabsf(right) < forward * wide && fabsf(up) < forward * high)
        g_eax = (g_eax & ~0xFFu) | 1;
}

/* How far a ball reaches into the picture over one of its sides, below 0 not at all. `axis` is 0 for left and right, 1 for
 * top and bottom. */
static float reaches_in(uint32_t ball, uint32_t matrix, uint32_t axis, float sign)
{
    enum { ROW = 16, W = 12, RADIUS = 12 };
    float middle = 0, length = 0;

    for (uint32_t row = 0; row < 4; row++) {
        const float side = MEMF(matrix + ROW * row + W) + sign * MEMF(matrix + ROW * row + 4 * axis);

        middle += row < 3 ? side * MEMF(ball + 4 * row) : side;
        length += row < 3 ? side * side : 0;
    }
    return middle + sqrtf(length) * MEMF(ball + RADIUS);
}

void widescreen_ball(uint32_t original)
{
    const uint32_t ball = ARGUMENT(0), matrix = ARGUMENT(1);

    library_original(original);
    if (g_eax || !SDL_GetAtomicInt(&beside))
        return;
    if (reaches_in(ball, matrix, 0, 1) > 0 && reaches_in(ball, matrix, 0, -1) > 0
        && reaches_in(ball, matrix, 1, 1) > 0 && reaches_in(ball, matrix, 1, -1) > 0)
        g_eax = 1;
}

/* The boxes of the display are places in a room 1280 wide, with 160 left free on each side. */
void widescreen_part(uint32_t original)
{
    enum { BOX = 0xC0, X = 0xCC, Y = 0xD0, WIDTH = 0xD8, HIGH = 0xDC, ROOM = 1280, SIDE = 280 };
    static bool moved;
    /* The game leaves 160 free at the sides, as a tube cut off the edges, and half of that above. */
    const float beyond = (float)SDL_GetAtomicInt(&beside), most = 80, wide_enough = 200;
    const float more = beyond + (setting(SETTING_WIDE_MENUS) ? most * SDL_min(beyond / wide_enough, 1) : 0);
    uint32_t whole = g_ecx, x, y;
    float left, right, below;

    /* The box of a part begins with that of the one it belongs to, from which its place is counted. */
    while (MEM32(whole + BOX))
        whole = MEM32(whole + BOX) - BOX;
    if (moved || !engine_is(whole, "GUI_PanelItem")) {
        library_original(original);
        return;
    }
    x = MEM32(whole + X);
    y = MEM32(whole + Y);
    left = MEMF(whole + X);
    right = left + MEMF(whole + WIDTH);
    if (left < SIDE && right <= ROOM - SIDE)
        MEMF(whole + X) = left - more;
    else if (left >= SIDE && right > ROOM - SIDE)
        MEMF(whole + X) = left + more;
    /* A part that waits above the picture is not high enough for the numbers below it: their shadows were seen as black dots. */
    below = MEMF(whole + Y) + MEMF(whole + HIGH);
    if (below < 0)
        MEMF(whole + Y) += below;
    moved = true;
    library_original(original);
    moved = false;
    MEM32(whole + X) = x;
    MEM32(whole + Y) = y;
}

void widescreen_point(uint32_t original)
{
    enum { MIDDLE = 320, HALF_ROOM = 640 };
    const uint32_t point = ARGUMENT(0);

    library_original(original);
    MEMF(point) += (MEMF(point) - MIDDLE) * (float)SDL_GetAtomicInt(&beside) / HALF_ROOM;
}
