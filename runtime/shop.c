#include "shop.h"

#include <math.h>
#include <stdlib.h>

#include "controls.h"
#include "recomp_types.h"
#include "wide_pages.h"

/* docs/game-notes/menus.md#the-shop */
enum {
    PAGE = 0x314, STATE = 0x2D8, STANDS = 4,
    WARES = 0x330, COUNT = 0x334, CHOSEN = 0x338, WAITS = 0x340, STEP = 0x350, ANGLE = 0x354, ASKS = 0x358,
    WARE_SIZE = 0x2C, WARE_AMOUNT = 0x4,
    NEXT = 0x4, BEFORE = 0x8        /* left and right, which turn the ring: the ware on the other side comes */
};

/* Where the ring is on the screen: its middle, how wide it is, and how far away it is seen from, its radius being 1. */
static const float middle = 320, width = 69, distance = 1.08f;
enum { TOP = 326, HEIGHT = 70, LEFT_END = 133, RIGHT_END = 507 };

/* The place of the ware that is so many further round the ring. */
static MenuBox ware_box(int further, uint32_t count)
{
    const float turned = (float)further * 6.2831853f / (float)count, size = 1 / (distance - cosf(turned));
    const float x = middle + width * sinf(turned) * size, half = fmaxf(3.6f * size, 9);
    const int left = (int)fmaxf(x - half, wide_pages_at(LEFT_END)), right = (int)fminf(x + half, wide_pages_at(RIGHT_END));

    return (MenuBox){ left, TOP, right - left, HEIGHT };
}

/* The game goes one step for a press. The others are done here as it does them, and the last one is a press. */
static void turn(uint32_t list, int further)
{
    const uint32_t count = MEM32(list + COUNT);
    const int way = further > 0 ? 1 : -1;

    for (int i = 1; i < abs(further); i++) {
        const uint32_t chosen = (int32_t)MEM32(list + CHOSEN) < 0 ? 0 : MEM32(list + CHOSEN);

        MEM32(MEM32(list + WARES) + chosen * WARE_SIZE + WARE_AMOUNT) = 0;
        MEM32(list + CHOSEN) = (chosen + count + (uint32_t)way) % count;
        MEMF(list + ANGLE) = fmodf(MEMF(list + ANGLE) + (float)way * MEMF(list + STEP) + 6.2831853f, 6.2831853f);
    }
    controls_menu_press(way > 0 ? NEXT : BEFORE);
}

void shop_arrow(uint32_t list, bool right)
{
    /* Asked how many it shall be, right is more. */
    controls_menu_press(MEM8(list + ASKS) ? right ? BEFORE : NEXT : right ? NEXT : BEFORE);
}

void shop_wares(void)
{
    const uint32_t list = g_ecx;
    const int count = (int)MEM32(list + COUNT);

    if (MEM32(list + STATE) != STANDS || !MEM32(list + WARES) || count < 1 || MEM8(list + ASKS) || MEM32(list + WAITS))
        return;
    if (menu_pointer_clicks(ware_box(0, (uint32_t)count))) {
        controls_menu_act(MENU_CONFIRM);
        return;
    }
    for (int k = 1; k <= count / 2; k++)
        for (int way = 1; way >= -1; way -= 2)
            if (menu_pointer_clicks(ware_box(way * k, (uint32_t)count))) {
                turn(list, way * k);
                return;
            }
}
