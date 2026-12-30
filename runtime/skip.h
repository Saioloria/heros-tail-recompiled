#ifndef HEROS_TAIL_SKIP_H
#define HEROS_TAIL_SKIP_H

/* Hold B, or Space or the key for talking, to skip a film or a scene with all that is said in it. A film is ended the way the
 * game ends those it lets one skip. A scene still runs on, as fast as the computer can, unseen and silent, so that everything
 * happens that it does. A press goes on to the next line only. */

#include <stdbool.h>
#include <stdint.h>

#include "dialog.h"

typedef struct {
    uint32_t scenes;            /* how many scenes hold the world still */
    uint32_t paint;             /* draws the interface, and with it our line */
    uint32_t painter;           /* the table of the last to come there, which has the whole screen */
    uint32_t style, write;      /* how the next line looks; writes one */
    uint32_t fill;              /* fills a rectangle */
    uint32_t fonts;             /* points to the archive with the fonts, 0 before it is there */
    uint32_t sound, hush;       /* points to the sound engine; its function that stops what was started and left alone */
    uint32_t language;
    uint32_t archives, loading; /* those of the disc; how many are being loaded */
    uint32_t views[2], fades;   /* point to the world's and the interface's view; moves a view's fade on by a step */
    uint32_t text, texts;       /* finds a text by its number, in there */
    DialogAddresses dialog;
} SkipAddresses;

/* Once a frame, after the controllers were read. */
void skip_frame(const SkipAddresses *game);
/* On entry of the frame of a film. */
void skip_film(void);
/* As somebody begins to say something. */
void skip_line_begins(void);
/* In place of the function that draws the interface. */
void skip_paint(const SkipAddresses *game);
/* In place of the functions that draw a frame and hand it over. */
void skip_draw(uint32_t original);
void skip_hand_over(uint32_t original);

/* Whether there is something that can be skipped now, whether a film is shown, whether a scene runs fast, and whether one did a
 * moment ago. Any thread. */
bool skip_offered(void);
bool skip_film_runs(void);
bool skip_running(void);
/* How long a frame of a scene that runs fast is, in seconds. The game's thread. */
float skip_step(void);
bool skip_ran(void);

#endif
