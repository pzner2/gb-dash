/*
 * GB Dash CE - launcher
 *   [2nd]   : Module 1 timing test
 *   [enter] : Module 2 shim demo
 *   [clear] : quit
 * Each test ends the program when you press [clear].
 *
 * Fix (after the first calculator test): the keypad is now only read while
 * graphx is active. The old version waited for the key release AFTER
 * gfx_End(), which is when the crash happened. The diagnostic build showed
 * that reading keys, gfx_End/gfx_Begin and returning all work on their own.
 */
#include <graphx.h>
#include <keypadc.h>
#include <sys/timers.h>
#include <stdbool.h>
#include <stdint.h>
#include "tests.h"

static bool any_key(void)
{
    kb_Scan();
    return (kb_Data[1] | kb_Data[2] | kb_Data[3] | kb_Data[4] |
            kb_Data[5] | kb_Data[6] | kb_Data[7]) != 0;
}

/* pause of exactly 1 second, using hardware timer 2 (32768 ticks per second) */
static void short_pause(void)
{
    uint32_t t0;
    timer_Set(2, 0);
    timer_Enable(2, TIMER_32K, TIMER_NOINT, TIMER_UP);
    t0 = timer_Get(2);
    while ((uint32_t)(timer_Get(2) - t0) < 32768UL) { }
    timer_Disable(2);
}

int main(void)
{
    int choice = 0;

    gfx_Begin();
    gfx_SetTextFGColor(255);
    gfx_SetTextBGColor(0);
    gfx_SetTextTransparentColor(254);
    gfx_FillScreen(0);
    gfx_PrintStringXY("GB DASH CE", 4, 4);
    gfx_PrintStringXY("2ND   : MODULE 1  TIMING TEST", 4, 24);
    gfx_PrintStringXY("ENTER : MODULE 2  SHIM DEMO", 4, 36);
    gfx_PrintStringXY("CLEAR : QUIT", 4, 48);

    while (any_key()) { }                       /* launch key released */
    while (!choice) {
        kb_Scan();
        if (kb_Data[6] & kb_Clear) break;       /* choice stays 0 = quit */
        if (kb_Data[1] & kb_2nd) choice = 1;
        else if (kb_Data[6] & kb_Enter) choice = 2;
    }

    /* Wait for the key to be released while graphx is still active. */
    while (any_key()) { }

    gfx_PrintStringXY(choice ? "LAUNCHING..." : "QUITTING...", 4, 70);
    short_pause();
    gfx_End();

    if (choice == 1) run_timing_test();
    else if (choice == 2) run_shim_demo();
    return 0;
}
