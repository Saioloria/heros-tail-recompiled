#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include <SDL3/SDL.h>
#include <xbox/xboxrecomp.h>

#include "crash.h"
#include "disc.h"
#include "discord.h"
#include "game_options.h"
#include "gpu/gpu.h"
#include "gpu/texture_packs.h"
#include "launcher/launcher.h"
#include "library_host.h"
#include "ohci.h"
#include "measure.h"
#include "profiles.h"
#include "options.h"
#include "saves.h"
#include "screenshots.h"
#include "settings.h"
#include "sound_mix.h"
#include "sun.h"
#include "switch2.h"
#include "threads.h"
#include "version.h"
#include "window.h"
#include "xbe_form.h"

extern ptrdiff_t g_xbox_mem_offset;

typedef struct MCPXAPUState MCPXAPUState;
extern MCPXAPUState *mcpx_apu_init_standalone(uint8_t *ram);
extern MCPXAPUState *g_apu_state;
extern void mcpx_apu_set_mixdown(void (*mixdown)(const float [32][32], int, int16_t [32][2]));

static Options options;
/* default.xbe of the disc that is played. */
static void *xbe;
static size_t xbe_size;

static void *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    void *data = NULL;
    long length;

    if (!f)
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (length = ftell(f)) > 0 && !fseek(f, 0, SEEK_SET)) {
        data = malloc((size_t)length);
        if (data && fread(data, 1, (size_t)length, f) != (size_t)length) {
            free(data);
            data = NULL;
        }
        *size = (size_t)length;
    }
    fclose(f);
    return data;
}

/* Reads the disc in `folder` and finds out which one it is. */
static int open_disc(const char *folder)
{
    char path[1100], digest[65];

    snprintf(path, sizeof path, "%s/default.xbe", folder);
    xbe = read_file(path, &xbe_size);
    if (!xbe) {
        fprintf(stderr, "Cannot read %s.\n", path);
        return 0;
    }
    xbe_known_hash(xbe, xbe_size, digest);
    disc = disc_by_sha256(digest);
    if (!disc)
        fprintf(stderr, "%s is of no disc this program knows (sha256 %s).\n", path, digest);
    return disc != NULL;
}

/* Everything the game expects on the console's hard disk. */
static const char *console_folder(void)
{
    static char folder[1100];

    snprintf(folder, sizeof folder, "%s/Console", options.user_dir);
    if (!SDL_CreateDirectory(folder))
        fprintf(stderr, "Cannot make %s: %s\n", folder, SDL_GetError());
    return folder;
}

static int boot(void)
{
    char build[160];

    if (!xbox_MemoryLayoutInit(xbe, xbe_size)) {
        fprintf(stderr, "Cannot map the Xbox address space.\n");
        free(xbe);
        return 1;
    }
    g_xbox_mem_offset = xbox_GetMemoryOffset();
    if (!library_start())
        return EXIT_LIBRARY;

    mcpx_apu_set_mixdown(sound_mix_frame);
    g_apu_state = mcpx_apu_init_standalone((uint8_t *)xbox_GetMemoryBase());
    if (!g_apu_state)
        fprintf(stderr, "[BOOT] no APU, the game will run without sound\n");

    xbox_kernel_init();
    saves_to_console(options.user_dir, console_folder());
    xbox_path_init(options.game_dir, console_folder());
    xbox_kernel_bridge_init();
    xbox_OhciInit();
    g_esp = XBOX_STACK_TOP;

    xbox_WatchdogStart();

    version_build_line(build, sizeof build);
    fprintf(stderr, "[BOOT] %s, %s\n", version_project, build);
    fprintf(stderr, "[BOOT] %s version, game %s, console %s\n", disc->name, options.game_dir, console_folder());
    settings_print();
    sun_use_disc(options.game_dir);
    library_run();

    fprintf(stderr, "[BOOT] the game returned\n");
    xbox_kernel_shutdown();
    xbox_MemoryLayoutShutdown();
    free(xbe);
    return 0;
}

static void prepare_gpu(void)
{
    /* What is made on the side would count as slow frames. */
    gpu_prepare(options.game_dir, options.user_dir, measure_runs() ? NULL : xbe, xbe_size);
}

static int start_gpu(void)
{
    /* Without a window nobody is playing: a test must not follow the controller
     * someone else plays with. */
    if (!options.headless && !SDL_Init(SDL_INIT_GAMEPAD))
        fprintf(stderr, "[BOOT] no controllers: %s\n", SDL_GetError());
    if (options.software)
        return 0;
    /* On a Mac a borderless window would otherwise move to a Space of its own. */
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "[BOOT] %s\n", SDL_GetError());
        return 0;
    }
    if (gpu_start(options.gpu[0] ? options.gpu : setting_graphics()))
        return 1;
    /* The player's choice may have stopped working, such as with a new driver. */
    if (!options.gpu[0] && setting_graphics() && gpu_start(NULL))
        return 1;
    fprintf(stderr, "[BOOT] no usable graphics card, drawing on the CPU\n");
    return 0;
}

#ifdef _WIN32
/* The program has no console of its own. Started from a terminal it writes there, as long as
 * nobody redirects it. */
static void use_terminal(void)
{
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);

    if ((output && output != INVALID_HANDLE_VALUE) || !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
}
#endif

/* For the settings in use, and for the other style that F10 goes over to. */
static int make_shaders(void)
{
    const int wanted[] = { setting(SETTING_ANTI_ALIASING), setting(SETTING_AUTO_ANTI_ALIASING), setting(SETTING_AWAKENED_ANTI_ALIASING) };
    int samples[SDL_arraysize(wanted)], count = 0;

    if (!start_gpu())
        return 1;
    for (size_t i = 0; i < SDL_arraysize(wanted) - (setting(SETTING_PROFILE) == PROFILE_AUTOMATIC ? 0 : 2); i++) {
        bool is_new = true;

        for (int k = 0; k < count; k++)
            is_new &= samples[k] != wanted[i];
        if (is_new)
            samples[count++] = wanted[i];
    }
    gpu_make_shaders(options.user_dir, xbe, xbe_size, samples, count);
    return 0;
}

static int run(int argc, char **argv)
{
    int status = options_parse(&options, argc, argv);

    if (status >= 0)
        return status;
    if (options.test_library[0])
        return library_test(options.test_library);
    /* Linux finds a desktop entry under this name. */
    SDL_SetAppMetadata(version_project, NULL, "io.github.fthomys.heros_tail_recompiled");
    if (options.prepare)
        return launcher_prepare(options.home_dir, options.user_dir, options.game_dir);
    if (options.play)
        return launcher_play(options.home_dir, options.user_dir, options.passed_on, options.passed_on_count);
    if (!options.game_dir[0])
        return launcher_run(options.home_dir, options.user_dir);
    switch2_teach();
    if (!open_disc(options.game_dir))
        return 1;
    if (options.save_textures)
        return texture_packs_write_all(options.game_dir, options.user_dir, NULL, NULL) < 0;
    options_use_disc(&options);
    if (options.make_shaders) {
        setvbuf(stderr, NULL, _IONBF, 0);
        settings_load(options.user_dir);
        return make_shaders();
    }
    if (!library_load(options.library))
        return EXIT_LIBRARY;
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    crash_handler_install(options.library);
    settings_load(options.user_dir);
    game_options_adopt(options.user_dir);
    if (!options.measure[0])
        discord_start(options.headless);
    if (options.dump_threads > 0)
        threads_dump_every(options.dump_threads);
    if (options.measure[0] && !measure_begin(options.measure, options.user_dir)) {
        fprintf(stderr, "--measure takes a screen such as 2560x1440@60.\n");
        return 2;
    }
    if (start_gpu()) {
        /* Measuring writes the settings down, a test does not follow the screen it runs beside. */
        if (!options.headless || measure_runs())
            settings_use_screen();
        if (options.shots_dir[0])
            screenshots_start(options.shots_dir, gpu_screenshot);
        return window_run(prepare_gpu, boot, !options.headless, options.user_dir);
    }
    if (measure_runs()) {
        fprintf(stderr, "[MEASURE] there is no graphics card to measure\n");
        return 1;
    }
#ifdef _WIN32
    /* The toolkit opens its window itself. */
    options_use_software();
    if (options.shots_dir[0])
        screenshots_start(options.shots_dir, NULL);
    return boot();
#else
    /* The toolkit's window for it is SDL2, which cannot be linked next to SDL3. */
    fprintf(stderr, "[BOOT] drawing on the CPU (--software) is only there on Windows so far\n");
    return 1;
#endif
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    use_terminal();
#endif
    return run(argc, argv);
}
