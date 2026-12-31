#ifndef HT_GPU_SHADERS_H
#define HT_GPU_SHADERS_H

#include <stdbool.h>
#include <stdint.h>

#include "text.h"

enum { VERTEX_CONSTANTS = 192, VERTEX_PROGRAM_SLOTS = 136 };

/* The uniform blocks "Draw" of the two shaders, in std140 layout. */
typedef struct {
    float screen[4];            /* 2 / width, 2 / height, 1 / deepest, how far what D3D moved goes on */
    float fog[4];               /* bias, scale, mode - 0x800, enabled */
    float point[4];             /* size, what to multiply it by, 1 with a W buffer, depth offset */
    float wide[4];              /* what to multiply x by, from -1 to 1 across the screen, and what to add */
} VertexUniforms;

typedef struct {
    float factor0[8][4], factor1[8][4];
    float final0[4], final1[4];
    float fog_color[4];
    float texture_scale[4][4];  /* what makes a coordinate 0 to 1 */
    float border_color[4][4];
    float alpha_ref[4];
} PixelUniforms;

/* The blocks "Sun" of both, for what the sun shines on (sunlight.h). */
typedef struct {
    float place[3][4];          /* rows that make a place in the world of x, y and w on the screen, and 1 */
    float paint[4];             /* how much of what is painted anew counts, 0 to 1 */
} SunVertex;

enum { SUN_AREAS = 8 };

typedef struct {
    float across[4], down[4], toward[4];    /* rows from a place in the world to its texel on the map and its nearness to the sun */
    float direction[4];
    float light[4], shade[4];   /* and from where to where paint counts as dark */
    float size[4];              /* 1 / width, 1 / height, how far nearness goes and how large a texel is in the world */
    /* The same for the map of figures, with places from 0 to 1 and how far from the sun. */
    float figure_across[4], figure_down[4], figure_away[4];
    float figure_whole[4];      /* from where to where on it there are any, and then one by one */
    float figure_area[SUN_AREAS][4];
    float figures[4];           /* how many of those, texels to a side, from where on farther counts, and one over until where */
} SunPixel;

/* The block "Lamps", for the light of fire and magic (lamps.h) and how open the ground is (bounce.h). */
enum { LAMPS = 12 };
typedef struct {
    float at[LAMPS][4];         /* a place in the world, and 1 / how far its light goes, squared */
    float color[LAMPS][4];      /* and 1 / the distance squared at which half of it is left */
    float count[4];
    float ground[4];            /* where its texels begin, x and z, how many to a unit, and how much of it counts */
    float ground_size[4];       /* height 0 and how far 1 is above it, and how many texels */
} LampPixel;

/* What a vertex shader is made for beside its program. SUNLIT adds the normal and how much sky there is as input 1, PAINTED how
 * the paint is changed (bounce.h) as input PAINT, the only one that no program of the game reads. MIRRORED puts everything where the water
 * mirrors it, with its height above that as depth, so that nothing below it is seen (passes.h). */
enum { VERTEX_FLAT = 1, VERTEX_SUNLIT = 2, VERTEX_PAINTED = 4, VERTEX_MIRRORED = 8, PAINT = 15 };

/* The number of instructions from `start` to the last one, 0 when the program
 * has no end, and the attributes it reads as a mask. */
uint32_t vertex_program_length(const uint32_t (*program)[4], uint32_t start);
uint32_t vertex_program_inputs(const uint32_t (*program)[4], uint32_t start);
/* Whether it takes positions on the screen, without Direct3D's transform from the camera to there. */
int vertex_program_is_flat(const uint32_t (*program)[4], uint32_t start);
void vertex_shader_write(Text *out, const uint32_t (*program)[4], uint32_t start, int kind);

enum { TEXTURE_PLAIN, TEXTURE_CUBE, TEXTURE_VOLUME };
enum { BORDER_U = 1, BORDER_V = 2, BORDER_W = 4 };

/* The texture is made larger with smooth edges. */
enum { SMOOTHED = 8 };

/* What a style makes of a draw. */
enum {
    SUN_SHINES = 1,
    SUN_FIGURES = 2,            /* its second texture has the shadows of figures */
    LAMPS_SHINE = 8,            /* fire and magic shine on it */
    LIGHT_ALONE = 16,           /* for tests: its texture is left out, so that only the light is seen */
    MIRRORS = 64,               /* ice, a swamp, a pool or a brook, which mirror what stands around them (water.h) */
    /* Instead of all that: */
    SUN_SEES = 4,               /* a figure as the sun sees it, which is only how far away it is */
    IS_WATER = 32               /* the sea */
};

/* What a pixel shader depends on. Compared with memcmp: unused parts stay 0. */
typedef struct {
    uint32_t color_icw[8], alpha_icw[8], color_ocw[8], alpha_ocw[8];
    uint32_t final0, final1, control, stage_program, clip_planes;
    uint32_t alpha_func;        /* 0: no test */
    uint32_t flat;
    uint32_t sun;               /* SUN_SHINES, SUN_FIGURES, LAMPS_SHINE and MIRRORS, or SUN_SEES or IS_WATER */
    uint32_t every_sample;      /* runs for each sample: holes in textures get smooth edges */
    struct {
        uint8_t kind;           /* TEXTURE_PLAIN, TEXTURE_CUBE or TEXTURE_VOLUME */
        uint8_t opaque;         /* alpha reads 1, only where it is read */
        uint8_t alpha_kill;
        uint8_t border;         /* BORDER_U, BORDER_V and BORDER_W, and SMOOTHED */
    } texture[4];
} PixelState;

/* Fills everything but `sun`, `every_sample` and `texture`. */
void pixel_state_read(PixelState *state, const uint32_t *reg);
/* What is drawn without fog gets the shader for fog, which has to be told that there is none then: half as many are needed that way.
 * Whether it was changed. */
bool pixel_state_with_fog(PixelState *state);
/* Whether texture stage `stage` samples a texture. The samplers are bound in
 * the order of the stages, without gaps. */
int pixel_stage_samples(uint32_t stage_program, int stage);
/* Whether the combiners look at the alpha of that texture. */
bool pixel_state_reads_alpha(const PixelState *state, int stage);
void pixel_shader_write(Text *out, const PixelState *state);
/* The block "Sun" as the pixel shader's second one, and figure_covers(), how much the shadow of a figure covers sun_at. */
void pixel_shader_write_figures(Text *out);

/* What the vertex shader hands to the pixel shader; `direction` is in or out,
 * and for the texture coordinates `coordinates`. */
void shader_varyings(Text *out, const char *direction, const char *coordinates, int flat);

#endif
