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

enum { SCALE, SAMPLES, RATE };

/* What was measured for a look, by its place in the settings. */
static SettingId measured_for(MeasuredLook look, int which)
{
    return (SettingId)((look == LOOK_PLAIN ? SETTING_AUTO_SCALE : SETTING_AWAKENED_SCALE) + which);
}

static MeasuredLook look_now(void)
{
    return setting(SETTING_STYLE) == STYLE_ORIGINAL ? LOOK_PLAIN : LOOK_AWAKENED;
}

static int measured(int which)
{
    const MeasuredLook now = look_now(), other = now == LOOK_PLAIN ? LOOK_AWAKENED : LOOK_PLAIN;

    return setting(measured_for(setting(measured_for(now, SCALE)) ? now : other, which));
}

bool profile_is_measured(void)
{
    return setting(measured_for(look_now(), SCALE)) != 0;
}

/* What a profile makes of the three. */
static void look_of(Profile profile, int *scale, int *samples, int *anisotropy)
{
    if (profile == PROFILE_AUTOMATIC && measured(SCALE)) {
        *scale = measured(SCALE);
        *samples = measured(SAMPLES);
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
    const bool leaves_original = setting(SETTING_PROFILE) == PROFILE_ORIGINAL && profile != PROFILE_ORIGINAL;

    setting_change(SETTING_PROFILE, profile);
    if (leaves_original && setting_default(SETTING_WIDESCREEN))
        setting_change(SETTING_WIDESCREEN, 1);
    if (profile == PROFILE_CUSTOM)
        return;
    use_look(profile);
    if (profile == PROFILE_ORIGINAL) {
        setting_change(SETTING_WIDESCREEN, 0);
        setting_change(SETTING_FRAME_RATE, 0);
        setting_change(SETTING_STYLE, STYLE_ORIGINAL);
    } else if (profile == PROFILE_AUTOMATIC && measured(SCALE)) {
        setting_change(SETTING_WIDESCREEN, 1);
        setting_change(SETTING_FRAME_RATE, measured(RATE));
    }
}

void profile_choose_style(int style)
{
    const bool automatic = profile_now() == PROFILE_AUTOMATIC && measured(SCALE), usual_rate = setting(SETTING_FRAME_RATE) == measured(RATE);

    setting_change(SETTING_STYLE, style);
    if (!automatic)
        return;
    use_look(PROFILE_AUTOMATIC);
    if (usual_rate)
        setting_change(SETTING_FRAME_RATE, measured(RATE));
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
    setting_change(measured_for(look_now(), SCALE), step.scale);
    setting_change(measured_for(look_now(), SAMPLES), step.samples);
}

void profile_wear(MeasuredLook look)
{
    static int own = -1;

    if (own < 0)
        own = setting(SETTING_STYLE) == STYLE_CUSTOM;
    setting_override(SETTING_STYLE, look == LOOK_PLAIN ? STYLE_ORIGINAL : look == LOOK_LITTLE || own ? STYLE_CUSTOM : STYLE_AWAKENED);
    for (int id = 0; look == LOOK_LITTLE && id < SETTINGS; id++)
        if (style_is_part(id) && setting((SettingId)id) != PART_OFF)
            setting_override((SettingId)id, PART_LOW);
}

void profile_measured(MeasuredLook look, Step step, int frame_rate)
{
    setting_change(measured_for(look, SCALE), step.scale);
    setting_change(measured_for(look, SAMPLES), step.samples);
    setting_change(measured_for(look, RATE), frame_rate);
    if (setting(SETTING_PROFILE) == PROFILE_AUTOMATIC && look == look_now())
        profile_choose(PROFILE_AUTOMATIC);
}

bool profile_step_down(void)
{
    const int scale = measured(SCALE), samples = measured(SAMPLES), rate = measured(RATE);
    int step = profile_step_count - 1;

    if (rate > 60 && setting(SETTING_FRAME_RATE) == rate) {
        setting_change(measured_for(look_now(), RATE), 60);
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
