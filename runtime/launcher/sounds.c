#include "sounds.h"

#include <math.h>

#include <SDL3/SDL.h>

#include "../log.h"
#include "../settings.h"
#include "art.h"

enum { VOICES = 4 };
static const ArtFile files[SOUND_COUNT] = {
    [SOUND_SELECT] = ART_SELECT_WAV, [SOUND_BACK] = ART_BACK_WAV, [SOUND_CHANGE] = ART_CHANGE_WAV,
    [SOUND_SWITCH_ON] = ART_SWITCH_ON_WAV, [SOUND_SWITCH_OFF] = ART_SWITCH_OFF_WAV
};
static struct { SDL_AudioSpec spec; Uint8 *data; Uint32 size; } recordings[SOUND_COUNT];
static SDL_AudioDeviceID device;
static SDL_AudioStream *voices[VOICES];
static int next_voice;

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
    for (int i = 0; i < SOUND_COUNT; i++) {
        size_t size;
        const unsigned char *file = art_file(files[i], &size);

        if (!file || !SDL_LoadWAV_IO(SDL_IOFromConstMem(file, size), true, &recordings[i].spec, &recordings[i].data, &recordings[i].size)) {
            log_line(LOG_WARN, "launcher", "sound %d cannot be read: %s", i, SDL_GetError());
            sounds_close();
            return;
        }
    }
    for (int i = 0; i < VOICES; i++) {
        voices[i] = SDL_CreateAudioStream(&recordings[0].spec, &recordings[0].spec);
        if (voices[i])
            SDL_BindAudioStream(device, voices[i]);
    }
}

void sounds_close(void)
{
    /* Streams first: the device would go on asking them. */
    for (int i = 0; i < VOICES; i++)
        SDL_DestroyAudioStream(voices[i]);
    if (device)
        SDL_CloseAudioDevice(device);
    for (int i = 0; i < SOUND_COUNT; i++)
        SDL_free(recordings[i].data);
    SDL_zeroa(voices);
    SDL_zeroa(recordings);
    device = 0;
}

bool sounds_there(void)
{
    return device != 0;
}

void sound_play(LauncherSound sound)
{
    SDL_AudioStream *voice = voices[next_voice];

    if (!device || !voice || !setting(SETTING_LAUNCHER_VOLUME))
        return;
    next_voice = (next_voice + 1) % VOICES;
    SDL_ClearAudioStream(voice);
    /* Bent, so that half of the way sounds about half as loud. */
    SDL_SetAudioStreamGain(voice, powf(setting(SETTING_LAUNCHER_VOLUME) / 100.0f, 1.5f));
    SDL_PutAudioStreamData(voice, recordings[sound].data, (int)recordings[sound].size);
    SDL_FlushAudioStream(voice);
}

void sounds_rest(bool on)
{
    if (!device)
        return;
    if (on)
        SDL_PauseAudioDevice(device);
    else
        SDL_ResumeAudioDevice(device);
}
