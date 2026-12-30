#ifndef HT_GPU_TIMING_H
#define HT_GPU_TIMING_H

#include <stdint.h>

/* Where the time of a frame goes. With HT_SLOW_FRAMES=25 every frame that takes longer than
 * 25 ms is logged with what it did, and every one that lacks something whose shaders are new. */
typedef enum {
    TIME_DRAWING,               /* all of the renderer, with the others in it */
    TIME_SHADERS, TIME_PIPELINES, TIME_TEXTURES,
    TIME_WAITING,               /* for the card to be done with older frames */
    TIME_READING,               /* pictures back from the card */
    TIMES
} TimeOf;

/* With HT_FRAME_TIMES=FILE each of these becomes a line there: what, when it began and
 * ended in ms, and how many vertical blanks the game had seen. */
typedef enum {
    MOMENT_GAME,                /* the game is done with a frame */
    MOMENT_DRAWN,               /* the renderer hands it over */
    MOMENT_SHOWN,               /* the window gives it to the screen */
    MOMENT_FILM                 /* a film has its next picture */
} Moment;

void timing_moment(Moment what, uint64_t start);
uint64_t timing_start(void);
void timing_end(TimeOf what, uint64_t start);
/* A frame is drawn, and the window has given one to the screen that was not there before. */
void timing_frame(void);
/* Returns how many ms after the one before, 0 for the first. */
float timing_shown(void);
/* So many draws were left out of this frame, and whether the last picture stays for it. Before timing_frame(). */
void timing_left_out(int draws, int stays);

/* What somebody sees who looks at the frame rate: of the frames that were shown, except for what the renderer needed. */
enum { TIMING_SLICES = 64 };
typedef struct {
    float rate, mean, longest;          /* of the last second, in frames a second and ms */
    float low;                          /* the rate of the slowest hundredth of the last ten seconds, 0 while there are too few */
    float drawing, waiting;             /* ms a frame that the renderer works, and waits for the card */
    float slices[TIMING_SLICES];        /* the longest frame of each sixteenth of a second, the newest at the end; 0 without one */
} TimingSeen;
/* Any thread. */
void timing_look(TimingSeen *seen);
/* Of the longest frame drawn since a time of SDL_GetTicksNS(): ms in all, of that in the renderer, and of that for each of these. And how many frames
 * lacked something whose shaders were new. Any thread. */
typedef struct { float took, drawing, waiting, shaders, textures; int lacking; } TimingWhy;
void timing_why(uint64_t start, TimingWhy *out);
/* How long frames took in ms on the mean, the slowest tenth of them, and how much of it was waiting for the card. */
typedef struct { float mean, slowest, waits; } TimingTook;
/* Returns how many frames were drawn since a time of SDL_GetTicksNS(). Any thread. */
uint32_t timing_since(uint64_t start, TimingTook *out);

#endif
