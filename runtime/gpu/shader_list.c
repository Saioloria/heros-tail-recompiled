#include "shader_list.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>

#include "hash.h"
#include "known_shaders.h"
#include "vertices.h"

typedef struct {
    uint8_t count;
    struct { uint8_t location, format; } input[16];
} ListedInputs;

/* Rows of the other tables, and whether a style can change it. */
typedef struct { uint8_t program, look, inputs, state, land; } ListedDraw;

enum { NORMAL = 1 };                /* the input with it, which every program for a light reads */

#include "listed_draws.h"

typedef struct { uint32_t (*words)[4], length; } Program;
/* Without words for one that this disc does not have. */
static Program programs[SDL_arraysize(listed_programs)];
/* The first ones on the disc are a table by what they do (docs/game-notes/graphics.md#vertex-programs), and where in it the listed ones are,
 * NOWHERE for the others. */
enum { TABLE = 512, NOWHERE = -1 };
static Program table[TABLE];
static int places[SDL_arraysize(listed_programs)];
/* The game takes another one for the same thing with other light on it: with lamps or none, and no light of its own, some, or three and more. */
enum { BONES = 2, LAMPS_ON = 4, SOME = 8, MANY = SOME | 16, LIGHTS = 0x7C };
static const int lights[] = { 0, SOME, MANY, LAMPS_ON, LAMPS_ON | SOME, LAMPS_ON | MANY };

void shader_list_open(const void *xbe, size_t size)
{
    /* Direct3D keeps a program behind this word, with the number of instructions in its upper half. */
    enum { PROGRAM = 0x2078, INSTRUCTION = 16 };
    const uint8_t *data = xbe;
    uint32_t found = 0, number = 0;

    for (size_t at = 0; at + sizeof(uint32_t) <= size; at += sizeof(uint32_t)) {
        const uint8_t *words = data + at + sizeof(uint32_t);
        uint32_t head, length;
        uint64_t name;
        Program program;

        memcpy(&head, data + at, sizeof head);
        length = head >> 16;
        if ((head & 0xFFFF) != PROGRAM || !length || length > VERTEX_PROGRAM_SLOTS || length * INSTRUCTION > size - at - sizeof head)
            continue;
        program = (Program){ SDL_malloc(length * INSTRUCTION), length };
        if (!program.words)
            continue;
        memcpy(program.words, words, length * INSTRUCTION);
        if (vertex_program_length((const uint32_t (*)[4])program.words, 0) != length) {
            SDL_free(program.words);
            continue;
        }
        if (number < TABLE)
            table[number] = program;
        name = hash_bytes(words, length * INSTRUCTION, 0);
        for (size_t i = 0; i < SDL_arraysize(programs); i++) {
            if (listed_programs[i] != name || programs[i].words)
                continue;
            programs[i] = program;
            places[i] = number < TABLE ? (int)number : NOWHERE;
            found++;
        }
        number++;
    }
    if (found < SDL_arraysize(programs))
        fprintf(stderr, "[GPU] %u of %u vertex programs are on this disc\n", found, (uint32_t)SDL_arraysize(programs));
}

/* A draw to learn: one of the list, or one that follows from it. */
typedef struct {
    const Program *program;
    PixelState look;
    PipelineState state;
    const ListedInputs *inputs;
    bool with_normal, in_world, land;
    bool boned;                 /* no water is, though a brook can sway */
} Draw;

/* As mirrored() in renderer.c changes what the water shows. Its alpha tells land from sky. */
static void learn_mirrored(const Draw *draw, const PixelState *given, int kind, const PipelineState *seen)
{
    PixelState look = *given;
    PipelineState state = *seen;

    look.every_sample = 0;
    state.cull = state.front = 0;
    state.depth_write &= !state.blend;
    state.depth_func = (state.depth_func & ~5u) | (state.depth_func & 1) << 2 | (state.depth_func >> 2 & 1);
    state.color_mask = state.blend ? state.color_mask & ~(uint32_t)SDL_GPU_COLORCOMPONENT_A : state.color_mask | SDL_GPU_COLORCOMPONENT_A;
    known_learn((const uint32_t (*)[4])draw->program->words, draw->program->length, kind | VERTEX_MIRRORED, &look, &state);
    if (state.blend || look.sun)
        return;
    state.color_mask &= ~(uint32_t)SDL_GPU_COLORCOMPONENT_A;
    known_learn((const uint32_t (*)[4])draw->program->words, draw->program->length, kind | VERTEX_MIRRORED, &look, &state);
}

/* What stands around water is drawn in its mirror too. */
static bool in_mirror;

/* Whether there is fog and whether alpha is written is the same for a whole level, and any other one can have it the other way round. */
static void learn(const Draw *draw, const PixelState *given, int kind)
{
    const uint32_t (*words)[4] = (const uint32_t (*)[4])draw->program->words;
    const ListedInputs *inputs = draw->inputs;
    const uint32_t ours = (kind & VERTEX_SUNLIT ? 1u << 1 : 0) | (kind & VERTEX_PAINTED ? 1u << PAINT : 0);
    PixelState look = *given;
    PipelineState state = draw->state;

    for (uint32_t location = 0, next = 0; location < 16; location++) {
        const int listed = next < inputs->count && inputs->input[next].location == location;

        if (ours >> location & 1)
            vertices_add_input(&state, location, location == PAINT ? SDL_GPU_VERTEXELEMENTFORMAT_UINT2 : SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM);
        else if (location == NORMAL && draw->with_normal)
            vertices_add_input(&state, location, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3);
        else if (listed && (location != NORMAL || !draw->in_world))
            vertices_add_input(&state, location, (SDL_GPUVertexElementFormat)inputs->input[next].format);
        next += (uint32_t)listed;
    }
    if (draw->in_world)
        pixel_state_with_fog(&look);
    known_learn(words, draw->program->length, kind, &look, &state);
    if (!draw->in_world)
        return;
    /* It does without the shadows of figures, and always has the alpha test. */
    if (in_mirror && !(look.sun & (SUN_FIGURES | MIRRORS)) && look.sun != IS_WATER && (look.alpha_func || !draw->look.alpha_func))
        learn_mirrored(draw, &look, kind, &state);
    state.color_mask ^= SDL_GPU_COLORCOMPONENT_A;
    known_learn(words, draw->program->length, kind, &look, &state);
}

/* As it is on the disc. Letters and small pictures also with smooth edges, which a larger picture gives them. */
static void learn_plain(const Draw *draw)
{
    PixelState look = draw->look;
    const int kind = look.flat ? VERTEX_FLAT : 0;

    learn(draw, &look, kind);
    if (vertex_program_is_flat((const uint32_t (*)[4])draw->program->words, 0) && pixel_stage_samples(look.stage_program, 0)
        && look.texture[0].kind == TEXTURE_PLAIN) {
        look.texture[0].border |= SMOOTHED;
        learn(draw, &look, kind);
    }
}

/* As draw() in renderer.c changes land for the sun and for lamps. */
static void learn_lit(const Draw *draw, int sun)
{
    PixelState look = draw->look;
    const int kind = (look.flat ? VERTEX_FLAT : 0) | VERTEX_SUNLIT | (sun & LAMPS_SHINE ? VERTEX_PAINTED : 0);

    look.sun = (uint32_t)sun;
    learn(draw, &look, kind);
    if (look.alpha_func && !draw->state.blend && !(sun & MIRRORS)) {
        look.alpha_func = look.every_sample = 0;
        learn(draw, &look, kind);
    }
}

/* The sea has one shader for everything. */
static void learn_sea(const Draw *draw)
{
    PixelState look;

    memset(&look, 0, sizeof look);
    look.stage_program = 1;
    look.sun = IS_WATER;
    look.texture[0].opaque = draw->look.texture[0].opaque;
    look.texture[0].alpha_kill = draw->look.texture[0].alpha_kill;
    learn(draw, &look, VERTEX_SUNLIT);
}

static void learn_with_style(const Draw *draw, int sun, int light, int water)
{
    const int lamps = light ? LAMPS_SHINE : 0;

    if (!draw->land)
        return;
    if (water && !draw->boned && pixel_stage_samples(draw->look.stage_program, 0)) {
        learn_sea(draw);
        learn_lit(draw, MIRRORS | lamps);
        if (sun)
            learn_lit(draw, MIRRORS | SUN_SHINES | (pixel_stage_samples(draw->look.stage_program, 1) ? SUN_FIGURES : 0) | lamps);
    }
    /* Below ground there are lamps, but no sun. */
    if (lamps)
        learn_lit(draw, lamps);
    if (sun)
        learn_lit(draw, SUN_SHINES | lamps);
    if (sun && pixel_stage_samples(draw->look.stage_program, 1))
        learn_lit(draw, SUN_SHINES | SUN_FIGURES | lamps);
}

static Draw draw_of(const ListedDraw *listed)
{
    const Program *program = &programs[listed->program];
    const bool in_world = !vertex_program_is_flat((const uint32_t (*)[4])program->words, 0) && listed_states[listed->state].has_depth;

    return (Draw){ .program = program, .look = listed_looks[listed->look], .state = listed_states[listed->state], .inputs = &listed_inputs[listed->inputs],
                   .with_normal = in_world && vertex_program_inputs((const uint32_t (*)[4])program->words, 0) >> NORMAL & 1, .in_world = in_world, .land = listed->land,
                   .boned = places[listed->program] != NOWHERE && places[listed->program] & BONES };
}

void shader_list_learn(int sun, int light, int water)
{
    in_mirror = water != 0;
    /* The title comes first and draws its land before it knows of any light. */
    for (int style = 0; style < 2; style++)
        for (size_t i = 0; i < SDL_arraysize(listed_draws); i++) {
            const ListedDraw *listed = &listed_draws[i];
            Draw draw;

            if (!programs[listed->program].words)
                continue;
            draw = draw_of(listed);
            if (style)
                learn_with_style(&draw, sun, light, water);
            else
                learn_plain(&draw);
        }
}

/* The same thing in each light there is. */
static void learn_in_lights(Draw *draw, int place)
{
    for (size_t i = 0; i < SDL_arraysize(lights); i++) {
        draw->program = &table[(place & ~LIGHTS) | lights[i]];
        if (!draw->program->words)
            continue;
        draw->with_normal = vertex_program_inputs((const uint32_t (*)[4])draw->program->words, 0) >> NORMAL & 1;
        learn_plain(draw);
        learn_with_style(draw, 1, 1, 1);
    }
}

/* The settings that the game makes of a material: seen from both sides or not, and with holes or without, or blended in one of three ways and with
 * or without depth. */
enum { MATERIALS = 16 };

static void of_material(Draw *draw, int number)
{
    static const struct { uint32_t target, equation; } blends[] = { { 0x303, 0x8006 }, { 1, 0x8006 }, { 1, 0x800B } };
    enum { SIDES = 8, GREATER = 0x204, USUAL_DEPTH = 0x206, SOURCE_ALPHA = 0x302, BACK = 0x405, CLOCKWISE = 0x900 };
    const int way = number % SIDES, blend = way / 2 - 1;

    draw->state.depth_func = USUAL_DEPTH;
    draw->look.alpha_func = GREATER;
    draw->look.every_sample = way == 1;
    draw->state.cull = number < SIDES ? BACK : 0;
    draw->state.front = number < SIDES ? CLOCKWISE : 0;
    draw->state.depth_write = blend < 0 || way % 2;
    draw->state.blend = blend >= 0;
    draw->state.blend_source = blend >= 0 ? SOURCE_ALPHA : 0;
    draw->state.blend_target = blend >= 0 ? blends[blend].target : 0;
    draw->state.blend_equation = blend >= 0 ? blends[blend].equation : 0;
    draw->land &= blend <= 0;
}

void shader_list_learn_rest(void)
{
    /* Where in the table a style was seen to change something, in any light. It can wherever there are no bones. */
    static bool is_land[TABLE];

    in_mirror = true;
    for (size_t i = 0; i < SDL_arraysize(listed_draws); i++)
        if (listed_draws[i].land && places[listed_draws[i].program] != NOWHERE)
            is_land[places[listed_draws[i].program] & ~LIGHTS] = true;
    for (size_t i = 0; i < SDL_arraysize(listed_draws); i++) {
        const ListedDraw *listed = &listed_draws[i];
        const int place = places[listed->program];
        Draw draw;

        if (!programs[listed->program].words || place == NOWHERE)
            continue;
        draw = draw_of(listed);
        learn_in_lights(&draw, place);
        for (int material = 0; material < MATERIALS; material++) {
            draw = draw_of(listed);
            draw.land = is_land[place & ~LIGHTS] || !(place & BONES);
            of_material(&draw, material);
            learn_in_lights(&draw, place);
        }
    }
}
