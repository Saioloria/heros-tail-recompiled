#include "start_word.h"

#include <SDL3/SDL_stdinc.h>
#include <xbox/xboxrecomp.h>

#include "recomp_types.h"

enum { TEXTS = 12, LENGTH = 128 };

static const char word[] = "START";
/* As the game says them, and in memory that it can read as they are shown. */
static struct { uint32_t number; uint16_t said[LENGTH]; } known[TEXTS];
static uint32_t shown;
static int count;
static bool pictured;

/* Where the word begins, -1 for none. The text about a controller that is gone means the real button. */
static int find(uint32_t text)
{
    int at = -1;

    for (int i = 0; MEM16(text + 2 * (uint32_t)i); i++) {
        int k = 0;

        if (MEM16(text + 2 * (uint32_t)i) == '%' || i == LENGTH - 1)
            return -1;
        while (word[k] && MEM16(text + 2 * (uint32_t)(i + k)) == (uint16_t)word[k])
            k++;
        if (!word[k])
            at = i;
    }
    return at;
}

static void show(int place)
{
    const uint16_t *said = known[place].said;
    uint32_t to = shown + (uint32_t)place * LENGTH * 2;
    int i = 0;

    while (said[i]) {
        int k = 0;

        while (pictured && word[k] && said[i + k] == (uint16_t)word[k])
            k++;
        if (!pictured || word[k]) {
            MEM16(to) = said[i++];
            to += 2;
            continue;
        }
        i += k;
        MEM16(to) = '~';
        MEM16(to + 2) = START_LETTER;
        to += 4;
        /* "START (inicio)" explains the word. */
        if (said[i] == ' ' && said[i + 1] == '(') {
            while (said[i] && said[i] != ')')
                i++;
            i += said[i] == ')';
        }
    }
    MEM16(to) = 0;
}

uint32_t start_word_text(uint32_t number, uint32_t text)
{
    int place = 0;
    bool changed = false;

    if (!text || find(text) < 0)
        return text;
    while (place < count && known[place].number != number)
        place++;
    if (place == TEXTS || (!shown && !(shown = xbox_HeapAlloc(TEXTS * LENGTH * 2, 16))))
        return text;
    if (place == count) {
        known[count++].number = number;
        changed = true;
    }
    for (int i = 0; i < LENGTH; i++) {
        const uint16_t character = MEM16(text + 2 * (uint32_t)i);

        /* The same number is another text in another language. */
        changed = changed || known[place].said[i] != character;
        known[place].said[i] = character;
        if (!character)
            break;
    }
    if (changed)
        show(place);
    return shown + (uint32_t)place * LENGTH * 2;
}

void start_word_choose(bool picture)
{
    if (picture == pictured)
        return;
    pictured = picture;
    for (int i = 0; i < count; i++)
        show(i);
}
