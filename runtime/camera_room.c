#include "camera_room.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "engine.h"
#include "frame_rate.h"
#include "recomp_types.h"

/* docs/game-notes/controls.md#what-is-in-the-cameras-way */
enum {
    WANTED = 0x23C, CENTER_HEIGHT = 0x248, SEEN = 0x254, PLACE = 0x2A4, CENTER = 0x2B4, CENTER_OFFSET = 0x2D4,
    LEAST = 0x2E4, HEIGHT = 0x2EC, SLOWNESS = 0x2F8, FIGURE = 0x384, FLAGS = 0x388,
    OWN_TURN = 0x4C00, NOTHING_COUNTS = 0x200000, OWN_PITCH = 0x37200,
    CENTER_OF = 0x88, FIGURE_PLACE = 0xC8
};

/* Nearer than the game's least distance the figure would fill the picture. The less room there is, the more the camera
 * looks from above instead, by so many radians if there were none. */
static const float steepest = 1.4f;
static const float nearest = 0.5f;

typedef struct {
    float x, y, z;
} Place;

/* What the camera had before its frame. */
static struct {
    uint32_t camera;
    float wanted, least;
} kept;

static uint32_t lifted_camera;
static float lift;

static Place read(uint32_t address)
{
    return (Place){ MEMF(address), MEMF(address + 4), MEMF(address + 8) };
}

static void write(uint32_t address, Place place)
{
    MEMF(address) = place.x;
    MEMF(address + 4) = place.y;
    MEMF(address + 8) = place.z;
}

static float apart(Place a, Place b)
{
    return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

static Place between(Place from, Place to, float part)
{
    return (Place){ from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part, from.z + (to.z - from.z) * part };
}

/* 1 when all of the way is free. */
static float free_part(const CameraRoomAddresses *game, Place from, Place to)
{
    const uint32_t stack = g_esp;
    const Place way = { to.x - from.x, to.y - from.y, to.z - from.z };
    uint32_t words[10] = { 0 };
    float part;

    memcpy(words, &from, sizeof from);
    memcpy(words + 4, &way, sizeof way);
    words[8] = g_esp -= 16;
    MEMF(words[8]) = 1;
    engine_call(game->ray, 0, 10, words);
    part = MEMF(words[8]);
    g_esp = stack;
    return part >= 0 && part < 1 ? part : 1;
}

static bool in_object(const CameraRoomAddresses *game, uint32_t camera, Place place)
{
    const uint32_t stack = g_esp, answer = g_esp -= 16;
    const Place before = read(camera + PLACE);
    bool pushed;

    write(camera + PLACE, place);
    write(answer, place);
    engine_call(game->push_out, camera, 1, &answer);
    pushed = apart(read(answer), place) > 0.001f;
    write(camera + PLACE, before);
    g_esp = stack;
    return pushed;
}

static Place center_of(uint32_t camera)
{
    const uint32_t stack = g_esp, answer = g_esp -= 16, height = MEM32(camera + CENTER_HEIGHT);
    const Place offset = read(camera + CENTER_OFFSET);
    Place center;

    engine_call_own(CENTER_OF, camera, 1, &answer);
    center = read(answer);
    /* The function also moves these on, which is to happen once a frame. */
    write(camera + CENTER_OFFSET, offset);
    MEM32(camera + CENTER_HEIGHT) = height;
    g_esp = stack;
    return center;
}

/* Where the game puts a camera that looks this way from so far. */
static Place seen_from(Place center, float yaw, float pitch, float distance)
{
    return (Place){ center.x - sinf(yaw) * sinf(pitch) * distance, center.y + cosf(pitch) * distance,
                    center.z - cosf(yaw) * sinf(pitch) * distance };
}

static float free_distance(const CameraRoomAddresses *game, Place eye, Place center, float yaw, float pitch, float farthest)
{
    float distance = farthest, part = 0;

    /* It counts from the center and not from the eye, so that the end of one ray is not yet the place. */
    for (int i = 0; i < 4 && part < 0.999f; i++) {
        part = free_part(game, eye, seen_from(center, yaw, pitch, distance));
        distance *= part;
    }
    return fmaxf(distance, nearest);
}

/* An object pushes the camera out sideways, back to where it came from. Nearer to the figure it gets past. */
static float distance_beside_objects(const CameraRoomAddresses *game, uint32_t camera, Place center, float yaw, float pitch,
                                     float distance)
{
    /* The game goes only a tenth of the way to a greater distance in a frame. */
    const float now = apart(read(camera + PLACE), center);
    const float here = now < distance ? now + (distance - now) * frame_share.part(0.1f) : distance;
    float inside = here, beside = here;

    while (in_object(game, camera, seen_from(center, yaw, pitch, beside))) {
        inside = beside;
        beside -= 0.2f;
        if (beside < MEMF(camera + LEAST))
            return distance;
    }
    if (beside == here)
        return distance;
    for (int i = 0; i < 4; i++) {
        const float middle = (inside + beside) / 2;

        if (in_object(game, camera, seen_from(center, yaw, pitch, middle)))
            inside = middle;
        else
            beside = middle;
    }
    return beside;
}

bool camera_room_is_narrow(uint32_t camera)
{
    return apart(read(camera + PLACE), read(camera + CENTER)) < MEMF(camera + LEAST)
           || (camera == lifted_camera && lift > 0.01f);
}

float camera_room_make(const CameraRoomAddresses *game, uint32_t camera, float turn, float pitch, float highest)
{
    const uint32_t flags = MEM32(camera + FLAGS);
    const bool own_pitch = flags & OWN_PITCH;
    const float wanted = MEMF(camera + WANTED), least = MEMF(camera + LEAST);
    Place place, center, eye, next;
    float yaw, distance, part;

    if (camera != lifted_camera)
        lift = 0;
    lifted_camera = camera;
    if (flags & (OWN_TURN | NOTHING_COUNTS))
        return 0;

    place = read(camera + PLACE);
    center = center_of(camera);
    /* The game looks from here whether the way to the camera is free. */
    eye = read(MEM32(camera + FIGURE) + FIGURE_PLACE);
    eye.y += MEMF(camera + HEIGHT) / 2;
    yaw = atan2f(center.x - place.x, center.z - place.z) - turn;
    distance = fmaxf(wanted, least);
    if (own_pitch) {
        pitch = acosf(SDL_clamp((place.y - center.y) / fmaxf(apart(place, center), nearest), -1.0f, 1.0f));
    } else {
        const float missing = least - free_distance(game, eye, center, yaw, pitch, least);
        const float needed = missing > 0 ? missing / least * steepest : 0;

        /* Up at once, and slowly down again. */
        lift = needed > lift ? needed : lift + (needed - lift) * frame_share.part(0.1f);
        lift = fmaxf(fminf(lift, pitch - highest), 0);
        pitch -= lift;
        /* The center is higher the farther away the camera is. From there it would see over an edge, come down, and be
         * stopped by the edge again. */
        if (needed > 0)
            distance = least;
    }
    distance = free_distance(game, eye, center, yaw, pitch, distance);
    distance = distance_beside_objects(game, camera, center, yaw, pitch, distance);

    /* What is seen follows the camera's place slowly, and must not go through a rock on its way. */
    part = frame_share.part(1 / fmaxf(MEMF(camera + SLOWNESS), 1));
    next = between(read(camera + SEEN), seen_from(center, yaw, pitch, distance), part);
    part = free_part(game, eye, next);
    if (part < 1)
        write(camera + SEEN, between(eye, next, part));

    if (distance < fmaxf(wanted, least)) {
        kept.camera = camera;
        kept.wanted = wanted;
        kept.least = least;
        MEMF(camera + WANTED) = fminf(wanted, distance);
        MEMF(camera + LEAST) = fminf(least, distance);
    }
    return own_pitch ? 0 : pitch;
}

void camera_room_give_back(uint32_t camera)
{
    if (kept.camera == camera) {
        MEMF(camera + WANTED) = kept.wanted;
        MEMF(camera + LEAST) = kept.least;
    }
    kept.camera = 0;
}
