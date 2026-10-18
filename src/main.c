/*
 * GB Dash CE - DIAGNOSTIC main.c (temporary, replaces src/main.c)
 *
 * Goal: find out exactly which step crashes the calculator. Each step prints
 * one line on screen. The LAST line you see before the crash tells us where.
 * Nothing here uses the shim or the tests.
 */
#include <graphx.h>
#include <keypadc.h>
#include <stdint.h>

/* crude pause, roughly 1-2 seconds; no timers involved on purpose */
static void wait_a_bit(void)
{
    volatile uint32_t i;
    for (i = 0; i < 2500000UL; i++) { }
}

static int any_key_down(void)
{
    return (kb_Data[1] | kb_Data[2] | kb_Data[3] | kb_Data[4] |
            kb_Data[5] | kb_Data[6] | kb_Data[7]) != 0;
}

static void text_setup(void)
{
    gfx_SetTextFGColor(255);
    gfx_SetTextBGColor(0);
    gfx_SetTextTransparentColor(254);
    gfx_FillScreen(0);
}

int main(void)
{
    uint8_t i;

    gfx_Begin();
    text_setup();
    gfx_PrintStringXY("A: gfx_Begin OK", 4, 4);
    wait_a_bit();

    gfx_PrintStringXY("B: kb_Scan x100 ...", 4, 16);
    for (i = 0; i < 100; i++) kb_Scan();
    gfx_PrintStringXY("B: kb_Scan OK", 4, 28);
    wait_a_bit();

    gfx_PrintStringXY("C: PRESS ANY KEY NOW", 4, 40);
    do { kb_Scan(); } while (!any_key_down());
    gfx_PrintStringXY("C: key seen. group1=", 4, 52);
    gfx_PrintUInt(kb_Data[1], 3);
    gfx_PrintString(" group6=");
    gfx_PrintUInt(kb_Data[6], 3);
    wait_a_bit();

    gfx_PrintStringXY("D: release all keys ...", 4, 64);
    do { kb_Scan(); } while (any_key_down());
    gfx_PrintStringXY("D: keys released OK", 4, 76);
    wait_a_bit();

    gfx_PrintStringXY("E: next: gfx_End then gfx_Begin", 4, 88);
    wait_a_bit();
    gfx_End();
    gfx_Begin();
    text_setup();
    gfx_PrintStringXY("F: gfx_End + gfx_Begin OK", 4, 4);
    wait_a_bit();

    gfx_PrintStringXY("G: next: gfx_End and return", 4, 16);
    wait_a_bit();
    gfx_End();
    return 0;
}
