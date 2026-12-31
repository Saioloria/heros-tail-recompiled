#include "gems.h"

#include "recomp_types.h"
#include "settings.h"

/* docs/game-notes/program.md#gems */
enum { REACH = 0x258C, REACH_IN_FLIGHT = 0x2590 };

void gems_reach(void)
{
    /* Farther away the game has none ready. */
    const float all = 60;

    if (!setting(SETTING_COLLECT_GEMS))
        return;
    MEMF(g_ecx + REACH) = all;
    MEMF(g_ecx + REACH_IN_FLIGHT) = all;
}
