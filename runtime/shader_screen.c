#include "shader_screen.h"

#include <math.h>
#include <stdio.h>

#include <SDL3/SDL.h>

#include "gpu/gpu.h"
#include "letters.h"
#include "menu_texts.h"
#include "settings.h"

/* Milliseconds. Before AFTER there is nothing to see, or it would only flash, and a key that is down then still belongs to the launcher
 * until READ. */
enum { AFTER = 500, READ = 1200, PAUSE = 50 };

static bool skipped;
static Uint64 began;

void shader_screen_skip(void)
{
    skipped |= began && SDL_GetTicks() - began > READ;
}

/* White on what is there, `size` pixels high. */
static void write(SDL_Surface *on, const char *text, float middle, float size, float strength)
{
    const stbtt_fontinfo *font = letters_font();
    const float scale = font ? stbtt_ScaleForPixelHeight(font, size) : 0;
    float x = 0, width = 0;

    if (!font)
        return;
    for (int pass = 0; pass < 2; pass++) {
        const char *at = text;

        x = ((float)on->w - width) / 2;
        for (Uint32 letter; (letter = SDL_StepUTF8(&at, NULL)) != 0;) {
            int wide, unused, w, h, left, top;
            unsigned char *dots = pass ? stbtt_GetCodepointBitmap(font, scale, scale, (int)letter, &w, &h, &left, &top) : NULL;

            stbtt_GetCodepointHMetrics(font, (int)letter, &wide, &unused);
            for (int i = 0; dots && i < w * h; i++) {
                const int column = (int)x + left + i % w, row = (int)(middle + size * 0.32f) + top + i / w;
                Uint8 *pixel = (Uint8 *)on->pixels + row * on->pitch + 4 * column;

                for (int k = 0; k < 3 && row >= 0 && row < on->h && column >= 0 && column < on->w; k++)
                    pixel[k] = (Uint8)((float)pixel[k] + (float)(255 - pixel[k]) * strength * (float)dots[i] / 255);
            }
            stbtt_FreeBitmap(dots, NULL);
            x += scale * (float)wide;
        }
        width = x - ((float)on->w - width) / 2;
    }
}

static void fill(SDL_Surface *on, float x, float y, float w, float h, Uint8 r, Uint8 g, Uint8 b)
{
    SDL_FillSurfaceRect(on, &(SDL_Rect){ (int)x, (int)y, (int)w, (int)h }, SDL_MapSurfaceRGBA(on, r, g, b, 255));
}

/* A texture for the card, NULL when there is no room. */
static SDL_GPUTexture *upload(SDL_GPUCommandBuffer *commands, const SDL_Surface *from)
{
    const Uint32 size = (Uint32)(from->pitch * from->h);
    SDL_GPUTexture *texture = SDL_CreateGPUTexture(gpu_device(), &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = (Uint32)from->w, .height = (Uint32)from->h, .layer_count_or_depth = 1, .num_levels = 1 });
    SDL_GPUTransferBuffer *room = SDL_CreateGPUTransferBuffer(gpu_device(), &(SDL_GPUTransferBufferCreateInfo){ SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size, 0 });
    void *memory = room ? SDL_MapGPUTransferBuffer(gpu_device(), room, false) : NULL;

    if (texture && memory) {
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);

        memcpy(memory, from->pixels, size);
        SDL_UnmapGPUTransferBuffer(gpu_device(), room);
        SDL_UploadToGPUTexture(copy, &(SDL_GPUTextureTransferInfo){ .transfer_buffer = room, .pixels_per_row = (Uint32)from->pitch / 4, .rows_per_layer = (Uint32)from->h },
                               &(SDL_GPUTextureRegion){ .texture = texture, .w = (Uint32)from->w, .h = (Uint32)from->h, .d = 1 }, false);
        SDL_EndGPUCopyPass(copy);
    }
    SDL_ReleaseGPUTransferBuffer(gpu_device(), room);
    return texture;
}

static void draw(SDL_Window *window, float done)
{
    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(gpu_device());
    SDL_GPUTexture *screen = NULL, *picture;
    SDL_Surface *page;
    Uint32 width, height;
    char text[80];
    float unit;

    if (!commands || !SDL_WaitAndAcquireGPUSwapchainTexture(commands, window, &screen, &width, &height) || !screen) {
        if (commands)
            SDL_SubmitGPUCommandBuffer(commands);
        return;
    }
    unit = (float)SDL_min(height, width * 9 / 16) / 1080;
    page = SDL_CreateSurface((int)(1100 * unit), (int)(300 * unit), SDL_PIXELFORMAT_RGBA32);
    if (page) {
        const float w = 800 * unit, x = ((float)page->w - w) / 2, y = 150 * unit, h = 18 * unit;

        fill(page, 0, 0, (float)page->w, (float)page->h, 12, 6, 24);
        SDL_snprintf(text, sizeof text, "%s  %d%%", menu_text(T_COMPILING, setting_language()), (int)(100 * done));
        write(page, text, 90 * unit, 46 * unit, 1);
        fill(page, x - 3 * unit, y - 3 * unit, w + 6 * unit, h + 6 * unit, 214, 168, 72);
        fill(page, x, y, w, h, 40, 22, 66);
        fill(page, x, y, w * done, h, 126, 214, 60);
        write(page, menu_text(T_ANY_KEY, setting_language()), 226 * unit, 32 * unit, 0.6f);
        picture = upload(commands, page);
        if (picture)
            SDL_BlitGPUTexture(commands, &(SDL_GPUBlitInfo){
                .source = { .texture = picture, .w = (Uint32)page->w, .h = (Uint32)page->h },
                .destination = { .texture = screen, .x = (width - (Uint32)page->w) / 2, .y = (height - (Uint32)page->h) / 2, .w = (Uint32)page->w, .h = (Uint32)page->h },
                .load_op = SDL_GPU_LOADOP_CLEAR, .clear_color = { 12 / 255.0f, 6 / 255.0f, 24 / 255.0f, 1 }, .filter = SDL_GPU_FILTER_LINEAR });
        SDL_ReleaseGPUTexture(gpu_device(), picture);
        SDL_DestroySurface(page);
    }
    SDL_SubmitGPUCommandBuffer(commands);
}

bool shader_screen_step(SDL_Window *window)
{
    static Uint64 drawn;
    const Uint64 now = SDL_GetTicks();
    uint32_t all;
    const uint32_t left = gpu_shaders_left(&all);

    if (!began) {
        began = now;
        gpu_hurry_shaders();
    }
    if (!left || skipped) {
        if (now - began > AFTER)
            fprintf(stderr, "[GPU] the game waited %.1f s for its shaders\n", (double)(now - began) / 1000);
        return false;
    }
    if (window && now - began > AFTER && now - drawn > PAUSE) {
        drawn = now;
        draw(window, SDL_clamp((float)(all - SDL_min(left, all)) / (float)all, 0.0f, 1.0f));
    }
    return true;
}
