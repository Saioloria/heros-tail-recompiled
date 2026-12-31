#ifndef HEROS_TAIL_LAUNCHER_SCREENS_H
#define HEROS_TAIL_LAUNCHER_SCREENS_H

#include <stdbool.h>

#include "boxes.h"
#include "texts.h"

/* The pages of the launcher. launcher.c shows one at a time, over the valley. */
typedef enum { SCREEN_MAIN, SCREEN_DISCS, SCREEN_SAVES, SCREEN_SETTINGS, SCREEN_TEXTURES, SCREEN_TOOLS, SCREENS } Screen;

void screen_open(Screen screen);
/* The same, but going back leads here again. */
void screen_visit(Screen screen);

/* Both show what went wrong when they fail. Without an image the disc is translated again. */
void play_disc(int disc);
void prepare_disc(const char *image, int disc);
/* Asks for a disc image, which is then prepared. */
void ask_for_image(void);

/* The box that says what went wrong, with this text. */
void show_fault(LauncherText text);

/* The file dialog, whose answer comes later: false until then. `kinds` are endings as SDL takes them, NULL for any. */
void ask_for_file(LauncherText name, const char *kinds);
bool file_answered(char *path, size_t size);
/* With whatever the system has for a folder, a file or an address. */
void show_path(const char *path);
void show_page(const char *address);

/* The box in front of every page in which the computer is measured, and which then asks for the style with both of them to be seen. The
 * profile stays what it is, unless it is for `automatic`. */
bool measure_box_open(bool automatic);
bool measure_box_is_open(void);
void measure_box_ended(void);
/* From now on the game follows by itself: the question answers itself after a while, unless somebody is there, and whoever cancels is not asked again. */
void measure_box_goes_on(void);
void measure_box_touched(void);
void draw_measure_box(void);
/* The next picture of the film in it, when it is time for that and nothing else is drawn. Returns how many ms there are until the one after, -1
 * without a film. */
int measure_box_film(void);

/* The box in front of every page with a newer version of the program, and whether there is one to be had now. */
bool update_box_offers(void);
void update_box_open(void);
bool update_box_is_open(void);
void draw_update_box(void);

/* The box in front of every page that takes everything of the player into a folder beside the program, or back. It is only possible while the
 * folder is one that the program chose itself. Once all of it is moved this program has to end: another one is started already. */
bool portable_is_possible(void);
bool portable_is_on(void);
bool portable_is_busy(void);
void portable_box_open(void);
bool portable_box_is_open(void);
bool portable_box_moved(void);
void draw_portable_box(void);

/* The pages in files of their own; what is to be done when one of them comes. */
void settings_page_open(void);
void draw_settings(void);
void saves_page_open(void);
void draw_saves(void);
void textures_page_open(void);
void draw_textures(void);
/* Percent of the remaster, -1 while there is none. */
int textures_progress(void);
/* Whether anything of it is at work in the user folder. */
bool textures_page_works(void);
/* Before the program ends, or its folder goes elsewhere. */
void textures_page_close(void);

#endif
