#ifndef HEROS_TAIL_STYLES_H
#define HEROS_TAIL_STYLES_H

/* How the picture looks. How sharp it is, is a matter of the profile (profiles.h). */
typedef enum {
    STYLE_ORIGINAL,
    STYLE_AWAKENED,             /* all parts */
    STYLE_CUSTOM,               /* the player's own mix */
    STYLES
} Style;

/* In the order of SETTING_STYLE_LIGHT and those after it. */
typedef enum { PART_LIGHT, PART_SHADOWS, PART_WATER, PART_GRASS, STYLE_PARTS } StylePart;
typedef enum { PART_OFF, PART_LOW, PART_HIGH } PartLevel;

/* What is drawn of a part now. */
PartLevel style_part(StylePart part);
/* The player's own mix is kept while another style is in use. The first time it begins as a copy of that. */
void style_choose(Style style);
/* Goes over to the player's own mix, which becomes a copy of the style in use with this one change. */
void style_choose_part(StylePart part, PartLevel level);
/* HT_STYLE=50000:2:0:0:2,53000:... has these levels of light, shadows, water and grass after so many ms, for this run only. */
void styles_script(void);
/* To the next one, leaving out a mix nobody has made, and says which it is. */
Style style_next(void);

#endif
