#include "profiles.h"

#include <SDL3/SDL_stdinc.h>

#include "style.h"

static const struct { int scale, samples, anisotropy; } looks[PROFILES] = {
    [PROFILE_ORIGINAL] = { 1, 1, 1 }, [PROFILE_LOW] = { 2, 1, 4 }, [PROFILE_MEDIUM] = { 3, 2, 8 }, [PROFILE_HIGH] = { 4, 4, 16 },
    [PROFILE_ULTRA] = { 6, 4, 16 }, [PROFILE_EPIC] = { 8, 8, 16 }
};

const Step profile_steps[] = {
    { 1, 1 }, { 2, 1 }, { 2, 2 }, { 2, 4 }, { 3, 2 }, { 3, 4 }, { 4, 2 }, { 4, 4 }, { 5, 2 }, { 5, 4 }, { 6, 2 }, { 6, 4 }, { 8, 2 }, { 8, 4 }
};
const int profile_step_count = SDL_arraysize(profile_steps);

bool profile_is_measured(void)
{
    return setting(SETTING_AUTO_SCALE) != 0;
}

/* What a profile makes of the three. */
static void look_of(Profile profile, int *scale, int *samples, int *anisotropy)
{
    if (profile == PROFILE_AUTOMATIC && profile_is_measured()) {
        *scale = setting(SETTING_AUTO_SCALE);
        *samples = setting(SETTING_AUTO_ANTI_ALIASING);
        *anisotropy = 16;
        return;
    }
    if (profile == PROFILE_AUTOMATIC)
        profile = PROFILE_ORIGINAL;
    *scale = looks[profile].scale;
    *samples = looks[profile].samples;
    *anisotropy = looks[profile].anisotropy;
}

Profile profile_now(void)
{
    const Profile chosen = (Profile)setting(SETTING_PROFILE);
    int scale, samples, anisotropy;

    if (chosen == PROFILE_CUSTOM)
        return chosen;
    look_of(chosen, &scale, &samples, &anisotropy);
    return setting(SETTING_RENDER_SCALE) == scale && setting(SETTING_ANTI_ALIASING) == samples && setting(SETTING_ANISOTROPY) == anisotropy
           ? chosen : PROFILE_CUSTOM;
}

static void use_look(Profile profile)
{
    int scale, samples, anisotropy;

    look_of(profile, &scale, &samples, &anisotropy);
    setting_change(SETTING_RENDER_SCALE, scale);
    setting_change(SETTING_ANTI_ALIASING, samples);
    setting_change(SETTING_ANISOTROPY, anisotropy);
}

void profile_choose(Profile profile)
{
    setting_change(SETTING_PROFILE, profile);
    if (profile == PROFILE_CUSTOM)
        return;
    use_look(profile);
    if (profile == PROFILE_ORIGINAL) {
        setting_change(SETTING_WIDESCREEN, 0);
        setting_change(SETTING_FRAME_RATE, 0);
        setting_change(SETTING_STYLE, STYLE_ORIGINAL);
    } else if (profile == PROFILE_AUTOMATIC && profile_is_measured()) {
        setting_change(SETTING_WIDESCREEN, 1);
        setting_change(SETTING_FRAME_RATE, setting(SETTING_AUTO_FRAME_RATE));
    }
}

void profile_override(Profile profile)
{
    int scale, samples, anisotropy;

    setting_override(SETTING_PROFILE, profile);
    if (profile == PROFILE_ORIGINAL)
        setting_override(SETTING_STYLE, STYLE_ORIGINAL);
    if (profile == PROFILE_CUSTOM)
        return;
    look_of(profile, &scale, &samples, &anisotropy);
    setting_override(SETTING_RENDER_SCALE, scale);
    setting_override(SETTING_ANTI_ALIASING, samples);
    setting_override(SETTING_ANISOTROPY, anisotropy);
}

bool profile_step_fits(int step, int width, int height)
{
    return profile_steps[step].scale <= SDL_max(2, SDL_max((width + 639) / 640, (height + 479) / 480));
}

static void remember(Step step)
{
    setting_change(SETTING_AUTO_SCALE, step.scale);
    setting_change(SETTING_AUTO_ANTI_ALIASING, step.samples);
}

void profile_measured(Step step, int frame_rate)
{
    remember(step);
    setting_change(SETTING_AUTO_FRAME_RATE, frame_rate);
    if (setting(SETTING_PROFILE) == PROFILE_AUTOMATIC)
        profile_choose(PROFILE_AUTOMATIC);
}

bool profile_step_down(void)
{
    const int scale = setting(SETTING_AUTO_SCALE), samples = setting(SETTING_AUTO_ANTI_ALIASING);
    const int rate = setting(SETTING_AUTO_FRAME_RATE);
    int step = profile_step_count - 1;

    if (rate > 60 && setting(SETTING_FRAME_RATE) == rate) {
        setting_change(SETTING_AUTO_FRAME_RATE, 60);
        setting_change(SETTING_FRAME_RATE, 60);
        return true;
    }
    while (step > 0 && (profile_steps[step].scale != scale || profile_steps[step].samples != samples))
        step--;
    for (step--; step >= 0; step--)
        if (profile_steps[step].scale <= scale) {
            remember(profile_steps[step]);
            use_look(PROFILE_AUTOMATIC);
            return true;
        }
    return false;
}
