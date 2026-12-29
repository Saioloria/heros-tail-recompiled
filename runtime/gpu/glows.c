#include "glows.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "guest.h"
#include "nv2a.h"
#include "shaders.h"
#include "sunlight.h"
#include "textures.h"
#include "vertices.h"

/* docs/game-notes/graphics.md#vertex-programs */
enum { PARTICLES = 0xFF5D5FA5, BEAMS = 0xB11A53FA, THINGS = 0x6C207AB0, UNLIT_FIGURES = 0x31C8C6BE };
enum { MOST_DROPS = 1024, MOST_GLOWS = 24, D3D = 96 };

/* One quad that glows: `power` is its area times how bright it is. */
typedef struct { float at[3], color[3], power; } Drop;
typedef struct { bool used, seen; float at[3], color[3], power; float sum_at[3], sum_color[3], sum; } Glow;

static Drop drops[MOST_DROPS];
static int drop_count;
static Glow glows[MOST_GLOWS];

static float brightest(const float color[3])
{
    return SDL_max(color[0], SDL_max(color[1], color[2]));
}

static float distance(const float a[3], const float b[3])
{
    return sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

/* The mean colour of the first texture. The same few come again in every frame. */
static void texture_color(const uint32_t *reg, float out[3])
{
    enum { KEPT = 64, LARGEST = 256 * 256 };
    static struct { uint32_t address, format, first; float color[3]; } kept[KEPT];
    static uint32_t pixels[LARGEST];
    Texture texture;
    const uint8_t *data;
    uint32_t first = 0;
    double sum[3] = { 0 };

    out[0] = out[1] = out[2] = 0.5f;
    if (!pixel_stage_samples(REG(SET_SHADER_STAGE_PROGRAM), 0))
        return;
    texture_read(&texture, reg, 0);
    if (texture.palette || texture.cube || texture.depth > 1 || texture_is_linear(texture.format) || texture.width * texture.height > LARGEST
        || !(data = guest_memory(texture.address, (uint64_t)texture.width * texture.height * texture_texel_bytes(texture.format))))
        return;
    memcpy(&first, data + texture.width * texture.height / 4, sizeof first);
    for (int i = 0; i < KEPT && kept[i].address; i++)
        if (kept[i].address == texture.address && kept[i].format == texture.format && kept[i].first == first) {
            memcpy(out, kept[i].color, sizeof kept[i].color);
            return;
        }
    texture_decode_first(&texture, data, NULL, pixels);
    for (uint32_t i = 0; i < texture.width * texture.height; i++)
        for (int k = 0; k < 3; k++)
            sum[k] += (double)(pixels[i] >> (16 - 8 * k) & 0xFF) * (texture_is_opaque(texture.format) ? 255 : pixels[i] >> 24);
    for (int k = 0; k < 3; k++)
        out[k] = (float)(sum[k] / (255.0 * 255.0 * texture.width * texture.height));
    memmove(kept + 1, kept, sizeof kept - sizeof kept[0]);
    kept[0].address = texture.address;
    kept[0].format = texture.format;
    kept[0].first = first;
    memcpy(kept[0].color, out, sizeof kept[0].color);
}

static void drop(const float at[3], const float color[3], float power)
{
    Drop *to = &drops[drop_count];

    if (drop_count == MOST_DROPS || !(power > 0.0005f) || !(brightest(color) > 0.02f))
        return;
    for (int k = 0; k < 3; k++) {
        to->at[k] = at[k];
        to->color[k] = color[k] / brightest(color);
    }
    to->power = power * brightest(color);
    drop_count++;
}

/* What is blended like smoke glows only when it has a strong colour: flames do, smoke, dust and water are grey. */
static float glowing(const float color[3], bool added)
{
    const float low = SDL_min(color[0], SDL_min(color[1], color[2])), high = brightest(color);

    return added ? 1 : SDL_clamp(((high - low) / SDL_max(high, 0.01f) - 0.45f) * 3, 0.0f, 1.0f) * SDL_clamp((high - 0.5f) * 3, 0.0f, 1.0f);
}

static void see_particle(const Nv2aRawBatch *batch, const uint32_t *reg, bool added)
{
    float corners[8][4], colors[8][4], picture[3], color[3], at[3], edge[3], alpha = 0;
    const float (*c)[4] = batch->constants + D3D;

    if (batch->count != 4 || vertices_numbers(batch, 0, corners, 8) < 4 || vertices_numbers(batch, 2, colors, 8) < 4)
        return;
    texture_color(reg, picture);
    /* Turned to the camera about its middle, then put into the world. */
    for (int j = 0; j < 3; j++) {
        at[j] = c[40][j] + c[25 + j][3];
        edge[j] = at[j];
        for (int k = 0; k < 3; k++) {
            const float *turn = c[36 + k], *p = corners[batch->indices[0]];

            at[j] += c[25 + j][k] * turn[3];
            edge[j] += c[25 + j][k] * (turn[0] * p[0] + turn[1] * p[1] + turn[2] * p[2] + turn[3]);
        }
    }
    for (int k = 0; k < 3; k++)
        color[k] = colors[batch->indices[0]][k] * 2 * picture[k];
    /* 0x7F of 0xFF is all there */
    alpha = SDL_min(colors[batch->indices[0]][3] * 2, 1.0f);
    {
        const float size = distance(at, edge), high = SDL_max(brightest(color), 0.01f);
        const float pure[3] = { color[0] / high, color[1] / high, color[2] / high };

        drop(at, color, 2 * size * size * alpha * glowing(added ? color : pure, added));
    }
}

/* A quad from here to there in the coordinates of the world, sent as triangles. */
static void see_beam(const Nv2aRawBatch *batch)
{
    enum { MOST_STEPS = 12 };
    float corners[8][4], colors[8][4], length = 0, middle[3];
    const float *from = NULL, *to = NULL, step = 3;
    int steps;

    if (batch->count < 3 || batch->count > 4 || vertices_numbers(batch, 0, corners, 8) < 3 || !vertices_numbers(batch, 2, colors, 8))
        return;
    for (uint32_t i = 0; i < batch->count; i++) {
        const float *a = corners[batch->indices[i]], *b = corners[batch->indices[(i + 1) % batch->count]];

        if (distance(a, b) > length) {
            length = distance(a, b);
            from = a;
            to = b;
        }
    }
    steps = (int)SDL_min(length / step + 1, (float)MOST_STEPS);
    for (int i = 0; from && i < steps; i++) {
        for (int k = 0; k < 3; k++)
            middle[k] = from[k] + (to[k] - from[k]) * ((float)i + 0.5f) / (float)steps;
        drop(middle, colors[batch->indices[0]], 0.015f * SDL_min(length / (float)steps, step));
    }
}

/* A small thing with light of its own around it, such as a ball of plasma or a crystal. Pieces of the level are painted already. */
static void see_body(const Nv2aRawBatch *batch, const uint32_t *reg, float (*corners)[4], float (*colors)[4], uint32_t count)
{
    const float (*c)[4] = batch->constants + D3D, (*back)[4] = sunlight_vertex()->place, largest = 4;
    float middle[4] = { 0, 0, 0, 1 }, color[3], sum[3] = { 0 }, at[3], size = 0, seen[3] = { 0 }, scale = 0;

    if (sunlight_piece(batch))
        return;
    for (uint32_t i = 0; i < count; i++)
        for (int k = 0; k < 3; k++) {
            middle[k] += corners[i][k] / (float)count;
            sum[k] += colors[i][k] / (float)count;
        }
    for (uint32_t i = 0; i < count; i++)
        size += distance(corners[i], middle) / (float)count;
    for (int i = 0; i < 4; i++) {
        seen[0] += middle[i] * c[i][0];
        seen[1] += middle[i] * c[i][1];
        seen[2] += middle[i] * c[i][3];
    }
    for (int k = 0; k < 3; k++) {
        const float along = back[k][0] * c[0][0] + back[k][1] * c[0][1] + back[k][2] * c[0][3];

        at[k] = back[k][0] * seen[0] + back[k][1] * seen[1] + back[k][2] * seen[2] + back[k][3];
        scale += along * along;
    }
    size *= sqrtf(scale);
    if (size > largest)
        return;
    texture_color(reg, color);
    for (int k = 0; k < 3; k++)
        color[k] *= 2 * sum[k];
    /* Unlike a spark it is seen as a thin veil around something solid. */
    drop(at, color, 3 * size * size * SDL_min(c[11][3], 1.0f));
}

/* A disc or a flare that always faces the camera, such as the one of Sparx: it fades to its rim, or it is only added. */
static void see_disc(const Nv2aRawBatch *batch, const uint32_t *reg, bool added)
{
    enum { MOST_CORNERS = 256 };
    static float corners[MOST_CORNERS][4], colors[MOST_CORNERS][4];
    const float (*c)[4] = batch->constants + D3D, (*back)[4] = sunlight_vertex()->place;
    const float flat = (fabsf(c[0][1]) + fabsf(c[1][0])) / (fabsf(c[0][0]) + fabsf(c[1][1]) + 1e-9f);
    float low = 1, high = 0, far = 0, color[3] = { 0 }, at[3], one[3], picture[3] = { 1, 1, 1 };
    uint32_t count;

    if (!(count = vertices_numbers(batch, 0, corners, MOST_CORNERS)) || vertices_numbers(batch, 2, colors, MOST_CORNERS) != count)
        return;
    if (flat > 0.001f) {
        if (added)
            see_body(batch, reg, corners, colors, count);
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        low = SDL_min(low, colors[i][3]);
        high = SDL_max(high, colors[i][3]);
        far = SDL_max(far, SDL_max(fabsf(corners[i][0]), fabsf(corners[i][1])));
        for (int k = 0; k < 3; k++)
            color[k] = SDL_max(color[k], colors[i][k]);
    }
    if (!added && (low > 0.1f || high < 0.9f))
        return;
    if (added)
        texture_color(reg, picture);
    for (int k = 0; k < 3; k++) {
        color[k] *= added ? 2 * picture[k] : 1;
        at[k] = back[k][0] * c[3][0] + back[k][1] * c[3][1] + back[k][2] * c[3][3] + back[k][3];
        one[k] = at[k] + back[k][0] * c[0][0] * far + back[k][2] * c[0][3] * far;
    }
    far = distance(at, one);
    drop(at, color, 2 * far * far * SDL_min(c[11][3], 1.0f) * glowing(color, added));
}

/* An imp or a bird of fire: no lamp shines on it, and its picture is orange all over. */
static void see_figure(const Nv2aRawBatch *batch, const uint32_t *reg)
{
    const float (*c)[4] = batch->constants + D3D, (*back)[4] = sunlight_vertex()->place;
    float color[3], at[3];

    texture_color(reg, color);
    if (!(color[0] > 0.7f && color[2] < 0.35f * color[0] && color[1] > 0.3f * color[0]))
        return;
    for (int k = 0; k < 3; k++)
        at[k] = back[k][0] * c[3][0] + back[k][1] * c[3][1] + back[k][2] * c[3][3] + back[k][3] + (k == 1);
    drop(at, color, 1.5f);
}

void glows_see(const Nv2aRawBatch *batch, const uint32_t *reg, uint32_t program, bool added)
{
    if (program == PARTICLES)
        see_particle(batch, reg, added);
    else if (program == BEAMS && added)
        see_beam(batch);
    else if (program == UNLIT_FIGURES && !REG(SET_BLEND_ENABLE))
        see_figure(batch, reg);
    else if (program == THINGS)
        see_disc(batch, reg, added);
}

/* ---- many into few ---- */

static const float gathers = 5, too_close = 2.5f;

/* Another colour is as good as another place, or Sparx beside a dark crystal would make a beige light of the two. */
static float apart(const Glow *glow, const float at[3], const float color[3])
{
    const float other = fabsf(glow->color[0] - color[0]) + fabsf(glow->color[1] - color[1]) + fabsf(glow->color[2] - color[2]);

    return distance(glow->at, at) + 4 * other;
}

static Glow *glow_near(const Drop *one, float within)
{
    Glow *best = NULL;

    for (int i = 0; i < MOST_GLOWS; i++)
        if (glows[i].used && apart(&glows[i], one->at, one->color) < within) {
            within = apart(&glows[i], one->at, one->color);
            best = &glows[i];
        }
    return best;
}

static Glow *new_glow(const Drop *one)
{
    for (int i = 0; i < MOST_GLOWS; i++)
        if (!glows[i].used) {
            glows[i] = (Glow){ .used = true };
            memcpy(glows[i].at, one->at, sizeof glows[i].at);
            memcpy(glows[i].color, one->color, sizeof glows[i].color);
            return &glows[i];
        }
    return NULL;
}

static void gather(void)
{
    for (int i = 0; i < drop_count; i++) {
        const Drop *one = &drops[i];
        Glow *to = glow_near(one, gathers);

        if (!to && !(to = new_glow(one)))
            continue;
        for (int k = 0; k < 3; k++) {
            to->sum_at[k] += one->at[k] * one->power;
            to->sum_color[k] += one->color[k] * one->power;
        }
        to->sum += one->power;
    }
    drop_count = 0;
}

static void follow(Glow *glow, float passed)
{
    const float moves = 1 - expf(-passed / 0.10f), grows = 1 - expf(-passed / (glow->sum > glow->power ? 0.15f : 0.35f));

    for (int k = 0; k < 3 && glow->sum > 0; k++) {
        const float at = glow->sum_at[k] / glow->sum, color = glow->sum_color[k] / glow->sum;

        glow->at[k] += (at - glow->at[k]) * (glow->seen ? moves : 1);
        glow->color[k] += (color - glow->color[k]) * (glow->seen ? moves : 1);
    }
    glow->seen |= glow->sum > 0;
    glow->power += (glow->sum - glow->power) * grows;
    if (glow->sum <= 0 && glow->power < 0.01f)
        glow->used = false;
    glow->sum = 0;
    memset(glow->sum_at, 0, sizeof glow->sum_at);
    memset(glow->sum_color, 0, sizeof glow->sum_color);
}

/* Two that came together are one. */
static void join(void)
{
    for (int i = 0; i < MOST_GLOWS; i++)
        for (int j = i + 1; j < MOST_GLOWS; j++) {
            Glow *a = &glows[i], *b = &glows[j];
            const float all = a->power + b->power;

            if (!a->used || !b->used || all <= 0 || apart(a, b->at, b->color) > too_close)
                continue;
            for (int k = 0; k < 3; k++) {
                a->at[k] = (a->at[k] * a->power + b->at[k] * b->power) / all;
                a->color[k] = (a->color[k] * a->power + b->color[k] * b->power) / all;
            }
            a->power = all;
            b->used = false;
        }
}

/* How much of the picture a light can change. */
static float worth(const Lamp *lamp)
{
    const float (*back)[4] = sunlight_vertex()->place, eye[3] = { back[0][3], back[1][3], back[2][3] };

    return lamp->strength * lamp->reach / (distance(lamp->at, eye) + 10);
}

/* The list has the most important first and drops the least. */
static int put_in_order(Lamp *list, int count, int room, const Lamp *lamp)
{
    int at = SDL_min(count, room);

    while (at > 0 && worth(&list[at - 1]) < worth(lamp))
        at--;
    if (at == room)
        return count;
    count = SDL_min(count + 1, room);
    memmove(list + at + 1, list + at, (size_t)(count - at - 1) * sizeof *list);
    list[at] = *lamp;
    return count;
}

int glows_next_frame(const Lamp *own, int own_count, Lamp *out, int room)
{
    static Uint64 before;
    static int told = -1, frame;
    const Uint64 now = SDL_GetTicksNS();
    const float passed = SDL_min((float)(now - before) / 1e9f, 0.1f);
    int count = 0;

    before = now;
    gather();
    for (int i = 0; i < MOST_GLOWS; i++)
        if (glows[i].used)
            follow(&glows[i], passed);
    join();
    for (int i = 0; i < MOST_GLOWS; i++) {
        const Glow *glow = &glows[i];
        Lamp one = { 0 }, *lamp = &one;
        float left = 1;

        /* The light of a breath is the game's. */
        for (int k = 0; k < own_count; k++)
            left *= 1 - own[k].strength * SDL_clamp((7 - distance(own[k].at, glow->at)) / 3, 0.0f, 1.0f);
        if (!glow->used || !glow->seen || glow->power * left < 0.01f)
            continue;
        memcpy(lamp->at, glow->at, sizeof lamp->at);
        memcpy(lamp->color, glow->color, sizeof lamp->color);
        lamp->reach = SDL_clamp(4 * powf(glow->power, 0.22f), 1.5f, 10.0f);
        /* White is as bright as three colours at once, and most of it is the flash of a hit. */
        lamp->strength = 0.7f * (1 - expf(-glow->power / 0.5f)) * left * (1 - 0.65f * SDL_min(lamp->color[0], SDL_min(lamp->color[1], lamp->color[2])));
        count = put_in_order(out, count, room, &one);
    }
    if (told < 0)
        told = getenv("HT_LIGHTS") != NULL;
    if (told && ++frame % 60 == 0)
        for (int i = 0; i < count; i++)
            fprintf(stderr, "[LIGHT] glow at %.1f %.1f %.1f colour %.2f %.2f %.2f reach %.1f strength %.2f\n", out[i].at[0], out[i].at[1], out[i].at[2],
                    out[i].color[0], out[i].color[1], out[i].color[2], out[i].reach, out[i].strength);
    return count;
}
