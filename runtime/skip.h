#ifndef HEROS_TAIL_SKIP_H
#define HEROS_TAIL_SKIP_H

/* Hold A, or Space, to skip a film or a scene. A film is ended the way the game ends those it lets one skip. A scene
 * still runs on, as fast as the computer can, unseen and silent, so that everything happens that it does: to its end, or
 * to the next line somebody says. Those are skipped one by one, with a press. */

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

/* Whether there is something that can be skipped now, whether a press goes on in a talk, whether a film is shown, and whether a scene runs
 * fast. Any thread. */
bool skip_offered(void);
bool skip_talks(void);
bool skip_film_runs(void);
bool skip_running(void);

#endif
