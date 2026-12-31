#ifndef HEROS_TAIL_LAND_H
#define HEROS_TAIL_LAND_H

/* Everything in a level that stands still: its land and what is placed on it (docs/game-notes/archives.md#maps). It is read from
 * the level's file on the disc, as the game only has the pieces in memory that are near. */

#include <stdbool.h>
#include <stdint.h>

/* What a picture shows. The word of its kind in the file is 0 for most water, so they are told by their numbers in texture packs. FOAM lies
 * over the same corners as the water, and LIGHT is what plays on the ground below. */
typedef enum { NO_WATER, WATER_SEA, WATER_SWAMP, WATER_POOL, WATER_BROOK, WATER_FALL, WATER_ICE, WATER_FOAM, WATER_LIGHT } WaterKind;

/* `mask` is 0 for a triangle without holes, else the place of its picture in `masks` and 1. `outside` is roughly where it looks,
 * `color` how it is painted on the mean, 1 for the full brightness of a texture. `turned` says that its corners run the other way round, by
 * which its front is known for certain: the normals of some meadows point into the ground. */
typedef struct { float at[3][3], on[3][2], outside[3], color[3]; uint32_t mask; bool turned, water; } LandTriangle;
/* Where a picture is solid, `width` times `height` bytes, and its mean colour. `id` is its number in texture packs, `small` the picture
 * itself with at most LAND_SMALL texels to a side, as 0xAARRGGBB. */
enum { LAND_SMALL = 64 };
typedef struct { uint32_t picture, width, height; uint8_t *solid; float color[3]; uint32_t id, small_width, small_height, *small; WaterKind water; } LandMask;
/* Where in the file a picture of water begins. One that moves has several. */
typedef struct { uint32_t at; WaterKind kind; } LandWater;
/* A piece of a waterfall. */
typedef struct { float at[3][3]; } LandFall;
/* `healed` is its colour once the dark crystal nearby is broken, elsewhere the same as `color`. */
typedef struct { float at[3], normal[3]; uint32_t color, healed; uint8_t sky, glows; } LandCorner;
/* A triangle of the ground, in the order in which the game draws them. The ground often lies in several sheets over the same corners, of
 * which the later ones are blended over the first. `corner` are places in `corners`, `picture` is one in `masks`. */
typedef struct { uint32_t corner[3], picture; float on[3][2]; bool blended; } LandSheet;
/* Lava. */
typedef struct { float at[3][3], color[3]; } LandGlow;

/* The tables of a file whose rows say where a piece is once it is loaded. */
typedef enum { PIECE_REFERENCE, PIECE_MODEL, PIECE_TABLES } PieceTable;
/* A mesh in one place: the piece it belongs to, how far in that its corners begin, which ones of `corners` and
 * `triangles` are its own, how far behind its corners its colours for healed land begin, 0 for none, and its matrix as rows for x, y, z and 1. */
typedef struct {
    PieceTable table;
    uint32_t row, offset, corner, count, triangle, triangles, healed;
    bool full;                  /* the paint of no corner is seen through */
    float matrix[4][3];
} LandMesh;

typedef struct {
    uint32_t level, part;
    bool sky;                   /* some of it lies below one */
    LandTriangle *triangles;
    LandMask *masks;
    LandMesh *meshes;
    LandCorner *corners;
    LandGlow *glows;
    LandSheet *sheets;
    LandWater *waters;
    LandFall *falls;
    uint32_t triangle_count, mask_count, mesh_count, corner_count, glow_count, sheet_count, water_count, fall_count;
    uint32_t triangle_room, mask_room, mesh_room, corner_room, glow_room, sheet_room, water_room, fall_room;
} Land;

/* One map of a level's file, or its only one. False when there is nothing. Any thread. */
bool land_read(const uint8_t *file, uint32_t size, uint32_t part, Land *land);
/* Takes away whatever encloses a whole level as its sky, which would leave it in the dark. */
void land_open(Land *land);
/* No sky is seen from there. */
void land_close(Land *land, float x, float z, float around, float low, float high);
void land_free(Land *land);

#endif
