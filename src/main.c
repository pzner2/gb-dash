/*
 * GB Dash CE - launcher
 *   [2nd]   : Module 1 timing test
 *   [enter] : Module 2 shim demo
 *   [clear] : quit
 * Each test ends the program when you press [clear].
 */
#include <graphx.h>
#include <keypadc.h>
#include <stdbool.h>
#include "tests.h"

static bool any_key(void)
{
    kb_Scan();
    return (kb_Data[1] | kb_Data[2] | kb_Data[3] | kb_Data[4] |
            kb_Data[5] | kb_Data[6] | kb_Data[7]) != 0;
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

    while (any_key()) { }                       /* wait for release first */
    while (!choice) {
        kb_Scan();
        if (kb_Data[6] & kb_Clear) break;
        if (kb_Data[1] & kb_2nd) choice = 1;
        else if (kb_Data[6] & kb_Enter) choice = 2;
    }
    gfx_End();

    while (any_key()) { }
    if (choice == 1) run_timing_test();
    else if (choice == 2) run_shim_demo();
    return 0;
}
