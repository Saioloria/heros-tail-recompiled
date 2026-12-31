#ifndef HEROS_TAIL_GAME_OPTIONS_H
#define HEROS_TAIL_GAME_OPTIONS_H

/* The game's own options: volumes, vibration, its camera and which way is up. It keeps them in memory and in its saved
 * games; settings.ini has them too and counts, so that the launcher can show them and nobody has to save for them. */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t words;             /* nine in a row, as in a saved game: the language first */
    uint32_t pads, port;        /* the controllers, and which one is played with */
    uint32_t vibrate;           /* turns the vibration on and off */
} GameOptionAddresses;

/* Once a frame on the game's thread. */
void game_options_frame(const GameOptionAddresses *game);
/* Somebody moves the bar of a volume: the game's number counts until it stays the same for a moment. */
void game_options_bar_moved(void);
bool game_options_bar_moves(void);

/* For settings.ini files from before these were in it, or from before anybody changed one: what the newest saved game has. */
void game_options_adopt(const char *user_dir);
/* The same from what the file of an imported game has for all places. */
void game_options_adopt_from(const uint8_t *common);

#endif
