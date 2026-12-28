#ifndef HEROS_TAIL_BUTTON_SHAPE_H
#define HEROS_TAIL_BUTTON_SHAPE_H

/* What floats over whoever can be talked to: the button or key that does it, as large as the disc's own three. */

#include <stddef.h>

#include "gamepads.h"
#include "model_shape.h"

/* Those the disc has. */
typedef enum { DISC_NOTHING, DISC_Y, DISC_TRIANGLE, DISC_B } DiscButton;

typedef struct {
    ButtonKind kind;
    int code;                   /* of keys.h, or of pads.h for a controller */
    bool german;
    void (*key_name)(int code, char *name, size_t size);
    bool classic;               /* as on the disc, not as Kenney drew it */
} ButtonWanted;

/* Fills `shape` in, unless the disc has it. */
DiscButton button_shape(const ButtonWanted *wanted, Shape *shape);

#endif
