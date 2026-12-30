#include "commands.h"
#include "passes.h"
#include "timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_timer.h>

enum {
    VERTEX_BYTES = 16 << 20,
    INDEX_BYTES = 4 << 20,
    PICTURE_BYTES = 16 << 20,
    UPLOADS = 1024,
    MIPMAPS = 256,
    SETS = 6
};

typedef struct {
    SDL_GPUTextureTransferInfo source;
    SDL_GPUTextureRegion target;
} Upload;

/* The memory of one batch of commands, reused when the card is done with it. */
typedef struct {
    SDL_GPUTransferBuffer *transfer;    /* vertices, then indices, then pictures */
    SDL_GPUBuffer *vertices, *indices;
    SDL_GPUFence *fence;
    uint32_t number;                    /* of the batch */
} Set;

static SDL_GPUDevice *device;
static Set sets[SETS];
static Set *set;
static uint8_t *memory;
static uint32_t vertices_used, indices_used, pictures_used;
static Upload uploads[UPLOADS];
static uint32_t upload_count;
static SDL_GPUTexture *mipmaps[MIPMAPS];
static uint32_t mipmap_count;
static SDL_GPUCommandBuffer *buffer;
static SDL_GPUTexture **gone;
static uint32_t gone_count, gone_room;
static uint32_t number;
static SDL_AtomicInt waited;       /* microseconds */

static void fail(const char *what)
{
    fprintf(stderr, "[GPU] %s: %s\n", what, SDL_GetError());
    abort();
}

void commands_start(SDL_GPUDevice *gpu)
{
    device = gpu;
}

static void create_set(Set *new_set)
{
    const SDL_GPUTransferBufferCreateInfo transfer = {
        .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
        .size = VERTEX_BYTES + INDEX_BYTES + PICTURE_BYTES
    };
    const SDL_GPUBufferCreateInfo vertices = { SDL_GPU_BUFFERUSAGE_VERTEX, VERTEX_BYTES, 0 };
    const SDL_GPUBufferCreateInfo indices = { SDL_GPU_BUFFERUSAGE_INDEX, INDEX_BYTES, 0 };

    new_set->transfer = SDL_CreateGPUTransferBuffer(device, &transfer);
    new_set->vertices = SDL_CreateGPUBuffer(device, &vertices);
    new_set->indices = SDL_CreateGPUBuffer(device, &indices);
    if (!new_set->transfer || !new_set->vertices || !new_set->indices)
        fail("no memory for drawing");
}

static void wait_for(Set *old)
{
    const uint64_t start = timing_start();

    if (!old->fence)
        return;
    SDL_WaitForGPUFences(device, true, &old->fence, 1);
    SDL_AddAtomicInt(&waited, (int)((SDL_GetTicksNS() - start) / 1000));
    timing_end(TIME_WAITING, start);
    SDL_ReleaseGPUFence(device, old->fence);
    old->fence = NULL;
}

static void begin(void)
{
    static int next;

    set = &sets[next];
    next = (next + 1) % SETS;
    if (!set->transfer)
        create_set(set);
    wait_for(set);
    memory = SDL_MapGPUTransferBuffer(device, set->transfer, false);
    buffer = SDL_AcquireGPUCommandBuffer(device);
    if (!memory || !buffer)
        fail("cannot record commands");
    vertices_used = indices_used = pictures_used = upload_count = mipmap_count = 0;
    set->number = ++number;
}

static void go_on(void)
{
    if (!buffer)
        begin();
}

static void send_passes(int frame_ends)
{
    go_on();
    if (passes_waiting())
        passes_send(buffer, set->vertices, set->indices, frame_ends);
}

SDL_GPUCommandBuffer *commands_buffer(void)
{
    send_passes(0);
    return buffer;
}

void commands_frame_ends(void)
{
    send_passes(1);
}

void commands_release(SDL_GPUTexture *texture)
{
    if (!texture)
        return;
    if (gone_count == gone_room) {
        gone_room = gone_room ? 2 * gone_room : 64;
        gone = SDL_realloc(gone, gone_room * sizeof *gone);
        if (!gone)
            fail("no memory for drawing");
    }
    gone[gone_count++] = texture;
    passes_forget(texture);
}

uint32_t commands_number(void)
{
    go_on();
    return number;
}

static void copy_buffer(SDL_GPUCopyPass *copies, uint32_t from, SDL_GPUBuffer *to, uint32_t size)
{
    const SDL_GPUTransferBufferLocation source = { set->transfer, from };
    const SDL_GPUBufferRegion target = { to, 0, size };

    if (size)
        SDL_UploadToGPUBuffer(copies, &source, &target, false);
}

void commands_flush(void)
{
    if (!buffer)
        return;
    send_passes(0);
    SDL_UnmapGPUTransferBuffer(device, set->transfer);
    if (vertices_used || indices_used || upload_count || mipmap_count) {
        SDL_GPUCommandBuffer *before = SDL_AcquireGPUCommandBuffer(device);
        SDL_GPUCopyPass *copies;

        if (!before)
            fail("cannot record uploads");
        copies = SDL_BeginGPUCopyPass(before);
        copy_buffer(copies, 0, set->vertices, vertices_used);
        copy_buffer(copies, VERTEX_BYTES, set->indices, indices_used);
        for (uint32_t i = 0; i < upload_count; i++)
            SDL_UploadToGPUTexture(copies, &uploads[i].source, &uploads[i].target, false);
        SDL_EndGPUCopyPass(copies);
        for (uint32_t i = 0; i < mipmap_count; i++)
            SDL_GenerateMipmapsForGPUTexture(before, mipmaps[i]);
        SDL_SubmitGPUCommandBuffer(before);
    }
    set->fence = SDL_SubmitGPUCommandBufferAndAcquireFence(buffer);
    if (!set->fence)
        fail("the graphics card rejected the commands");
    buffer = NULL;
    while (gone_count)
        SDL_ReleaseGPUTexture(device, gone[--gone_count]);
}

void commands_keep_up(void)
{
    /* Long enough for a fast card never to run dry, and shorter than a frame at 120. */
    enum { BEHIND = 6 /* ms */ };
    static struct { Set *set; uint32_t number; uint64_t sent; } ends[SETS];
    static uint32_t frame;
    const uint64_t now = SDL_GetTicksNS();

    for (uint32_t back = 1; back <= SETS; back++) {
        const uint32_t at = (frame + SETS - back) % SETS;

        if (!ends[at].set || now - ends[at].sent < SDL_MS_TO_NS(BEHIND))
            continue;
        /* Its memory may be in use for a later batch already. */
        if (ends[at].set->number == ends[at].number)
            wait_for(ends[at].set);
        break;
    }
    ends[frame % SETS].set = set;
    ends[frame % SETS].number = number;
    ends[frame++ % SETS].sent = now;
}

uint32_t commands_waited(void)
{
    return (uint32_t)SDL_GetAtomicInt(&waited) / 1000;
}

void commands_finish(void)
{
    commands_flush();
    if (set && set->fence)
        SDL_WaitForGPUFences(device, true, &set->fence, 1);
}

int commands_reserve(uint32_t vertex_bytes, uint32_t index_bytes)
{
    if (vertex_bytes > VERTEX_BYTES - 16 || index_bytes > INDEX_BYTES - 16) {
        fprintf(stderr, "[GPU] a draw with %u bytes of vertices and %u of indices is too large\n",
                vertex_bytes, index_bytes);
        return 0;
    }
    go_on();
    if (vertices_used + vertex_bytes + 16 > VERTEX_BYTES
        || indices_used + index_bytes + 16 > INDEX_BYTES) {
        commands_flush();
        go_on();
    }
    return 1;
}

static void *take(uint32_t start, uint32_t *used, uint32_t size, uint32_t *offset)
{
    *offset = *used;
    *used += (size + 15) & ~15u;
    return memory + start + *offset;
}

void *commands_vertex_room(uint32_t size, uint32_t *offset)
{
    return take(0, &vertices_used, size, offset);
}

void *commands_index_room(uint32_t size, uint32_t *offset)
{
    return take(VERTEX_BYTES, &indices_used, size, offset);
}

SDL_GPUBuffer *commands_vertices(void)
{
    return set->vertices;
}

SDL_GPUBuffer *commands_indices(void)
{
    return set->indices;
}

void *commands_upload(const SDL_GPUTextureRegion *region, uint32_t size, uint32_t row_pixels)
{
    const uint32_t start = VERTEX_BYTES + INDEX_BYTES;
    uint32_t offset;
    void *at;

    if (size > PICTURE_BYTES - 16)
        return NULL;
    go_on();
    if (upload_count == UPLOADS || pictures_used + size + 16 > PICTURE_BYTES) {
        commands_flush();
        go_on();
    }
    at = take(start, &pictures_used, size, &offset);
    uploads[upload_count++] = (Upload){
        .source = { set->transfer, start + offset, row_pixels, 0 },
        .target = *region
    };
    return at;
}

void commands_mipmaps(SDL_GPUTexture *texture)
{
    go_on();
    if (mipmap_count == MIPMAPS) {
        commands_flush();
        go_on();
    }
    mipmaps[mipmap_count++] = texture;
}
