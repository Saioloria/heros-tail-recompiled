#include "sounds.h"

#include <math.h>

#include <SDL3/SDL.h>

#include "../log.h"
#include "../settings.h"
#include "art.h"

enum { AWAKE = SOUND_COUNT, WITHERED, ALL, VOICES = 10, AHEAD = 1 /* seconds of the valley that wait to be played */ };
static const ArtFile files[ALL] = {
    [SOUND_MOVE] = ART_MOVE_WAV, [SOUND_SELECT] = ART_SELECT_WAV, [SOUND_BACK] = ART_BACK_WAV, [SOUND_CHANGE] = ART_CHANGE_WAV,
    [SOUND_SWITCH_ON] = ART_SWITCH_ON_WAV, [SOUND_SWITCH_OFF] = ART_SWITCH_OFF_WAV, [SOUND_PAGE] = ART_PAGE_WAV,
    [SOUND_ERROR] = ART_ERROR_WAV, [SOUND_STONE] = ART_STONE_WAV, [SOUND_READY] = ART_READY_WAV, [SOUND_CHIRP] = ART_CHIRP_WAV,
    [SOUND_CRACK] = ART_CRACK_WAV, [SOUND_BURST] = ART_BURST_WAV, [SOUND_DIVE] = ART_DIVE_WAV, [AWAKE] = ART_AWAKE_WAV,
    [WITHERED] = ART_WITHERED_WAV
};

typedef struct { SDL_AudioSpec spec; Uint8 *data; Uint32 size; } Recording;
static Recording recordings[ALL];
static SDL_AudioDeviceID device;
static SDL_AudioStream *voices[VOICES];
static int next_voice;

/* The valley's two loops, awake and withered. */
static struct { SDL_AudioStream *stream; Uint32 at; float gain; } loops[2];

static bool open_loops(void)
{
    for (int i = 0; i < 2; i++) {
        const SDL_AudioSpec *spec = &recordings[AWAKE + i].spec;

        loops[i].stream = SDL_CreateAudioStream(spec, spec);
        if (!loops[i].stream || !SDL_BindAudioStream(device, loops[i].stream))
            return false;
        SDL_SetAudioStreamGain(loops[i].stream, 0);
    }
    return true;
}

void sounds_open(void)
{
    /* A test may name a driver of SDL's that writes a file. */
    if (SDL_getenv("HT_HIDE_WINDOW") && !SDL_getenv("SDL_AUDIO_DRIVER"))
        return;
    device = SDL_InitSubSystem(SDL_INIT_AUDIO) ? SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL) : 0;
    if (!device) {
        log_line(LOG_INFO, "launcher", "no sound: %s", SDL_GetError());
        return;
    }
    for (int i = 0; i < ALL; i++) {
        size_t size;
        const unsigned char *file = art_file(files[i], &size);

        if (!file || !SDL_LoadWAV_IO(SDL_IOFromConstMem(file, size), true, &recordings[i].spec, &recordings[i].data, &recordings[i].size)) {
            log_line(LOG_WARN, "launcher", "sound %d cannot be read: %s", i, SDL_GetError());
            sounds_close();
            return;
        }
    }
    for (int i = 0; i < VOICES; i++) {
        const SDL_AudioSpec *spec = &recordings[SOUND_MOVE].spec;

        voices[i] = SDL_CreateAudioStream(spec, spec);
        if (voices[i])
            SDL_BindAudioStream(device, voices[i]);
    }
    if (!open_loops())
        log_line(LOG_WARN, "launcher", "the valley is silent: %s", SDL_GetError());
}

void sounds_close(void)
{
    /* Streams first: the device would go on asking them. */
    for (int i = 0; i < VOICES; i++)
        SDL_DestroyAudioStream(voices[i]);
    for (int i = 0; i < 2; i++)
        SDL_DestroyAudioStream(loops[i].stream);
    if (device)
        SDL_CloseAudioDevice(device);
    for (int i = 0; i < ALL; i++)
        SDL_free(recordings[i].data);
    SDL_zeroa(voices);
    SDL_zeroa(loops);
    SDL_zeroa(recordings);
    device = 0;
}

bool sounds_there(void)
{
    return device != 0;
}

/* Bent, so that half of the way sounds about half as loud. At its loudest the crystals burst just below what the device
 * can take. */
static float loudness(void)
{
    return powf(setting(SETTING_LAUNCHER_VOLUME) / 100.0f, 1.5f);
}

void sound_play(LauncherSound sound)
{
    static Uint64 moved;
    const Recording *of = &recordings[sound];
    SDL_AudioStream *voice = voices[next_voice];

    if (!device || !voice || !setting(SETTING_LAUNCHER_VOLUME))
        return;
    /* A pointer that crosses a list would rattle. */
    if (sound == SOUND_MOVE && SDL_GetTicks() - moved < 45)
        return;
    if (sound == SOUND_MOVE)
        moved = SDL_GetTicks();
    next_voice = (next_voice + 1) % VOICES;
    SDL_ClearAudioStream(voice);
    SDL_SetAudioStreamGain(voice, loudness() * (0.88f + 0.12f * SDL_randf()));
    SDL_SetAudioStreamFrequencyRatio(voice, sound == SOUND_CRACK ? 0.75f + 0.6f * SDL_randf() : sound == SOUND_MOVE || sound == SOUND_CHIRP ? 0.95f + 0.1f * SDL_randf() : 1);
    SDL_PutAudioStreamData(voice, of->data, (int)of->size);
    SDL_FlushAudioStream(voice);
}

void sounds_valley(float awake, float loud)
{
    static Uint64 before;
    const Uint64 now = SDL_GetTicks();
    const float wanted[2] = { awake * loud, (1 - awake) * loud }, step = SDL_min((now - before) / 1000.0f, 0.2f);

    before = now;

    for (int i = 0; device && i < 2 && loops[i].stream; i++) {
        const Recording *of = &recordings[AWAKE + i];
        const int ahead = AHEAD * of->spec.freq * SDL_AUDIO_FRAMESIZE(of->spec);

        /* It comes and goes slowly. */
        loops[i].gain += (wanted[i] - loops[i].gain) * SDL_min(1.0f, step * 1.6f);
        SDL_SetAudioStreamGain(loops[i].stream, loops[i].gain * loudness());
        for (int queued = SDL_GetAudioStreamQueued(loops[i].stream); queued < ahead;) {
            const Uint32 part = SDL_min((Uint32)ahead / 2, of->size - loops[i].at);

            if (!SDL_PutAudioStreamData(loops[i].stream, of->data + loops[i].at, (int)part))
                break;
            loops[i].at = (loops[i].at + part) % of->size;
            queued += (int)part;
        }
    }
}

void sounds_rest(bool on)
{
    enum { DIES_AWAY = 4200 };
    static Uint64 since;

    if (!device)
        return;
    if (!on) {
        since = 0;
        SDL_ResumeAudioDevice(device);
        return;
    }
    if (!since)
        since = SDL_GetTicks();
    /* It begins softly again afterwards. */
    for (int i = 0; i < 2; i++) {
        loops[i].gain = 0;
        SDL_SetAudioStreamGain(loops[i].stream, 0);
    }
    if (SDL_GetTicks() - since > DIES_AWAY && !SDL_AudioDevicePaused(device))
        SDL_PauseAudioDevice(device);
}
