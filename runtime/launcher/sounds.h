#ifndef HEROS_TAIL_LAUNCHER_SOUNDS_H
#define HEROS_TAIL_LAUNCHER_SOUNDS_H

#include <stdbool.h>

/* What the launcher sounds like, made by tools/launcher_sounds.py. As loud as `launcher-sound` says. All of it on the
 * window's thread, and silent without a sound device and while the window is hidden for a test. */

/* Percent, for whatever changes the volume. */
enum { VOLUME_STEP = 5 };

typedef enum {
    SOUND_MOVE, SOUND_SELECT, SOUND_BACK, SOUND_CHANGE, SOUND_SWITCH_ON, SOUND_SWITCH_OFF, SOUND_PAGE, SOUND_ERROR,
    SOUND_STONE,                /* another disc for the gate */
    SOUND_READY,                /* something that took long is done */
    SOUND_CHIRP,                /* the hatchling */
    SOUND_CRACK, SOUND_BURST,   /* the crystals */
    SOUND_DIVE,                 /* into the gate */
    SOUND_COUNT
} LauncherSound;

void sounds_open(void);
void sounds_close(void);
/* Whether there is anything to hear them with. */
bool sounds_there(void);
/* Each time a little different, as real things are. */
void sound_play(LauncherSound sound);
/* Once a frame: how much of the valley is awake, and how loud it is, 0 to 1. */
void sounds_valley(float awake, float loud);
/* Again and again while the game runs: what still sounds dies away, then the device pauses. False brings it back. */
void sounds_rest(bool on);

#endif
