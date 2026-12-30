#ifndef HEROS_TAIL_PROFILES_H
#define HEROS_TAIL_PROFILES_H

#include "settings.h"

/* Resolution, smooth edges and sharp textures under one name. */
typedef enum {
    PROFILE_ORIGINAL, PROFILE_AUTOMATIC, PROFILE_LOW, PROFILE_MEDIUM, PROFILE_HIGH, PROFILE_ULTRA, PROFILE_EPIC,
    PROFILE_CUSTOM,             /* what somebody chose piece by piece */
    PROFILES
} Profile;

/* The one whose settings are in use. */
Profile profile_now(void);
/* Changes its settings. The original also takes widescreen, a rate of its own and the style away, automatic brings them. */
void profile_choose(Profile profile);
/* The same for this run only. */
void profile_override(Profile profile);
/* Another Style of style.h. Automatic goes over to what was measured for it. */
void profile_choose_style(int style);
/* Whether this computer was measured for the style in use (measure.c). Until then automatic takes what is known of the other style, and
 * without that it is as the original. */
bool profile_is_measured(void);

/* From the cheapest to the dearest picture. Sharpness comes before smooth edges, and those before more pictures a second. */
typedef struct { int scale, samples; } Step;
extern const Step profile_steps[];
extern const int profile_step_count;
/* Whether a step is of use on a screen of this size: more than one of our pixels for each of it is not. */
bool profile_step_fits(int step, int width, int height);
/* One down from what automatic uses: first to 60 pictures a second, then in the picture. False at the bottom. Widescreen
 * stays as it is, and so does a frame rate of the player's own. */
bool profile_step_down(void);

/* Automatic is measured for the look of the disc and for ours, or the player's own mix of it. The third is only tried where ours is too much:
 * every part of it at its weakest. */
typedef enum { LOOK_PLAIN, LOOK_AWAKENED, LOOK_LITTLE, LOOKS_MEASURED } MeasuredLook;
/* For this run only. */
void profile_wear(MeasuredLook look);
/* What automatic uses with it from now on. */
void profile_measured(MeasuredLook look, Step step, int frame_rate);

#endif
