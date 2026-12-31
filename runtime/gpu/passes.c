#include "passes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PASSES = 256, READS = 12, TEXTURES = 64 };

typedef enum {
    OP_VIEWPORT, OP_SCISSOR, OP_BLEND_COLOR, OP_STENCIL, OP_PIPELINE, OP_VERTEX_DATA, OP_PIXEL_DATA, OP_TEXTURES, OP_DRAW,
    OP_DRAW_INDEXED, OP_DRAW_OWN
} OpKind;

typedef struct { uint32_t kind, size; } Op;     /* and `size` bytes behind it */
typedef struct { SDL_GPUGraphicsPipeline *pipeline, *mirrored; bool sky; } PipelineOp;
typedef struct { uint32_t vertex_offset, index_offset, wide, count; } IndexedDraw;
typedef struct { SDL_GPUBuffer *first, *second, *indices; uint32_t offset, wide, first_index, count, times; } OwnDraw;

typedef struct {
    Targets targets;
    SDL_GPUTexture *resolved;           /* the picture that is made of the samples at the end */
    int only_resolves;                  /* nothing is drawn */
    int draws, tests;                   /* anything at all, and with the depth or the stencil */
    int mirrors;                        /* it shows the mirror */
    SDL_GPUTexture *reads[READS];
    uint32_t read_count;
    uint32_t start, end;                /* of its commands */
    int next, last;                     /* the passes that were joined to it, -1 for none */
} Pass;

static Pass passes[PASSES];
static uint32_t count, number;
static int open = -1;

static Mirror mirror;

static uint8_t *ops;
static uint32_t used, room;

/* What is not in here was stored. */
static struct { const SDL_GPUTexture *texture; int dropped, needed; } known[TEXTURES];

static void *add(OpKind kind, uint32_t size)
{
    const uint32_t whole = (uint32_t)sizeof(Op) + ((size + 7) & ~7u);
    Op *op;

    if (used + whole > room) {
        room = SDL_max(2 * room, used + whole + (1 << 20));
        ops = SDL_realloc(ops, room);
        if (!ops) {
            fprintf(stderr, "[GPU] out of memory for the commands of a frame\n");
            abort();
        }
    }
    op = (Op *)(ops + used);
    *op = (Op){ kind, whole };
    used += whole;
    passes[open].end = used;
    return op + 1;
}

uint32_t passes_number(void)
{
    return number;
}

int passes_waiting(void)
{
    return count != 0;
}

static Pass *begin(void)
{
    if (count == PASSES) {
        fprintf(stderr, "[GPU] more than %d passes in a frame\n", PASSES);
        abort();
    }
    passes[count] = (Pass){ .start = used, .end = used, .next = -1, .last = (int)count };
    number++;
    return &passes[count++];
}

void passes_target(const Targets *targets)
{
    const int clears = targets->clear_color || targets->clear_depth || targets->clear_stencil;

    if (open >= 0 && !clears && passes[open].targets.color == targets->color && passes[open].targets.depth == targets->depth)
        return;
    begin()->targets = *targets;
    open = (int)count - 1;
}

void passes_reads(SDL_GPUTexture *picture)
{
    Pass *pass = &passes[open];

    for (uint32_t i = 0; i < pass->read_count; i++)
        if (pass->reads[i] == picture)
            return;
    if (pass->read_count == READS) {
        fprintf(stderr, "[GPU] a pass shows more than %d pictures of other passes\n", READS);
        abort();
    }
    pass->reads[pass->read_count++] = picture;
}

void passes_resolve(SDL_GPUTexture *samples, SDL_GPUTexture *picture)
{
    Pass *pass = begin();

    pass->targets.color = samples;
    pass->resolved = picture;
    pass->only_resolves = 1;
    open = -1;
}

void pass_viewport(float width, float height)
{
    *(SDL_GPUViewport *)add(OP_VIEWPORT, sizeof(SDL_GPUViewport)) = (SDL_GPUViewport){ 0, 0, width, height, 0, 1 };
}

void pass_scissor(SDL_Rect area)
{
    *(SDL_Rect *)add(OP_SCISSOR, sizeof area) = area;
}

void pass_blend_color(SDL_FColor color)
{
    *(SDL_FColor *)add(OP_BLEND_COLOR, sizeof color) = color;
}

void pass_stencil(uint8_t reference)
{
    *(uint8_t *)add(OP_STENCIL, 1) = reference;
}

void pass_pipeline(SDL_GPUGraphicsPipeline *pipeline, int tests)
{
    pass_pipeline_mirrored(pipeline, tests, NULL, false);
}

void pass_pipeline_mirrored(SDL_GPUGraphicsPipeline *pipeline, int tests, SDL_GPUGraphicsPipeline *mirrored, bool sky)
{
    *(PipelineOp *)add(OP_PIPELINE, sizeof(PipelineOp)) = (PipelineOp){ pipeline, mirrored, sky };
    passes[open].tests |= tests != 0;
}

void pass_vertex_data(uint32_t slot, const void *data, uint32_t size)
{
    uint32_t *to = add(OP_VERTEX_DATA, 8 + size);

    to[0] = slot;
    to[1] = size;
    memcpy(to + 2, data, size);
}

void pass_pixel_data(uint32_t slot, const void *data, uint32_t size)
{
    uint32_t *to = add(OP_PIXEL_DATA, 8 + size);

    to[0] = slot;
    to[1] = size;
    memcpy(to + 2, data, size);
}

void pass_textures(const SDL_GPUTextureSamplerBinding *textures, uint32_t texture_count)
{
    memcpy(add(OP_TEXTURES, texture_count * (uint32_t)sizeof *textures), textures, texture_count * sizeof *textures);
}

void pass_draw(uint32_t vertices)
{
    *(uint32_t *)add(OP_DRAW, sizeof vertices) = vertices;
    passes[open].draws = 1;
}

void pass_draw_indexed(uint32_t vertex_offset, uint32_t index_offset, int wide, uint32_t index_count)
{
    *(IndexedDraw *)add(OP_DRAW_INDEXED, sizeof(IndexedDraw)) = (IndexedDraw){ vertex_offset, index_offset, wide != 0, index_count };
    passes[open].draws = 1;
}

void pass_draw_own(SDL_GPUBuffer *first, uint32_t offset, SDL_GPUBuffer *second, SDL_GPUBuffer *indices, int wide, uint32_t first_index,
                   uint32_t index_count, uint32_t times)
{
    *(OwnDraw *)add(OP_DRAW_OWN, sizeof(OwnDraw)) = (OwnDraw){ first, second, indices, offset, wide != 0, first_index, index_count, times };
    passes[open].draws = 1;
}

/* ---- joining ---- */

static int writes(const Pass *pass, const SDL_GPUTexture *texture)
{
    return texture && ((!pass->only_resolves && (pass->targets.color == texture || pass->targets.depth == texture))
                       || pass->resolved == texture);
}

static int needs(const Pass *pass, const SDL_GPUTexture *texture)
{
    for (uint32_t i = 0; i < pass->read_count; i++)
        if (pass->reads[i] == texture)
            return 1;
    return pass->only_resolves && pass->targets.color == texture;
}

/* Whether one of them changes something the other one shows or changes too. */
static int belong_together(const Pass *a, const Pass *b)
{
    const Pass *both[2] = { a, b };

    for (int i = 0; i < 2; i++) {
        const Pass *one = both[i], *other = both[1 - i];
        SDL_GPUTexture *const written[3] = { one->only_resolves ? NULL : one->targets.color, one->targets.depth, one->resolved };

        for (int k = 0; k < 3; k++)
            if (written[k] && (writes(other, written[k]) || needs(other, written[k])))
                return 1;
    }
    return 0;
}

/* A clear at the beginning of `after` can move to that of `before` when nothing there looked at what it clears. */
static int clears_fit(const Pass *before, const Pass *after)
{
    return (!after->targets.clear_color || !before->draws)
           && ((!after->targets.clear_depth && !after->targets.clear_stencil) || !before->tests);
}

static int reads_fit(const Pass *before, const Pass *after)
{
    uint32_t more = 0;

    for (uint32_t i = 0; i < after->read_count; i++)
        more += !needs(before, after->reads[i]);
    return before->read_count + more <= READS;
}

static void join(Pass *before, const Pass *after)
{
    if (after->targets.clear_color) {
        before->targets.clear_color = 1;
        memcpy(before->targets.color_value, after->targets.color_value, sizeof before->targets.color_value);
    }
    if (after->targets.clear_depth) {
        before->targets.clear_depth = 1;
        before->targets.depth_value = after->targets.depth_value;
    }
    if (after->targets.clear_stencil) {
        before->targets.clear_stencil = 1;
        before->targets.stencil_value = after->targets.stencil_value;
    }
    before->draws |= after->draws;
    before->tests |= after->tests;
    before->mirrors |= after->mirrors;
    for (uint32_t i = 0; i < after->read_count; i++)
        if (!needs(before, after->reads[i]))
            before->reads[before->read_count++] = after->reads[i];
    passes[before->last].next = (int)(after - passes);
    before->last = after->last;
}

/* The passes in the order they are sent, as numbers. */
static int order[PASSES];
static int sent;

/* Puts a pass behind the last one with its targets, and everything in between that has to do with neither before that. */
static int join_earlier(int at)
{
    const Pass *after = &passes[order[at]];
    int before = at - 1, moved;
    while (before >= 0 && (passes[order[before]].only_resolves || passes[order[before]].targets.color != after->targets.color
                           || passes[order[before]].targets.depth != after->targets.depth)) {
        if (belong_together(&passes[order[before]], after) && writes(&passes[order[before]], after->targets.color))
            return 0;
        before--;
    }
    if (before < 0 || !clears_fit(&passes[order[before]], after) || !reads_fit(&passes[order[before]], after))
        return 0;
    for (int i = before + 1; i < at; i++)
        if (belong_together(&passes[order[before]], &passes[order[i]]))
            return 0;
    join(&passes[order[before]], after);
    moved = order[before];
    memmove(order + before, order + before + 1, (size_t)(at - before - 1) * sizeof *order);
    order[at - 1] = moved;
    memmove(order + at, order + at + 1, (size_t)(sent - at - 1) * sizeof *order);
    sent--;
    return 1;
}

/* The pass that drew the samples last makes their picture as well. */
static int join_resolve(int at)
{
    const Pass *resolve = &passes[order[at]];

    for (int i = at - 1; i >= 0; i--) {
        Pass *before = &passes[order[i]];

        if (!before->only_resolves && before->targets.color == resolve->targets.color && !before->resolved) {
            before->resolved = resolve->resolved;
            memmove(order + at, order + at + 1, (size_t)(sent - at - 1) * sizeof *order);
            sent--;
            return 1;
        }
        if (belong_together(before, resolve))
            return 0;
    }
    return 0;
}

/* HT_GPU_PASSES=plain sends everything as it came and keeps all of it, to compare pictures; list writes the passes of every
 * 60th frame down. */
static int asked(const char *what)
{
    const char *wanted = getenv("HT_GPU_PASSES");

    return wanted && !strcmp(wanted, what);
}

static int plain(void)
{
    static int is = -1;

    if (is < 0)
        is = asked("plain");
    return is;
}

static void arrange(void)
{
    sent = (int)count;
    for (int i = 0; i < sent; i++)
        order[i] = i;
    if (plain())
        return;
    for (int i = 1; i < sent; i++)
        if (!passes[order[i]].only_resolves && join_earlier(i))
            i--;
    for (int i = 1; i < sent; i++)
        if (passes[order[i]].only_resolves && join_resolve(i))
            i--;
}

/* ---- what is kept ---- */

static int place_of(const SDL_GPUTexture *texture, int make)
{
    int empty = -1;

    for (int i = 0; i < TEXTURES; i++) {
        if (known[i].texture == texture)
            return i;
        if (!known[i].texture && empty < 0)
            empty = i;
    }
    if (make && empty >= 0) {
        memset(&known[empty], 0, sizeof known[empty]);
        known[empty].texture = texture;
    }
    return make ? empty : -1;
}

int passes_dropped(const SDL_GPUTexture *samples)
{
    const int at = place_of(samples, 0);

    return at >= 0 && known[at].dropped;
}

void passes_keep(const SDL_GPUTexture *samples)
{
    const int at = place_of(samples, 1);

    if (at >= 0)
        known[at].needed = 1;
}

void passes_forget(const SDL_GPUTexture *texture)
{
    const int at = place_of(texture, 0);

    if (at >= 0)
        known[at].texture = NULL;
}

/* 1 when a later pass goes on with it, 0 when one clears it first, -1 when none has it. */
static int color_later(int at, const SDL_GPUTexture *texture)
{
    for (int i = at + 1; i < sent; i++)
        if (passes[order[i]].targets.color == texture)
            return !passes[order[i]].targets.clear_color;
    return -1;
}

static int depth_later(int at, const SDL_GPUTexture *texture)
{
    for (int i = at + 1; i < sent; i++)
        if (passes[order[i]].targets.depth == texture) {
            if (passes[order[i]].targets.clear_depth && passes[order[i]].targets.clear_stencil)
                return 0;
            if (passes[order[i]].tests || passes[order[i]].targets.clear_depth || passes[order[i]].targets.clear_stencil)
                return 1;
        }
    return -1;
}

static void set_color(const Pass *pass, int at, int frame_ends, SDL_GPUColorTargetInfo *color)
{
    const int later = color_later(at, pass->targets.color), place = place_of(pass->targets.color, pass->resolved && frame_ends);
    const int drops = pass->resolved && (!later || (later < 0 && frame_ends && place >= 0 && !known[place].needed));

    color->texture = pass->targets.color;
    color->resolve_texture = pass->resolved;
    color->load_op = pass->targets.clear_color ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    color->store_op = !pass->resolved ? SDL_GPU_STOREOP_STORE : drops ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_RESOLVE_AND_STORE;
    memcpy(&color->clear_color, pass->targets.color_value, sizeof color->clear_color);
    if (place >= 0)
        known[place].dropped = drops;
}

/* A depth buffer that a frame begins by clearing is dropped at the end of the next one. Should that one go on with it all
 * the same, it is as good as empty, once. */
static void set_depth(const Pass *pass, int at, int frame_ends, SDL_GPUDepthStencilTargetInfo *depth)
{
    const int later = depth_later(at, pass->targets.depth), place = place_of(pass->targets.depth, 1);
    int clears_depth = pass->targets.clear_depth, clears_stencil = pass->targets.clear_stencil, drops;
    int empty = place >= 0 && known[place].dropped && !(clears_depth && clears_stencil);

    if (empty && pass->tests) {
        clears_depth = clears_stencil = known[place].needed = 1;
        empty = 0;
    }
    drops = !later || (later < 0 && frame_ends && place >= 0 && !known[place].needed);
    depth->texture = pass->targets.depth;
    depth->load_op = clears_depth ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    depth->stencil_load_op = clears_stencil ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    depth->store_op = depth->stencil_store_op = drops ? SDL_GPU_STOREOP_DONT_CARE : SDL_GPU_STOREOP_STORE;
    depth->clear_depth = pass->targets.depth_value;
    depth->clear_stencil = pass->targets.stencil_value;
    if (place >= 0)
        known[place].dropped = drops || empty;
}

/* ---- sending ---- */

static void send_op(SDL_GPUCommandBuffer *buffer, SDL_GPURenderPass *pass, const Op *op, SDL_GPUBuffer *vertices, SDL_GPUBuffer *indices)
{
    const void *data = op + 1;
    const uint32_t *words = data;

    switch ((OpKind)op->kind) {
    case OP_VIEWPORT:
        SDL_SetGPUViewport(pass, data);
        break;
    case OP_SCISSOR:
        SDL_SetGPUScissor(pass, data);
        break;
    case OP_BLEND_COLOR:
        SDL_SetGPUBlendConstants(pass, *(const SDL_FColor *)data);
        break;
    case OP_STENCIL:
        SDL_SetGPUStencilReference(pass, *(const uint8_t *)data);
        break;
    case OP_PIPELINE:
        SDL_BindGPUGraphicsPipeline(pass, ((const PipelineOp *)data)->pipeline);
        break;
    case OP_VERTEX_DATA:
        SDL_PushGPUVertexUniformData(buffer, words[0], words + 2, words[1]);
        break;
    case OP_PIXEL_DATA:
        SDL_PushGPUFragmentUniformData(buffer, words[0], words + 2, words[1]);
        break;
    case OP_TEXTURES:
        SDL_BindGPUFragmentSamplers(pass, 0, data, (op->size - (uint32_t)sizeof *op) / (uint32_t)sizeof(SDL_GPUTextureSamplerBinding));
        break;
    case OP_DRAW:
        SDL_DrawGPUPrimitives(pass, words[0], 1, 0, 0);
        break;
    case OP_DRAW_INDEXED: {
        const IndexedDraw *draw = data;

        SDL_BindGPUVertexBuffers(pass, 0, &(SDL_GPUBufferBinding){ vertices, draw->vertex_offset }, 1);
        SDL_BindGPUIndexBuffer(pass, &(SDL_GPUBufferBinding){ indices, draw->index_offset },
                               draw->wide ? SDL_GPU_INDEXELEMENTSIZE_32BIT : SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_DrawGPUIndexedPrimitives(pass, draw->count, 1, 0, 0, 0);
        break;
    }
    case OP_DRAW_OWN: {
        const OwnDraw *draw = data;

        SDL_BindGPUVertexBuffers(pass, 0, (const SDL_GPUBufferBinding[]){ { draw->first, draw->offset }, { draw->second, 0 } }, draw->second ? 2 : 1);
        SDL_BindGPUIndexBuffer(pass, &(SDL_GPUBufferBinding){ draw->indices, 0 }, draw->wide ? SDL_GPU_INDEXELEMENTSIZE_32BIT : SDL_GPU_INDEXELEMENTSIZE_16BIT);
        SDL_DrawGPUIndexedPrimitives(pass, draw->count, draw->times, draw->first_index, 0, 0);
        break;
    }
    }
}

static void list(int at, const SDL_GPUColorTargetInfo *color, const SDL_GPUDepthStencilTargetInfo *depth, int frame_ends)
{
    static int wanted = -1;
    static uint32_t frame;
    static const char *const loads[] = { "loaded", "cleared", "any" }, *const stores[] = { "stored", "dropped", "resolved", "resolved, stored" };

    if (wanted < 0)
        wanted = asked("list");
    frame += wanted && at == 0 && frame_ends;
    if (!wanted || frame % 60 || !frame_ends)
        return;
    fprintf(stderr, "[PASS] %d of %d into %p: %s, %s", at + 1, sent, (void *)color->texture, loads[color->load_op], stores[color->store_op]);
    if (depth->texture)
        fprintf(stderr, "; depth %s, %s", loads[depth->load_op], stores[depth->store_op]);
    fprintf(stderr, "\n");
}

void passes_mirror(const Mirror *wanted)
{
    mirror = *wanted;
}

void passes_show_mirror(void)
{
    passes[open].mirrors = 1;
}

/* What a draw needs is only sent with it, as most of what is written down belongs to others. */
static void draw_mirror(SDL_GPUCommandBuffer *buffer, int first, SDL_GPUBuffer *vertices, SDL_GPUBuffer *indices)
{
    enum { SLOTS = 4, OWN = 3 };
    const bool resolves = mirror.color != mirror.picture;
    const SDL_GPUColorTargetInfo color = {
        .texture = mirror.color, .resolve_texture = resolves ? mirror.picture : NULL, .load_op = SDL_GPU_LOADOP_CLEAR,
        .store_op = resolves ? SDL_GPU_STOREOP_RESOLVE : SDL_GPU_STOREOP_STORE, .clear_color = { mirror.empty[0], mirror.empty[1], mirror.empty[2], 0 }
    };
    const SDL_GPUDepthStencilTargetInfo depth = {
        .texture = mirror.depth, .clear_depth = 1, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_DONT_CARE,
        .stencil_load_op = SDL_GPU_LOADOP_CLEAR, .stencil_store_op = SDL_GPU_STOREOP_DONT_CARE
    };
    const Op *data[2][SLOTS] = { { NULL } }, *textures = NULL, *blend = NULL;
    const PipelineOp *pipeline = NULL;
    const SDL_GPUGraphicsPipeline *bound = NULL;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(buffer, &color, 1, &depth);

    if (!pass)
        return;
    SDL_SetGPUViewport(pass, &(SDL_GPUViewport){ 0, 0, (float)mirror.width, (float)mirror.height, 0, 1 });
    SDL_SetGPUScissor(pass, &(SDL_Rect){ 0, 0, (int)mirror.width, (int)mirror.height });
    SDL_PushGPUVertexUniformData(buffer, OWN, mirror.matrix, sizeof mirror.matrix);
    for (int part = first; part >= 0; part = passes[part].next)
        for (uint32_t at = passes[part].start; at < passes[part].end; at += ((const Op *)(ops + at))->size) {
            const Op *op = (const Op *)(ops + at);

            switch ((OpKind)op->kind) {
            case OP_PIPELINE:
                pipeline = (const PipelineOp *)(op + 1);
                break;
            case OP_VERTEX_DATA:
                data[0][*(const uint32_t *)(op + 1)] = op;
                break;
            case OP_PIXEL_DATA:
                data[1][*(const uint32_t *)(op + 1)] = op;
                break;
            case OP_TEXTURES:
                textures = op;
                break;
            case OP_BLEND_COLOR:
                blend = op;
                break;
            case OP_DRAW_INDEXED:
                if (!pipeline || !pipeline->mirrored || (mirror.sky && !pipeline->sky))
                    break;
                if (bound != pipeline->mirrored)
                    SDL_BindGPUGraphicsPipeline(pass, pipeline->mirrored);
                bound = pipeline->mirrored;
                for (int i = 0; i < 2 * SLOTS; i++) {
                    if (data[i / SLOTS][i % SLOTS])
                        send_op(buffer, pass, data[i / SLOTS][i % SLOTS], vertices, indices);
                    data[i / SLOTS][i % SLOTS] = NULL;
                }
                if (textures)
                    send_op(buffer, pass, textures, vertices, indices);
                if (blend)
                    send_op(buffer, pass, blend, vertices, indices);
                textures = blend = NULL;
                send_op(buffer, pass, op, vertices, indices);
                break;
            default:
                break;
            }
        }
    SDL_EndGPURenderPass(pass);
}

void passes_send(SDL_GPUCommandBuffer *buffer, SDL_GPUBuffer *vertices, SDL_GPUBuffer *indices, int frame_ends)
{
    arrange();
    frame_ends &= !plain();
    for (int i = 0; i < sent; i++) {
        const Pass *pass = &passes[order[i]];
        SDL_GPUColorTargetInfo color = { 0 };
        SDL_GPUDepthStencilTargetInfo depth = { 0 };
        SDL_GPURenderPass *drawing;

        if (mirror.color && pass->mirrors) {
            draw_mirror(buffer, order[i], vertices, indices);
            mirror.color = NULL;
        }
        if (pass->targets.color)
            set_color(pass, i, frame_ends, &color);
        if (pass->targets.depth)
            set_depth(pass, i, frame_ends, &depth);
        list(i, &color, &depth, frame_ends);
        drawing = SDL_BeginGPURenderPass(buffer, &color, pass->targets.color ? 1 : 0, pass->targets.depth ? &depth : NULL);
        if (!drawing) {
            fprintf(stderr, "[GPU] cannot begin drawing: %s\n", SDL_GetError());
            abort();
        }
        for (int part = order[i]; part >= 0; part = passes[part].next)
            for (uint32_t at = passes[part].start; at < passes[part].end; at += ((const Op *)(ops + at))->size)
                send_op(buffer, drawing, (const Op *)(ops + at), vertices, indices);
        SDL_EndGPURenderPass(drawing);
    }
    count = used = 0;
    open = -1;
}
