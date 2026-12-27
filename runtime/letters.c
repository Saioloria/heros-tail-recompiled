#define STB_TRUETYPE_IMPLEMENTATION
#include "letters.h"

#include <stdbool.h>

#include "launcher/art.h"

const stbtt_fontinfo *letters_font(void)
{
    static stbtt_fontinfo font;
    static bool read;
    size_t size;
    const unsigned char *file = read ? NULL : art_file(ART_MENU_TTF, &size);

    if (file)
        read = stbtt_InitFont(&font, file, stbtt_GetFontOffsetForIndex(file, 0));
    return read ? &font : NULL;
}
