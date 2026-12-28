#include "prompt_shape.h"

#include <SDL3/SDL_stdinc.h>

#include "key_art.h"
#include "launcher/art.h"
#include "menu_texts.h"

typedef enum { FONT_KEYS, FONT_XBOX, FONT_PLAYSTATION, FONT_SWITCH, FONT_GAMECUBE, PROMPT_FONTS } PromptFont;

/* The numbers of the characters are in the _map.txt of each font in Kenney's download. */
typedef struct { PromptFont font; int character; uint32_t color; } Prompt;

enum { SQUARE_KEY = 0xE015, WIDE_KEY = 0xE054, PILL = 0xE008 };
static const uint32_t WHITE = 0xFFFFFFFF;

static const stbtt_fontinfo *font_of(PromptFont font)
{
    static const ArtFile files[PROMPT_FONTS] = { ART_KEYBOARD_MOUSE_TTF, ART_XBOX_TTF, ART_PLAYSTATION_TTF, ART_SWITCH_TTF, ART_GAMECUBE_TTF };
    static stbtt_fontinfo fonts[PROMPT_FONTS];
    static bool read[PROMPT_FONTS];
    size_t size;
    const unsigned char *file = read[font] ? NULL : art_file(files[font], &size);

    if (file)
        read[font] = stbtt_InitFont(&fonts[font], file, stbtt_GetFontOffsetForIndex(file, 0));
    return read[font] ? &fonts[font] : NULL;
}

typedef struct { float low[2], high[2]; } Box;

static Box box_of(const stbtt_vertex *lines, int count)
{
    Box box = { { 1e9f, 1e9f }, { -1e9f, -1e9f } };

    for (int i = 0; i < count; i++) {
        const float at[2] = { lines[i].x, lines[i].y };

        for (int k = 0; k < 2; k++) {
            box.low[k] = SDL_min(box.low[k], at[k]);
            box.high[k] = SDL_max(box.high[k], at[k]);
        }
    }
    return box;
}

static bool inside(const Box *box, const Box *other)
{
    return box->low[0] >= other->low[0] && box->low[1] >= other->low[1] && box->high[0] <= other->high[0] && box->high[1] <= other->high[1];
}

/* A solid line of a font runs clockwise, the line of a hole the other way round. */
static bool hole(const stbtt_vertex *lines, int count)
{
    float area = 0;

    for (int i = 0; i < count; i++) {
        const stbtt_vertex *next = &lines[(i + 1) % count];

        area += (float)lines[i].x * next->y - (float)next->x * lines[i].y;
    }
    return area > 0;
}

/* Reads the lines of a character behind those that are there. All are bodies or ink then. */
static int add_character(PromptShape *shape, const stbtt_fontinfo *font, int character)
{
    const int first = shape->loops;
    stbtt_vertex *lines;
    const int count = font ? stbtt_GetCodepointShape(font, character, &lines) : 0;
    Box boxes[PROMPT_LOOPS];
    bool holes[PROMPT_LOOPS];

    for (int begin = 0, end; begin < count; begin = end) {
        const int at = shape->start[shape->loops];

        for (end = begin + 1; end < count && lines[end].type != STBTT_vmove; end++)
            ;
        if (shape->loops == PROMPT_LOOPS || at + end - begin > PROMPT_LINES)
            break;
        SDL_memcpy(&shape->lines[at], &lines[begin], sizeof *lines * (size_t)(end - begin));
        boxes[shape->loops] = box_of(&lines[begin], end - begin);
        holes[shape->loops] = hole(&lines[begin], end - begin);
        shape->start[++shape->loops] = at + end - begin;
    }
    for (int i = first; i < shape->loops; i++) {
        shape->part[i] = holes[i] ? PROMPT_INK : PROMPT_BODY;
        for (int k = first; k < shape->loops; k++)
            if (holes[k] && k != i && inside(&boxes[i], &boxes[k]))
                shape->part[i] = PROMPT_INK;
    }
    if (count)
        stbtt_FreeShape(font, lines);
    return first;
}

/* Leaves only the ink or only the rest of the loops from `first` on. */
static void keep(PromptShape *shape, int first, bool ink)
{
    int to = first;

    for (int i = first; i < shape->loops; i++) {
        const int from = shape->start[i], count = shape->start[i + 1] - from;

        if ((shape->part[i] == PROMPT_INK) != ink)
            continue;
        SDL_memmove(&shape->lines[shape->start[to]], &shape->lines[from], sizeof *shape->lines * (size_t)count);
        shape->part[to] = shape->part[i];
        shape->start[to + 1] = shape->start[to] + count;
        to++;
    }
    shape->loops = to;
}

static void move(PromptShape *shape, int first, float size, float x, float y)
{
    for (int i = shape->start[first]; i < shape->start[shape->loops]; i++) {
        stbtt_vertex *line = &shape->lines[i];

        line->x = (stbtt_vertex_type)SDL_lroundf((float)line->x * size + x);
        line->y = (stbtt_vertex_type)SDL_lroundf((float)line->y * size + y);
        line->cx = (stbtt_vertex_type)SDL_lroundf((float)line->cx * size + x);
        line->cy = (stbtt_vertex_type)SDL_lroundf((float)line->cy * size + y);
    }
}

/* The key a letter or sign is cut out of, 0 for none. */
static int key_with(Uint32 character)
{
    static const char known[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789'*[]<>^:,=!-.+?\";/\\~_";
    static const Uint16 keys[] = {
        0xE015, 0xE036, 0xE046, 0xE056, 0xE05A, 0xE066, 0xE082, 0xE084, 0xE088, 0xE08C, 0xE08E, 0xE090, 0xE092,
        0xE096, 0xE09E, 0xE0A3, 0xE0B3, 0xE0B9, 0xE0BD, 0xE0CF, 0xE0D9, 0xE0DD, 0xE0DF, 0xE0E3, 0xE0E5, 0xE0E7,
        0xE001, 0xE003, 0xE005, 0xE007, 0xE009, 0xE00B, 0xE00D, 0xE00F, 0xE011, 0xE013,
        0xE01B, 0xE034, 0xE044, 0xE03E, 0xE042, 0xE040, 0xE04C, 0xE04E, 0xE050, 0xE060, 0xE064, 0xE094, 0xE0AD, 0xE0AF,
        0xE0B5, 0xE0B7, 0xE0C1, 0xE0C9, 0xE0C7, 0xE0D7, 0xE0DB
    };
    const char *found = character && character < 0x80 ? SDL_strchr(known, SDL_toupper((int)character)) : NULL;

    return found ? keys[found - known] : 0;
}

/* A letter where it is on its key. What Kenney has none of comes from the launcher's font, as high as the others. */
static bool add_letter(PromptShape *shape, Uint32 character)
{
    enum { BASELINE = 287, CAPITAL = 410 };
    const int key = key_with(character);
    const int first = add_character(shape, key ? font_of(FONT_KEYS) : letters_font(), key ? key : (int)character);
    int x0, y0, x1, y1;

    if (key) {
        keep(shape, first, true);
    } else if (letters_font() && stbtt_GetCodepointBox(letters_font(), 'H', &x0, &y0, &x1, &y1)) {
        for (int i = first; i < shape->loops; i++)
            shape->part[i] = PROMPT_INK;
        move(shape, first, (float)CAPITAL / (float)(y1 - y0), 0, BASELINE);
    }
    return shape->loops > first;
}

/* The body of a key or button with another word on it. */
static void write_on(PromptShape *shape, PromptFont font, int body, const char *word)
{
    enum { GAP = 62, SPACE = 170, WIDEST = 780, LETTER_MIDDLE = 492 };
    float pen = 0, size;
    Box around;
    int first;

    keep(shape, add_character(shape, font_of(font), body), false);
    first = shape->loops;
    around = box_of(shape->lines, shape->start[first]);
    while (*word) {
        const Uint32 character = SDL_StepUTF8(&word, NULL);
        const int letter = shape->loops;
        Box box;

        if (character == ' ') {
            pen += SPACE;
            continue;
        }
        if (!add_letter(shape, character))
            continue;
        box = box_of(&shape->lines[shape->start[letter]], shape->start[shape->loops] - shape->start[letter]);
        move(shape, letter, 1, pen - box.low[0], 0);
        pen += box.high[0] - box.low[0] + GAP;
    }
    pen -= GAP;
    size = SDL_min((around.high[1] - around.low[1]) / PROMPT_KEY, WIDEST / SDL_max(pen, 1.0f));
    move(shape, first, size, (around.low[0] + around.high[0]) / 2 - pen / 2 * size, (around.low[1] + around.high[1]) / 2 - LETTER_MIDDLE * size);
}

static void mark_at(PromptShape *shape, int x, int y)
{
    const Box point = { { (float)x, (float)y }, { (float)x, (float)y } };

    for (int i = 0; i < shape->loops; i++) {
        const Box box = box_of(&shape->lines[shape->start[i]], shape->start[i + 1] - shape->start[i]);

        if (shape->part[i] == PROMPT_BODY && inside(&point, &box))
            shape->part[i] = PROMPT_MARK;
    }
}

/* Keys with a sign, and the mouse with a point in the part that is meant. */
static const struct { int code, character, x, y; } keys[] = {
    { SDL_SCANCODE_SPACE, 0xE0CC }, { SDL_SCANCODE_LSHIFT, 0xE0C4 }, { SDL_SCANCODE_RSHIFT, 0xE0C4 },
    { SDL_SCANCODE_RETURN, 0xE0BB }, { SDL_SCANCODE_KP_ENTER, 0xE0BB }, { SDL_SCANCODE_BACKSPACE, 0xE039 },
    { SDL_SCANCODE_UP, 0xE023 }, { SDL_SCANCODE_DOWN, 0xE01D }, { SDL_SCANCODE_LEFT, 0xE01F }, { SDL_SCANCODE_RIGHT, 0xE021 },
    { MOUSE_LEFT, 0xE0EB, 170, 750 }, { MOUSE_RIGHT, 0xE0EF, 560, 750 }, { MOUSE_MIDDLE, 0xE0F1, 368, 640 },
    { MOUSE_WHEEL_UP, 0xE0F5, 368, 640 }, { MOUSE_WHEEL_DOWN, 0xE0F2, 368, 640 },
    { MOUSE_BACK, 0xE0FA, 100, 380 }, { MOUSE_FORWARD, 0xE0FC, 100, 750 }
};

static void key_shape(const ButtonWanted *wanted, PromptShape *shape)
{
    char word[32];

    for (size_t i = 0; i < SDL_arraysize(keys); i++) {
        if (keys[i].code != wanted->code)
            continue;
        add_character(shape, font_of(FONT_KEYS), keys[i].character);
        if (keys[i].x)
            mark_at(shape, keys[i].x, keys[i].y);
        return;
    }
    key_art_word(wanted->code, wanted->german, wanted->key_name, word, sizeof word);
    write_on(shape, FONT_KEYS, SDL_utf8strlen(word) > 1 ? WIDE_KEY : SQUARE_KEY, word);
}

#define AT(button) SDL_GAMEPAD_BUTTON_##button + 1

static const Prompt pads[BUTTON_KINDS][PAD_CODES] = {
    /* Black and white have nothing on them. */
    [BUTTONS_XBOX] = {
        [AT(SOUTH)] = { FONT_XBOX, 0xE00C, 0xFF7DB700 }, [AT(EAST)] = { FONT_XBOX, 0xE00E, 0xFFEF4E29 },
        [AT(WEST)] = { FONT_XBOX, 0xE010, 0xFF009FEB }, [AT(NORTH)] = { FONT_XBOX, 0xE012, 0xFFFEB504 },
        [PAD_LEFT_TRIGGER] = { FONT_GAMECUBE, 0xE045 }, [PAD_RIGHT_TRIGGER] = { FONT_GAMECUBE, 0xE047 },
        [AT(LEFT_SHOULDER)] = { FONT_XBOX, 0xE004, 0xFF4A4A54 }, [AT(RIGHT_SHOULDER)] = { FONT_XBOX, 0xE004 },
        [AT(BACK)] = { FONT_XBOX, 0xE008 }, [AT(START)] = { FONT_XBOX, 0xE018 }
    },
    [BUTTONS_XBOX_TODAY] = {
        [AT(SOUTH)] = { FONT_XBOX, 0xE00C, 0xFF7DB700 }, [AT(EAST)] = { FONT_XBOX, 0xE00E, 0xFFEF4E29 },
        [AT(WEST)] = { FONT_XBOX, 0xE010, 0xFF009FEB }, [AT(NORTH)] = { FONT_XBOX, 0xE012, 0xFFFEB504 },
        [AT(LEFT_SHOULDER)] = { FONT_XBOX, 0xE043 }, [AT(RIGHT_SHOULDER)] = { FONT_XBOX, 0xE049 },
        [PAD_LEFT_TRIGGER] = { FONT_XBOX, 0xE047 }, [PAD_RIGHT_TRIGGER] = { FONT_XBOX, 0xE04D },
        [AT(BACK)] = { FONT_XBOX, 0xE01C }, [AT(START)] = { FONT_XBOX, 0xE014 }
    },
    [BUTTONS_XBOX_360] = {
        [AT(SOUTH)] = { FONT_XBOX, 0xE00C, 0xFF7DB700 }, [AT(EAST)] = { FONT_XBOX, 0xE00E, 0xFFEF4E29 },
        [AT(WEST)] = { FONT_XBOX, 0xE010, 0xFF009FEB }, [AT(NORTH)] = { FONT_XBOX, 0xE012, 0xFFFEB504 },
        [AT(LEFT_SHOULDER)] = { FONT_XBOX, 0xE043 }, [AT(RIGHT_SHOULDER)] = { FONT_XBOX, 0xE049 },
        [PAD_LEFT_TRIGGER] = { FONT_XBOX, 0xE047 }, [PAD_RIGHT_TRIGGER] = { FONT_XBOX, 0xE04D },
        [AT(BACK)] = { FONT_XBOX, 0xE008 }, [AT(START)] = { FONT_XBOX, 0xE018 }
    },
    /* The small signs of Select, Share, Create and Options cannot be read in a line of text: they are written out. */
#define PLAYSTATION { \
        [AT(SOUTH)] = { FONT_PLAYSTATION, 0xE045, 0xFF7C66E8 }, [AT(EAST)] = { FONT_PLAYSTATION, 0xE043, 0xFFFF6666 }, \
        [AT(WEST)] = { FONT_PLAYSTATION, 0xE047, 0xFFFF69F8 }, [AT(NORTH)] = { FONT_PLAYSTATION, 0xE049, 0xFF40E2A0 }, \
        [AT(LEFT_SHOULDER)] = { FONT_PLAYSTATION, 0xE079 }, [AT(RIGHT_SHOULDER)] = { FONT_PLAYSTATION, 0xE081 }, \
        [PAD_LEFT_TRIGGER] = { FONT_PLAYSTATION, 0xE07D }, [PAD_RIGHT_TRIGGER] = { FONT_PLAYSTATION, 0xE085 }, \
        [AT(LEFT_STICK)] = { FONT_PLAYSTATION, 0xE04D }, [AT(RIGHT_STICK)] = { FONT_PLAYSTATION, 0xE04F } }
    [BUTTONS_PLAYSTATION] = PLAYSTATION,
    [BUTTONS_PLAYSTATION_4] = PLAYSTATION,
    [BUTTONS_PLAYSTATION_5] = PLAYSTATION,
    [BUTTONS_SWITCH] = {
        [AT(SOUTH)] = { FONT_SWITCH, 0xE006 }, [AT(EAST)] = { FONT_SWITCH, 0xE004 },
        [AT(WEST)] = { FONT_SWITCH, 0xE01A }, [AT(NORTH)] = { FONT_SWITCH, 0xE018 },
        [AT(LEFT_SHOULDER)] = { FONT_SWITCH, 0xE00A }, [AT(RIGHT_SHOULDER)] = { FONT_SWITCH, 0xE010 },
        [PAD_LEFT_TRIGGER] = { FONT_SWITCH, 0xE01C }, [PAD_RIGHT_TRIGGER] = { FONT_SWITCH, 0xE01E },
        [AT(BACK)] = { FONT_SWITCH, 0xE00C }, [AT(START)] = { FONT_SWITCH, 0xE00E }
    },
    /* In the places the disc's pictures have. */
    [BUTTONS_GAMECUBE] = {
        [AT(SOUTH)] = { FONT_GAMECUBE, 0xE004, 0xFF12DE7E }, [AT(EAST)] = { FONT_GAMECUBE, 0xE00C },
        [AT(WEST)] = { FONT_GAMECUBE, 0xE006, 0xFFE73246 }, [AT(NORTH)] = { FONT_GAMECUBE, 0xE010 },
        [PAD_LEFT_TRIGGER] = { FONT_GAMECUBE, 0xE045 }, [PAD_RIGHT_TRIGGER] = { FONT_GAMECUBE, 0xE047 },
        [AT(RIGHT_SHOULDER)] = { FONT_GAMECUBE, 0xE012 }
    }
};

static void pad_shape(const ButtonWanted *wanted, PromptShape *shape)
{
    /* Up, down, left, right, and a point in the arm. */
    static const struct { int cross, playstation, x, y; } arms[4] = {
        { 0xE035, 0xE060, 512, 830 }, { 0xE024, 0xE057, 512, 150 }, { 0xE028, 0xE05B, 170, 490 }, { 0xE02B, 0xE05E, 850, 490 }
    };
    const bool playstation = pads[wanted->kind][AT(SOUTH)].font == FONT_PLAYSTATION;
    const int button = wanted->code - 1;
    const Prompt *prompt = &pads[wanted->kind][wanted->code];
    char word[32];

    if (prompt->character) {
        const int first = add_character(shape, font_of(prompt->font), prompt->character);

        if (wanted->kind == BUTTONS_XBOX && (button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))
            keep(shape, first, false);
        shape->color = prompt->color ? prompt->color : WHITE;
    } else if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
        const int arm = button - SDL_GAMEPAD_BUTTON_DPAD_UP;

        add_character(shape, font_of(playstation ? FONT_PLAYSTATION : FONT_XBOX), playstation ? arms[arm].playstation : arms[arm].cross);
        mark_at(shape, arms[arm].x, arms[arm].y);
    } else if (button == SDL_GAMEPAD_BUTTON_LEFT_STICK || button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
        add_character(shape, font_of(FONT_XBOX), button == SDL_GAMEPAD_BUTTON_LEFT_STICK ? 0xE045 : 0xE04B);
    } else {
        menu_pad_text(wanted->code, wanted->kind, LANGUAGE_ENGLISH, word, sizeof word);
        write_on(shape, FONT_XBOX, PILL, word);
    }
}

bool prompt_shape(const ButtonWanted *wanted, PromptShape *shape)
{
    shape->loops = shape->start[0] = shape->bodies = 0;
    shape->color = WHITE;
    if (wanted->kind == BUTTONS_KEYS)
        key_shape(wanted, shape);
    else if (wanted->code > PAD_USUAL && wanted->code < PAD_CODES)
        pad_shape(wanted, shape);
    for (int i = 0; i < shape->loops; i++) {
        const Box box = box_of(&shape->lines[shape->start[i]], shape->start[i + 1] - shape->start[i]);

        if (shape->part[i] == PROMPT_INK)
            continue;
        for (int k = 0; k < 2; k++) {
            shape->low[k] = shape->bodies ? SDL_min(shape->low[k], box.low[k]) : box.low[k];
            shape->high[k] = shape->bodies ? SDL_max(shape->high[k], box.high[k]) : box.high[k];
        }
        shape->bodies++;
    }
    return shape->bodies > 0;
}
