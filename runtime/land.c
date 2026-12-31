#include "land.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_endian.h>
#include <SDL3/SDL_stdinc.h>

#include "gpu/texture_packs.h"
#include "gpu/textures.h"

/* docs/game-notes/archives.md */
enum {
    FILE_HASH = 0x04, FILE_REFERENCES = 0x5C, FILE_MODELS = 0x64, FILE_MAPS = 0x84, FILE_PICTURES = 0xC4, ROW_PLACE = 0x08,
    REFERENCE_ROW = 16, MODEL_ROW = 20, MAP_ROW = 16, PICTURE_ROW = 28,

    MAP_ZONES = 0x84, ZONE = 0x84, ZONE_SETTINGS = 0x04, SETTINGS_SKY = 0x38, NO_SKY = 0xFFFFFFFF,
    MAP_PLACED = 0x48, PLACED = 60, PLACED_TURN = 0x10, PLACED_SIZE = 0x1C, PLACED_MODEL = 0x2C, MODEL_HASH = 0x82,

    MESH = 0x601, GROUP = 0x603, REFERENCE = 0x608, GROUP_COUNT = 0x54, GROUP_FIRST = 0x5C, REFERENCE_TO = 0x58,
    STRIPS = 0x58, CORNERS = 0x5C, COLORS = 0x60, AFTER_COLORS = 0x64, INDICES = 0x6C, CORNER_COUNT = 0x78, INDEX_COUNT = 0x80, CORNER = 24, CORNER_NORMAL = 12, CORNER_ON = 16,
    STRIP = 20, STRIP_PICTURE = 0x04, STRIP_LOOK = 0x0C, LIGHT_ADDED = 0x04, SEEN_THROUGH = 0x08,

    PICTURE_FRAMES = 0x0C, PICTURE_FORMAT = 0x13, PICTURE_PIXELS = 0x28,
    /* The alpha test of the game, 0x96, for corners with their usual alpha */
    SOLID = 0x96, FULL = 0x80, DEEPEST = 6, MOST_GROUP = 1024
};

typedef struct { const uint8_t *data; uint32_t size; } File;
/* Where the walk is: the piece it is in, where that lies in the file, and whether a sky is above. */
typedef struct { PieceTable table; uint32_t row, place; bool sky; } Piece;

static const uint32_t row_size[PIECE_TABLES] = { REFERENCE_ROW, MODEL_ROW }, table_at[PIECE_TABLES] = { FILE_REFERENCES, FILE_MODELS };

/* Whatever lies outside is 0. */
static uint32_t word(const File *file, uint32_t at)
{
    uint32_t value;

    if (at > file->size - 4)
        return 0;
    memcpy(&value, file->data + at, 4);
    return SDL_Swap32LE(value);
}

static uint32_t half(const File *file, uint32_t at)
{
    return at <= file->size - 2 ? file->data[at] | (uint32_t)file->data[at + 1] << 8 : 0;
}

static float number(const File *file, uint32_t at)
{
    const uint32_t bits = word(file, at);
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t follow(const File *file, uint32_t at)
{
    return at + word(file, at);
}

static bool holds(const File *file, uint32_t at, uint64_t size)
{
    return at < file->size && size <= file->size - at;
}

/* Where a piece lies in the file, 0 for none. */
static uint32_t place_of(const File *file, PieceTable table, uint32_t row)
{
    return row < half(file, table_at[table]) ? word(file, follow(file, table_at[table] + 4) + row_size[table] * row + ROW_PLACE) : 0;
}

/* The map with this hash, or the only one and its hash. */
static uint32_t find_map(const File *file, uint32_t *part)
{
    const uint32_t rows = follow(file, FILE_MAPS + 4), count = half(file, FILE_MAPS);

    for (uint32_t i = 0; i < count; i++)
        if (word(file, rows + MAP_ROW * i) == *part || count == 1) {
            *part = word(file, rows + MAP_ROW * i);
            return word(file, rows + MAP_ROW * i + ROW_PLACE);
        }
    return 0;
}

static void *one_more(void *list, uint32_t count, uint32_t *room, size_t each)
{
    if (count < *room)
        return list;
    *room = *room ? *room * 2 : 256;
    return SDL_realloc(list, *room * each);
}

/* Halved until it is small, each texel the middle of four. */
static void make_small(LandMask *mask, uint32_t *pixels)
{
    uint32_t width = mask->width, height = mask->height;

    while (width > LAND_SMALL || height > LAND_SMALL) {
        const uint32_t across = width > 1 ? 2 : 1, down = height > 1 ? 2 : 1;

        for (uint32_t y = 0; y < height / down; y++)
            for (uint32_t x = 0; x < width / across; x++) {
                uint32_t sum[4] = { 0 }, texel = 0;

                for (uint32_t i = 0; i < across * down; i++)
                    for (int k = 0; k < 4; k++)
                        sum[k] += pixels[(y * down + i / across) * width + x * across + i % across] >> 8 * k & 0xFF;
                for (int k = 0; k < 4; k++)
                    texel |= sum[k] / (across * down) << 8 * k;
                pixels[y * (width / across) + x] = texel;
            }
        width /= across;
        height /= down;
    }
    mask->small = SDL_malloc(4ull * width * height);
    if (mask->small)
        memcpy(mask->small, pixels, 4ull * width * height);
    mask->small_width = width;
    mask->small_height = height;
}

static WaterKind water_of(uint32_t id)
{
    static const struct { uint32_t id; WaterKind kind; } pictures[] = {
        { 0x5B7C10C8, WATER_SEA }, { 0xE7E59613, WATER_SWAMP }, { 0xDE497B20, WATER_POOL }, { 0x8B830E3F, WATER_POOL }, { 0x2171D5F0, WATER_BROOK },
        { 0xF07FB083, WATER_FALL }, { 0x917A92FF, WATER_ICE }, { 0x020DAEF0, WATER_ICE }, { 0xFA6826F2, WATER_FOAM }, { 0x998EAA53, WATER_FOAM },
        { 0xBD430A95, WATER_LIGHT }, { 0xDF3935CD, WATER_LIGHT }
    };

    for (size_t i = 0; i < SDL_arraysize(pictures); i++)
        if (pictures[i].id == id)
            return pictures[i].kind;
    return NO_WATER;
}

static void add_waters(const File *file, uint32_t head, WaterKind kind, Land *land)
{
    const uint32_t frames = half(file, head + PICTURE_FRAMES);

    for (uint32_t i = 0; i < frames && i < 32; i++) {
        land->waters = one_more(land->waters, land->water_count, &land->water_room, sizeof *land->waters);
        land->waters[land->water_count++] = (LandWater){ follow(file, head + PICTURE_PIXELS + 4 * i), kind };
    }
}

/* The place of a picture in `masks`. One that lies in another archive counts as solid and black. */
static uint32_t picture_of(const File *file, uint32_t row, Land *land)
{
    static const uint32_t formats[] = { 0, 0, TEXTURE_FORMAT_DXT1, TEXTURE_FORMAT_DXT1, TEXTURE_FORMAT_DXT3, TEXTURE_FORMAT_A4R4G4B4, TEXTURE_FORMAT_A8R8G8B8 };
    static const uint32_t bits[] = { 0, 0, 4, 4, 8, 16, 32 };
    const uint32_t head = row < half(file, FILE_PICTURES) ? word(file, follow(file, FILE_PICTURES + 4) + PICTURE_ROW * row + ROW_PLACE) : 0;
    const uint32_t format = holds(file, head, PICTURE_PIXELS + 4) ? file->data[head + PICTURE_FORMAT] : 0;
    Texture texture = { .levels = 1, .depth = 1 };
    LandMask mask = { .picture = row, .width = half(file, head), .height = half(file, head + 2) };
    const uint32_t count = mask.width * mask.height, pixels_at = follow(file, head + PICTURE_PIXELS);
    uint32_t *pixels;
    bool holes = false;

    for (uint32_t i = 0; i < land->mask_count; i++)
        if (land->masks[i].picture == row)
            return i;
    land->masks = one_more(land->masks, land->mask_count, &land->mask_room, sizeof *land->masks);
    if (head && format < SDL_arraysize(formats) && formats[format] && count && mask.width <= 1024 && mask.height <= 1024
        && holds(file, pixels_at, (uint64_t)count * bits[format] / 8) && (pixels = SDL_malloc(4ull * count))) {
        texture.format = formats[format];
        texture.width = mask.width;
        texture.height = mask.height;
        texture_decode_first(&texture, file->data + pixels_at, NULL, pixels);
        mask.solid = SDL_malloc(count);
        for (uint32_t i = 0; mask.solid && i < count; i++) {
            holes |= !(mask.solid[i] = pixels[i] >> 24 > SOLID);
            for (int k = 0; k < 3; k++)
                mask.color[k] += (float)(pixels[i] >> (16 - 8 * k) & 0xFF) / (255.0f * (float)count);
        }
        mask.id = texture_id(&texture, file->data + pixels_at, (size_t)count * bits[format] / 8);
        if ((mask.water = water_of(mask.id)) != NO_WATER)
            add_waters(file, head, mask.water, land);
        make_small(&mask, pixels);
        SDL_free(pixels);
        if (!holes) {
            SDL_free(mask.solid);
            mask.solid = NULL;
        }
    }
    land->masks[land->mask_count++] = mask;
    return land->mask_count - 1;
}

/* Lava as the shader knows it: orange to red, hardly any blue, and painted bright. */
static bool glows(const float color[3])
{
    return color[0] > 0.6f && color[2] < 0.16f && color[1] > 0.1f * color[0] && color[1] < 0.72f * color[0];
}

static void add_colors(LandTriangle *triangle, const float picture[3], LandCorner *const corners[3], Land *land)
{
    LandGlow glow;

    for (int k = 0; k < 3; k++) {
        triangle->color[k] = triangle->outside[k] = 0;
        for (int i = 0; i < 3; i++) {
            triangle->color[k] += picture[k] * (float)(corners[i]->color >> (16 - 8 * k) & 0xFF) / (3 * 128.0f);
            triangle->outside[k] += corners[i]->normal[k];
        }
    }
    memcpy(glow.color, triangle->color, sizeof glow.color);
    /* The shore of a lake is painted darker, but it is lava all the same. */
    for (int i = 0; i < 3; i++)
        corners[i]->glows |= glows(picture);
    if (!glows(glow.color))
        return;
    memcpy(glow.at, triangle->at, sizeof glow.at);
    land->glows = one_more(land->glows, land->glow_count, &land->glow_room, sizeof *land->glows);
    land->glows[land->glow_count++] = glow;
}

static void put(const File *file, const float matrix[4][3], uint32_t corner, float out[3])
{
    const float x = number(file, corner), y = number(file, corner + 4), z = number(file, corner + 8);

    for (int i = 0; i < 3; i++)
        out[i] = x * matrix[0][i] + y * matrix[1][i] + z * matrix[2][i] + matrix[3][i];
}

/* Packed in 11, 11 and 10 bits. */
static void turn(const float matrix[4][3], uint32_t packed, float out[3])
{
    const float x = (float)((int32_t)(packed << 21) >> 21), y = (float)((int32_t)(packed << 10) >> 21), z = (float)((int32_t)packed >> 22) * 2;
    float size = 0;

    for (int i = 0; i < 3; i++) {
        out[i] = x * matrix[0][i] + y * matrix[1][i] + z * matrix[2][i];
        size += out[i] * out[i];
    }
    for (int i = 0; i < 3; i++)
        out[i] = size > 0 ? out[i] / sqrtf(size) : i == 1;
}

/* Tufts and flowers, as long as nothing in the mesh is solid. */
static bool is_low(const File *file, uint32_t corners, uint32_t count)
{
    const float highest = 2.5f;
    float low = 1e9f, high = -1e9f;

    for (uint32_t i = 0; i < count; i++) {
        low = SDL_min(low, number(file, corners + CORNER * i + 4));
        high = SDL_max(high, number(file, corners + CORNER * i + 4));
    }
    return high - low < highest;
}

static void add_corners(const File *file, uint32_t mesh, uint32_t count, const float matrix[4][3], const Piece *piece, Land *land)
{
    const uint32_t corners = follow(file, mesh + CORNERS), colors = follow(file, mesh + COLORS);
    /* The second paint begins at a multiple of 32 bytes behind the first. */
    const uint32_t second = colors + ((4 * count + 31) & ~31u);
    const bool heals = follow(file, mesh + AFTER_COLORS) == second + 4 * count;
    LandMesh known = { piece->table, piece->row, corners - piece->place, land->corner_count, count, land->triangle_count, 0, heals ? second - corners : 0, true, { { 0 } } };

    memcpy(known.matrix, matrix, sizeof known.matrix);
    for (uint32_t i = 0; i < count; i++)
        known.full &= word(file, colors + 4 * i) >> 24 >= FULL && (!heals || word(file, second + 4 * i) >> 24 >= FULL);
    land->meshes = one_more(land->meshes, land->mesh_count, &land->mesh_room, sizeof *land->meshes);
    land->meshes[land->mesh_count++] = known;
    for (uint32_t i = 0; i < count; i++) {
        LandCorner *to;

        land->corners = one_more(land->corners, land->corner_count, &land->corner_room, sizeof *land->corners);
        to = &land->corners[land->corner_count++];
        put(file, matrix, corners + CORNER * i, to->at);
        turn(matrix, word(file, corners + CORNER * i + CORNER_NORMAL), to->normal);
        to->color = word(file, colors + 4 * i);
        to->healed = heals ? word(file, second + 4 * i) : to->color;
        to->sky = piece->sky;
        to->glows = 0;
    }
}

/* What looks up, but no light that is added. */
static void add_sheets(const File *file, const uint32_t of[3], bool turned, uint32_t first_corner, uint32_t corners, uint32_t picture, uint32_t look, Land *land)
{
    const float steepest = 0.35f;
    const LandMask *mask = &land->masks[picture];
    const float *at[3];
    float normal[3], size = 0;
    LandSheet sheet = { .picture = picture, .blended = (look & SEEN_THROUGH) != 0 };

    if (look & LIGHT_ADDED || !mask->small)
        return;
    for (int i = 0; i < 3; i++) {
        sheet.corner[i] = first_corner + of[i];
        at[i] = land->corners[sheet.corner[i]].at;
        for (int k = 0; k < 2; k++)
            sheet.on[i][k] = number(file, corners + CORNER * of[i] + CORNER_ON + 4 * (uint32_t)k);
    }
    for (int k = 0; k < 3; k++) {
        const int a = (k + 1) % 3, b = (k + 2) % 3;

        normal[k] = (at[1][a] - at[0][a]) * (at[2][b] - at[0][b]) - (at[1][b] - at[0][b]) * (at[2][a] - at[0][a]);
        size += normal[k] * normal[k];
    }
    if (size < 1e-8f || normal[1] * normal[1] < steepest * steepest * size || (normal[1] < 0) != turned)
        return;
    land->sheets = one_more(land->sheets, land->sheet_count, &land->sheet_room, sizeof *land->sheets);
    land->sheets[land->sheet_count++] = sheet;
}

static void add_mesh(const File *file, uint32_t mesh, const float matrix[4][3], const Piece *piece, Land *land)
{
    const uint32_t corners = follow(file, mesh + CORNERS), indices = follow(file, mesh + INDICES), count = word(file, mesh + CORNER_COUNT);
    const uint32_t index_count = word(file, mesh + INDEX_COUNT), first_triangle = land->triangle_count, first_corner = land->corner_count;
    const bool mirrored = matrix[0][0] * (matrix[1][1] * matrix[2][2] - matrix[1][2] * matrix[2][1]) - matrix[0][1] * (matrix[1][0] * matrix[2][2] - matrix[1][2] * matrix[2][0])
                              + matrix[0][2] * (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]) < 0;
    bool solid = false;

    if (!count || count > 65536 || index_count > 1 << 20 || !holds(file, corners, (uint64_t)CORNER * count) || !holds(file, indices, 2ull * index_count))
        return;
    add_corners(file, mesh, count, matrix, piece, land);
    for (uint32_t strip = follow(file, mesh + STRIPS), at = 0; at + 2 < index_count; strip += STRIP) {
        const uint32_t triangles = word(file, strip);
        const uint32_t look = word(file, strip + STRIP_LOOK);
        const bool shades = !(look & (SEEN_THROUGH | LIGHT_ADDED));
        const uint32_t picture = picture_of(file, half(file, strip + STRIP_PICTURE), land);
        const uint32_t mask = shades && land->masks[picture].solid ? picture + 1 : 0;

        if (!triangles || triangles > index_count - at - 2)
            break;
        solid |= shades && !mask;
        for (uint32_t i = 0; i < triangles; i++) {
            /* Every second one of a strip, and all of what is placed as in a mirror. */
            const bool turned = (i & 1) != mirrored;
            uint32_t of[3];
            LandTriangle *to;

            for (uint32_t k = 0; k < 3; k++)
                of[k] = half(file, indices + 2 * (at + i + k));
            if (of[0] == of[1] || of[1] == of[2] || of[0] == of[2] || of[0] >= count || of[1] >= count || of[2] >= count)
                continue;
            add_sheets(file, of, turned, first_corner, corners, picture, look, land);
            if (land->masks[picture].water == WATER_FALL) {
                land->falls = one_more(land->falls, land->fall_count, &land->fall_room, sizeof *land->falls);
                for (uint32_t k = 0; k < 3; k++)
                    memcpy(land->falls[land->fall_count].at[k], land->corners[first_corner + of[k]].at, sizeof land->falls->at[k]);
                land->fall_count++;
            }
            if (!shades)
                continue;
            land->triangles = one_more(land->triangles, land->triangle_count, &land->triangle_room, sizeof *land->triangles);
            to = &land->triangles[land->triangle_count++];
            to->mask = mask;
            to->turned = turned;
            to->water = land->masks[picture].water != NO_WATER;
            for (uint32_t k = 0; k < 3; k++) {
                memcpy(to->at[k], land->corners[first_corner + of[k]].at, sizeof to->at[k]);
                to->on[k][0] = number(file, corners + CORNER * of[k] + CORNER_ON);
                to->on[k][1] = number(file, corners + CORNER * of[k] + CORNER_ON + 4);
            }
            add_colors(to, land->masks[picture].color, (LandCorner *const[3]){ &land->corners[first_corner + of[0]], &land->corners[first_corner + of[1]],
                     &land->corners[first_corner + of[2]] }, land);
        }
        at += triangles + 2;
    }
    /* Each blade would be lit by itself: they take the light of the ground and throw no shadow. */
    if (!solid && is_low(file, corners, count)) {
        land->triangle_count = first_triangle;
        for (uint32_t i = first_corner; i < land->corner_count; i++)
            turn(matrix, 1023u << 11, land->corners[i].normal);
    }
    land->meshes[land->mesh_count - 1].triangles = land->triangle_count - first_triangle;
}

static void add_model(const File *file, uint32_t model, const float matrix[4][3], const Piece *piece, int depth, Land *land)
{
    if (depth > (int)DEEPEST || !model)
        return;
    switch (word(file, model)) {
    case MESH:
        add_mesh(file, model, matrix, piece, land);
        break;
    case GROUP:
        for (uint32_t i = 0; i < word(file, model + GROUP_COUNT) && i < MOST_GROUP; i++)
            add_model(file, follow(file, model + GROUP_FIRST + 4 * i), matrix, piece, depth + 1, land);
        break;
    case REFERENCE: {
        const uint32_t row = half(file, model + REFERENCE_TO);
        const Piece other = { PIECE_REFERENCE, row, place_of(file, PIECE_REFERENCE, row), piece->sky };

        add_model(file, other.place, matrix, &other, depth + 1, land);
        break;
    }
    }
}

static void multiply(float out[3][3], const float a[3][3], const float b[3][3])
{
    float sum[3][3] = { { 0 } };

    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            for (int j = 0; j < 3; j++)
                sum[i][j] += a[i][k] * b[k][j];
    memcpy(out, sum, sizeof sum);
}

/* The angles are about x, y and z; the turn about y comes first, then x, then z. */
static void placed_matrix(const File *file, uint32_t row, float out[4][3])
{
    const float x = number(file, row + PLACED_TURN), y = number(file, row + PLACED_TURN + 4), z = number(file, row + PLACED_TURN + 8);
    const float about_y[3][3] = { { cosf(y), 0, -sinf(y) }, { 0, 1, 0 }, { sinf(y), 0, cosf(y) } };
    const float about_x[3][3] = { { 1, 0, 0 }, { 0, cosf(x), sinf(x) }, { 0, -sinf(x), cosf(x) } };
    const float about_z[3][3] = { { cosf(z), sinf(z), 0 }, { -sinf(z), cosf(z), 0 }, { 0, 0, 1 } };
    float all[3][3];

    multiply(all, about_y, about_x);
    multiply(all, all, about_z);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            out[i][j] = all[i][j] * number(file, row + PLACED_SIZE + 4 * (uint32_t)i);
    for (int j = 0; j < 3; j++)
        out[3][j] = number(file, row + 4 * (uint32_t)j);
}

bool land_read(const uint8_t *data, uint32_t size, uint32_t part, Land *land)
{
    static const float as_it_is[4][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 0 } };
    const File file = { data, size };
    uint32_t map, placed;

    memset(land, 0, sizeof *land);
    if (size < 256 || !(map = find_map(&file, &part)))
        return false;
    land->level = word(&file, FILE_HASH);
    land->part = part;
    for (uint32_t i = 0; i < half(&file, map + MAP_ZONES); i++) {
        const uint32_t zone = map + MAP_ZONES + 4 + ZONE * i, row = word(&file, zone);
        const bool sky = word(&file, follow(&file, zone + ZONE_SETTINGS) + SETTINGS_SKY) != NO_SKY;
        const Piece piece = { PIECE_REFERENCE, row, place_of(&file, PIECE_REFERENCE, row), sky };

        land->sky |= sky;
        add_model(&file, piece.place, as_it_is, &piece, 0, land);
    }
    placed = follow(&file, map + MAP_PLACED + 4) + 4;
    for (uint32_t i = 0; i < half(&file, map + MAP_PLACED); i++) {
        const uint32_t model = word(&file, placed + PLACED * i + PLACED_MODEL), row = model & 0xFFFF;
        const Piece piece = { PIECE_MODEL, row, place_of(&file, PIECE_MODEL, row), true };
        float matrix[4][3];

        if (model >> 24 != MODEL_HASH)
            continue;
        placed_matrix(&file, placed + PLACED * i, matrix);
        add_model(&file, piece.place, matrix, &piece, 0, land);
    }
    return land->triangle_count != 0;
}

void land_open(Land *land)
{
    float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };

    /* With one of its own such a level names no other. */
    for (uint32_t i = 0; i < land->corner_count; i++)
        land->corners[i].sky = true;
    for (uint32_t i = 0; i < land->corner_count; i++)
        for (int k = 0; k < 3; k++) {
            low[k] = SDL_min(low[k], land->corners[i].at[k]);
            high[k] = SDL_max(high[k], land->corners[i].at[k]);
        }
    for (uint32_t i = 0; i < land->mesh_count; i++) {
        const LandMesh *mesh = &land->meshes[i];
        float from[3] = { 1e9f, 1e9f, 1e9f }, to[3] = { -1e9f, -1e9f, -1e9f };

        for (uint32_t c = mesh->corner; c < mesh->corner + mesh->count; c++)
            for (int k = 0; k < 3; k++) {
                from[k] = SDL_min(from[k], land->corners[c].at[k]);
                to[k] = SDL_max(to[k], land->corners[c].at[k]);
            }
        /* A dome can be made of two halves, and a box of single walls. */
        if ((to[0] - from[0]) * (to[2] - from[2]) < 0.4f * (high[0] - low[0]) * (high[2] - low[2]) || to[1] < high[1] - 1)
            continue;
        for (uint32_t t = mesh->triangle; t < mesh->triangle + mesh->triangles; t++)
            memset(land->triangles[t].at, 0, sizeof land->triangles[t].at);
        for (uint32_t c = mesh->corner; c < mesh->corner + mesh->count; c++) {
            memset(land->corners[c].at, 0, sizeof land->corners[c].at);
            land->corners[c].sky = false;
        }
    }
}

void land_close(Land *land, float x, float z, float around, float low, float high)
{
    for (uint32_t i = 0; i < land->corner_count; i++) {
        LandCorner *corner = &land->corners[i];

        if (hypotf(corner->at[0] - x, corner->at[2] - z) < around && corner->at[1] > low && corner->at[1] < high)
            corner->sky = false;
    }
}

void land_free(Land *land)
{
    for (uint32_t i = 0; i < land->mask_count; i++) {
        SDL_free(land->masks[i].solid);
        SDL_free(land->masks[i].small);
    }
    SDL_free(land->triangles);
    SDL_free(land->masks);
    SDL_free(land->meshes);
    SDL_free(land->corners);
    SDL_free(land->glows);
    SDL_free(land->sheets);
    SDL_free(land->waters);
    SDL_free(land->falls);
    memset(land, 0, sizeof *land);
}
