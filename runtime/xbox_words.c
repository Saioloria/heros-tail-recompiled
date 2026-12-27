#include "xbox_words.h"

#include <SDL3/SDL_stdinc.h>
#include <xbox/xboxrecomp.h>

#include "menu_texts.h"
#include "recomp_types.h"

enum { LENGTH = 512 };

static const struct { uint32_t number; MenuText sentence; } known[] = {
    { 0x22020006, T_NO_FREE_BLOCKS },
    { 0x22020007, T_KEEP_OPEN },
    { 0x280005EE, T_KEEP_OPEN_FOR_ICON },
    { 0x28000897, T_CHARACTER_STAYS }
};

/* A new line is written as a backslash and an n. */
static bool line_begins(uint32_t text, int at)
{
    return at >= 2 && MEM16(text + 2 * (uint32_t)(at - 2)) == '\\' && MEM16(text + 2 * (uint32_t)(at - 1)) == 'n';
}

/* The sentence that names it, from its first letter to behind its full stop. */
static bool find(uint32_t text, int *from, int *to)
{
    static const char word[] = "Xbox";

    for (int i = 0; i < LENGTH && MEM16(text + 2 * (uint32_t)i); i++) {
        int k = 0;

        while (word[k] && MEM16(text + 2 * (uint32_t)(i + k)) == (uint16_t)word[k])
            k++;
        if (word[k])
            continue;
        for (*from = i; *from && !line_begins(text, *from) && MEM16(text + 2 * (uint32_t)(*from - 1)) != '.'; --*from) {}
        while (MEM16(text + 2 * (uint32_t)*from) == ' ')
            ++*from;
        for (*to = i; MEM16(text + 2 * (uint32_t)*to) && MEM16(text + 2 * (uint32_t)*to) != '.'; ++*to) {}
        *to += MEM16(text + 2 * (uint32_t)*to) == '.';
        return true;
    }
    return false;
}

uint32_t xbox_words_text(uint32_t number, uint32_t text, Language language)
{
    static uint32_t ours;
    const char *sentence;
    uint32_t place;
    size_t which = 0;
    int from, to, length = 0;

    while (which < SDL_arraysize(known) && known[which].number != number)
        which++;
    if (which == SDL_arraysize(known) || !text || !find(text, &from, &to)
        || (!ours && !(ours = xbox_HeapAlloc(SDL_arraysize(known) * LENGTH * 2, 16))))
        return text;
    place = ours + (uint32_t)which * LENGTH * 2;
    sentence = menu_text(known[which].sentence, language);
    for (; length < from; length++)
        MEM16(place + 2 * (uint32_t)length) = MEM16(text + 2 * (uint32_t)length);
    for (uint32_t character; length < LENGTH - 1 && (character = SDL_StepUTF8(&sentence, NULL)); length++)
        MEM16(place + 2 * (uint32_t)length) = (uint16_t)character;
    for (; length < LENGTH - 1 && MEM16(text + 2 * (uint32_t)to); length++, to++)
        MEM16(place + 2 * (uint32_t)length) = MEM16(text + 2 * (uint32_t)to);
    MEM16(place + 2 * (uint32_t)length) = 0;
    return place;
}
