#ifndef HEROS_TAIL_BUTTON_PICTURES_H
#define HEROS_TAIL_BUTTON_PICTURES_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t table;             /* turns the letter of a button in a text into a picture */
    uint32_t archives;          /* the list of loaded archives, and its length before it */
} ButtonPictureAddresses;

/* The buttons in the game's texts look like those of the controller in use, whose pictures are on the disc
 * (docs/game-notes/archives.md), or are the keys that do the same. Once a frame, on the game's thread. */
void button_pictures_choose(const ButtonPictureAddresses *game);
/* Logos in a text of ours, in the bytes of UTF-8: Visual Studio would turn the characters into its own code page. */
#define BUTTON_PICTURES_DISCORD "~\xC9\x98"
#define BUTTON_PICTURES_GITHUB "~\xCD\x98"
/* A text the game found: in the hint about the task list X is pressed in the atlas, and not while one plays. */
void button_pictures_text(uint32_t number, uint32_t text);
/* In place of the game's functions that measure and draw a character, which run inside. */
void button_pictures_letter(const ButtonPictureAddresses *game, uint32_t original);
/* Whether what START does has a picture now. Where the button is called that, the word is right. */
bool button_pictures_have_start(void);

#endif
