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
/* Changes its settings. The original also takes the style, widescreen and a rate of its own away, automatic brings the last two. */
void profile_choose(Profile profile);
/* The same for this run only. */
void profile_override(Profile profile);
/* Whether this computer was measured, which automatic needs (measure.c). Until then it is as the original. */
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

/* What automatic uses from now on. */
void profile_measured(Step step, int frame_rate);

#endif
