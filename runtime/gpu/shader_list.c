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
/* The game takes a different one for the same thing while one of its lights shines on it. */
static Program lit[SDL_arraysize(listed_programs)];

void shader_list_open(const void *xbe, size_t size)
{
    /* Direct3D keeps a program behind this word, with the number of instructions in its upper half. */
    enum { PROGRAM = 0x2078, INSTRUCTION = 16 };
    /* The first ones are a table by what they do (docs/game-notes/graphics.md#vertex-programs). */
    enum { TABLE = 512, LIT = 8 };
    static Program table[TABLE];
    int places[SDL_arraysize(listed_programs)] = { 0 };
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
            places[i] = number < TABLE ? (int)number : LIT;
            found++;
        }
        number++;
    }
    for (size_t i = 0; i < SDL_arraysize(programs); i++)
        if (programs[i].words && !(places[i] & LIT))
            lit[i] = table[places[i] | LIT];
    if (found < SDL_arraysize(programs))
        fprintf(stderr, "[GPU] %u of %u vertex programs are on this disc\n", found, (uint32_t)SDL_arraysize(programs));
}

/* Whether there is fog and whether alpha is written is the same for a whole level, and any other one can have it the other way round. */
static void learn_with(const Program *program, bool is_lit, const ListedDraw *draw, const PixelState *given, int kind)
{
    const bool in_world = !vertex_program_is_flat((const uint32_t (*)[4])program->words, 0) && listed_states[draw->state].has_depth;
    PixelState look = *given;
    const ListedInputs *inputs = &listed_inputs[draw->inputs];
    const uint32_t ours = (kind & VERTEX_SUNLIT ? 1u << 1 : 0) | (kind & VERTEX_PAINTED ? 1u << PAINT : 0);
    PipelineState state = listed_states[draw->state];

    for (uint32_t location = 0, next = 0; location < 16; location++) {
        const int listed = next < inputs->count && inputs->input[next].location == location;

        if (ours >> location & 1)
            vertices_add_input(&state, location, location == PAINT ? SDL_GPU_VERTEXELEMENTFORMAT_UINT2 : SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM);
        else if (listed)
            vertices_add_input(&state, location, (SDL_GPUVertexElementFormat)inputs->input[next].format);
        else if (is_lit && location == NORMAL)
            vertices_add_input(&state, location, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3);
        next += (uint32_t)listed;
    }
    if (in_world)
        pixel_state_with_fog(&look);
    known_learn((const uint32_t (*)[4])program->words, program->length, kind, &look, &state);
    if (!in_world)
        return;
    state.color_mask ^= SDL_GPU_COLORCOMPONENT_A;
    known_learn((const uint32_t (*)[4])program->words, program->length, kind, &look, &state);
}

static void learn(const ListedDraw *draw, const PixelState *look, int kind)
{
    learn_with(&programs[draw->program], false, draw, look, kind);
    if (lit[draw->program].words)
        learn_with(&lit[draw->program], true, draw, look, kind);
}

/* As it is on the disc. Letters and small pictures also with smooth edges, which a larger picture gives them. */
static void learn_plain(const ListedDraw *draw)
{
    PixelState look = listed_looks[draw->look];
    const int kind = look.flat ? VERTEX_FLAT : 0;

    learn(draw, &look, kind);
    if (vertex_program_is_flat((const uint32_t (*)[4])programs[draw->program].words, 0) && pixel_stage_samples(look.stage_program, 0)
        && look.texture[0].kind == TEXTURE_PLAIN) {
        look.texture[0].border |= SMOOTHED;
        learn(draw, &look, kind);
    }
}

/* As draw() in renderer.c changes land for the sun and for lamps. */
static void learn_lit(const ListedDraw *draw, int sun)
{
    PixelState look = listed_looks[draw->look];
    const int kind = (look.flat ? VERTEX_FLAT : 0) | VERTEX_SUNLIT | (sun & LAMPS_SHINE ? VERTEX_PAINTED : 0);

    look.sun = (uint32_t)sun;
    learn(draw, &look, kind);
    if (look.alpha_func && !listed_states[draw->state].blend) {
        look.alpha_func = look.every_sample = 0;
        learn(draw, &look, kind);
    }
}

void shader_list_learn(int sun, int light)
{
    const int lamps = light ? LAMPS_SHINE : 0;

    /* The title comes first and draws its land before it knows of any light. */
    for (size_t i = 0; i < SDL_arraysize(listed_draws); i++)
        if (programs[listed_draws[i].program].words)
            learn_plain(&listed_draws[i]);
    for (size_t i = 0; i < SDL_arraysize(listed_draws); i++) {
        const ListedDraw *draw = &listed_draws[i];

        if (!draw->land || !programs[draw->program].words)
            continue;
        /* Below ground there are lamps, but no sun. */
        if (lamps)
            learn_lit(draw, lamps);
        if (sun)
            learn_lit(draw, SUN_SHINES | lamps);
        if (sun && pixel_stage_samples(listed_looks[draw->look].stage_program, 1))
            learn_lit(draw, SUN_SHINES | SUN_FIGURES | lamps);
    }
}
