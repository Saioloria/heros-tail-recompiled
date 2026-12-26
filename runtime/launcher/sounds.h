#ifndef HEROS_TAIL_LAUNCHER_SOUNDS_H
#define HEROS_TAIL_LAUNCHER_SOUNDS_H

#include <stdbool.h>

/* What a click sounds like, made by tools/launcher_sounds.py. As loud as `launcher-volume` says. All of it on the
 * window's thread, and silent without a sound device and while the window is hidden for a test. */

/* Percent, for whatever changes the volume. */
enum { VOLUME_STEP = 5 };

typedef enum { SOUND_SELECT, SOUND_BACK, SOUND_CHANGE, SOUND_SWITCH_ON, SOUND_SWITCH_OFF, SOUND_COUNT } LauncherSound;

void sounds_open(void);
void sounds_close(void);
/* Whether there is anything to hear them with. */
bool sounds_there(void);
void sound_play(LauncherSound sound);
/* The device has nothing to do while the game runs. */
void sounds_rest(bool on);

#endif
