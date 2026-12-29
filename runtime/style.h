#ifndef HEROS_TAIL_STYLE_H
#define HEROS_TAIL_STYLE_H

/* The look of the game: as on the disc, Awakened with every part of style_parts.h at its strongest, or the player's own
 * mix of them, which is kept while another one is in use. */

#include <stdint.h>

#include "settings.h"
#include "skip.h"

typedef enum { STYLE_ORIGINAL, STYLE_AWAKENED, STYLE_CUSTOM, STYLES } Style;
typedef enum { PART_OFF, PART_LOW, PART_HIGH } PartStrength;

/* Whether this is the setting of a part. */
bool style_is_part(int id);
/* How strong a part is in the style in use. */
PartStrength style_part(SettingId part);
/* Makes the look in use the player's own, with this part changed. */
void style_change_part(SettingId part, PartStrength strength);
/* Its name, a MenuText. */
int style_text(Style style);
/* F10: the next style. The player's own only counts once it differs from Awakened. */
void style_next(void);
/* Shows its name for a moment, after the interface was drawn by this painter. */
void style_paint(const SkipAddresses *game, uint32_t painter);

#endif
