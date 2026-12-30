#ifndef HT_GPU_H
#define HT_GPU_H

/* The renderer: takes what the game sends to the NV2A and draws it with SDL's
 * GPU interface (Direct3D 12, Vulkan or Metal). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct SDL_GPUDevice SDL_GPUDevice;
typedef struct SDL_GPUTexture SDL_GPUTexture;

/* On the main thread, after SDL_Init and before the game starts. `driver` is "vulkan",
 * "direct3d12", "metal" or NULL. 0 when there is no usable graphics card. */
int gpu_start(const char *driver);
SDL_GPUDevice *gpu_device(void);
/* Starts making the shaders the game needs, and what draws texture packs. The vertex programs come from `xbe`, the disc's
 * default.xbe. Without it only what earlier starts needed is made. */
void gpu_prepare(const char *game_folder, const char *user_folder, const void *xbe, size_t xbe_size);

/* Before the game runs, while nothing else needs the processor. */
void gpu_hurry_shaders(void);
/* In place of a game: makes them all for these samples a pixel, so that the driver has them the next time, and writes how far it is. */
void gpu_make_shaders(const char *user_folder, const void *xbe, size_t xbe_size, const int *samples, int count);

/* How pictures are drawn. The first time before the game starts, then whenever
 * it should change, which the next frame does. */
typedef struct {
    int scale;                  /* this many times larger than on the Xbox */
    int samples;                /* per pixel, for smooth edges: 1, 2, 4 or 8 */
    int anisotropy;             /* 1 to 16, for sharp textures at an angle */
    int texture_packs;          /* whose pictures are drawn, as in texture_packs_set() */
    int write_textures;
    float squeeze;              /* the width of 4:3 over the picture's, 1 when it has that shape */
    int smooth_menus;           /* small pictures and letters that lie flat get smooth edges when they are drawn larger */
    int sun;                    /* light and shadows of the sun: 0 off, 1 little, 2 much */
    int light;                  /* fire and magic light up what is around them: 0 off, 1 little, 2 much */
    int grass;                  /* on the meadows: 0 off, 1 little, 2 much */
    int repair_textures;        /* the pictures that the game draws scrambled or too pale are put right */
} GpuPicture;

void gpu_set_picture(const GpuPicture *picture);
/* From the next frame on nothing is drawn: all is black, or the last picture stays. Any thread. */
typedef enum { GPU_DRAWS, GPU_DARK, GPU_STANDS } GpuCurtain;
void gpu_set_curtain(GpuCurtain curtain);
/* The scale that was asked for last. On any thread. */
int gpu_picture_scale(void);

/* How many frames were drawn since the start, whether they are drawn like this by now, and for how many ms the game was waited
 * for by nobody but the card. Any thread. */
uint32_t gpu_frames(void);
int gpu_draws_as(int scale, int samples);
uint32_t gpu_waited(void);

/* How many pipelines of so many are still to be made. Any thread. */
uint32_t gpu_shaders_left(uint32_t *all);

/* Writes the next finished frame to a BMP file. */
void gpu_screenshot(const char *path);
/* The same so many times larger than the game's, and whether one of them is still to be written. Any thread. */
void gpu_screenshot_larger(const char *path, int times);
/* Writes every second frame into a file from now on, one after the other in the game's size, a byte each for red, green and blue. The other ends it
 * and returns how many there are. Any thread. */
enum { GPU_FILM_W = 640, GPU_FILM_H = 480 };
void gpu_film(const char *path);
int gpu_film_ends(void);
bool gpu_screenshot_waits(void);

typedef struct {
    SDL_GPUTexture *texture;
    uint32_t width, height;
    uint32_t levels;            /* each half as large as the one before */
} GpuFrame;

/* The newest finished frame for the window's thread, which may read it until
 * the next call. 0 when nothing new came since. */
int gpu_take_frame(GpuFrame *frame);
/* Called on the renderer's thread when there is a new one. */
void gpu_on_frame(void (*function)(void));

#endif
