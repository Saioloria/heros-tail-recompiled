#ifndef HEROS_TAIL_LAUNCHER_WORK_H
#define HEROS_TAIL_LAUNCHER_WORK_H

#include <stdbool.h>

#include "../profiles.h"
#include "texts.h"

/* What the launcher does, without how it looks: which discs are ready, preparing one with `recomp prepare`,
 * and playing. Discs are numbers into discs[]. */

/* `home` holds the discs, `user` the settings, the saved games and the log. */
void work_open(const char *home, const char *user);
const char *work_user_folder(void);
const char *work_home_folder(void);

/* Looks again which discs are there. */
void work_look(void);
bool work_ready(int disc);
/* One that is unpacked and has to be translated: somebody ended that on the way, or it was for another version of this program, as before an
 * update. Then it is too old as well. */
bool work_unready(int disc);
bool work_too_old(int disc);
/* The one of those to begin with while none is ready, -1 without one. */
int work_to_renew(void);
/* The one to play: the last one played while it is ready, else any that is, else -1. Also -1 while the one that was
 * to be played is translated again. */
int work_chosen(void);
void work_choose(int disc);
/* An unpacked disc, ready or not: the last one played, or any. -1 without one. */
int work_unpacked(void);
/* The folder with its default.xbe. Holds until the next call. */
const char *work_disc_folder(int disc);

typedef enum { STEP_READ, STEP_UNPACK, STEP_ANALYSE, STEP_TRANSLATE, STEP_COMPILE, WORK_STEPS } WorkStep;
typedef enum {
    FAULT_NONE, FAULT_NO_FILE, FAULT_NOT_A_DISC, FAULT_OTHER_GAME, FAULT_NO_SPACE,
    FAULT_NEW_VERSION,          /* the game, but not in discs[]. `detail` says which build */
    FAULT_NO_TRANSLATOR,        /* `detail` is where it should be */
    FAULT_PREPARE,              /* `detail` is what the translator said */
    FAULT_GAME                  /* `code` is what the game ended with */
} WorkFault;

typedef struct {
    WorkStep step;
    float done;                 /* 0 to 1, never backwards */
    int seconds;                /* left, -1 while nobody knows */
    int disc;                   /* -1 until the image is recognised */
    WorkFault fault;
    int code;
    char detail[400];
} WorkProgress;

typedef enum {
    WORK_NOTHING, WORK_PREPARED, WORK_CANCELLED, WORK_FAILED, WORK_GAME_ENDED,
    WORK_MAKES_AGAIN,           /* the library did not fit the program any more */
    WORK_MADE_AGAIN,            /* now it does: work_play_on() goes on with the game */
    WORK_MEASURED               /* or it could not be, then work_measured() is not done */
} WorkEvent;

/* From a disc image or a folder with a disc, or `disc` once more when `image` is NULL. */
bool work_prepare(const char *image, int disc);
void work_cancel(void);
bool work_is_preparing(void);
/* One that was too old. */
bool work_is_renewing(void);
/* While none is ready, it first translates the one of work_to_renew(), and WORK_MADE_AGAIN follows. `more` goes to the game as it is and has to stay until the game ends. */
bool work_play(const char *const *more, int count);
/* The same game again after WORK_MADE_AGAIN. */
bool work_play_on(void);
bool work_is_playing(void);
/* Of the preparing that runs or ran last, and what went wrong after WORK_FAILED. */
const WorkProgress *work_progress(void);
LauncherText work_step_text(WorkStep step);
/* That of FAULT_GAME takes the code. */
LauncherText work_fault_text(WorkFault fault);

/* Finds out what graphics this computer can do for a screen, by starting the game out of sight. It writes the profile
 * "automatic" itself. Playing or preparing ends it. */
bool work_measure(int width, int height, int rate);
bool work_is_measuring(void);

void work_measure_stop(void);

/* Has the driver make all shaders of the game for the settings in use, out of sight and on the side. When it has them already that takes a
 * moment. Playing, preparing or measuring ends it, and the game goes on from there. */
bool work_make_shaders(void);
/* 0 to 1, or -1 when nothing is made. */
float work_shaders_made(void);

/* `rate` is how many frames a second it is fast enough for, 0 for not even 60. */
typedef struct { int scale, samples, rate; } WorkTrial;
/* What came of a look: the best that is smooth enough, or the least there is when not even that was `good`. */
typedef struct { bool known, good; int scale, samples, rate, fps; } WorkFound;
typedef struct {
    MeasuredLook look;          /* the one on trial, and how many are done */
    int looks_done;
    int steps, count;           /* of its trials there will be so many at most, and those that ended */
    WorkTrial trials[12], tries;        /* `tries` is the one that runs */
    WorkFound found[LOOKS_MEASURED];
    char film[1200];            /* of the run in this look (gpu_film()), how many frames it has, and how many films there were */
    int frames, films;
    char views[LOOKS_MEASURED][1200];       /* the same moment in two looks, to compare them */
    bool done;
} WorkMeasure;
const WorkMeasure *work_measured(void);
/* Its pictures and films are of no use any more. */
void work_measure_tidy(void);

/* To be called often. Each end is told once. */
WorkEvent work_follow(void);
/* Ends what runs, except the game. */
void work_close(void);
/* This program once more, for when it ends itself. It finds its folders as at any other start. */
bool work_start_anew(void);

#endif
