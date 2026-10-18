/*
 * Module 1: fixed-timestep loop and frame-time readout (patched).
 *
 * Patch note: graphx's gfx_SwapDraw() does NOT wait for the screen. The NEXT
 * drawing call waits instead. The first version of this test measured "work"
 * across that wait, so it would have shown a misleading number. Now we call
 * gfx_Wait() explicitly and start the draw timer after it.
 *
 *   FRAME = time between two loop starts (includes waiting for the screen)
 *   DRAW  = time spent drawing, after the wait (the real rendering cost)
 */
#include <graphx.h>
#include <keypadc.h>
#include <sys/timers.h>
#include <stdbool.h>
#include <stdint.h>
#include "tests.h"

#define SCREEN_W          320
#define SCREEN_H          240

#define TICKS_PER_SEC     32768UL
#define LOGIC_HZ          60UL
#define MAX_STEPS         4
#define MAX_DELTA         (TICKS_PER_SEC / 4UL)
#define SLOW_WAIT_TICKS   819UL      /* ~25 ms */

#define BLOCK_SIZE        16
#define PLAYER_SPEED      2
#define BOUNCER_SPEED     2

#define COL_BLACK         0
#define COL_WHITE         255
#define COL_TEXT_KEY      254

static int16_t player_x, player_y, bounce_x, bounce_y, bounce_vx;

static void update(int8_t dx, int8_t dy)
{
    player_x += dx * PLAYER_SPEED;
    player_y += dy * PLAYER_SPEED;
    if (player_x < 0) player_x = 0;
    if (player_y < 0) player_y = 0;
    if (player_x > SCREEN_W - BLOCK_SIZE) player_x = SCREEN_W - BLOCK_SIZE;
    if (player_y > SCREEN_H - BLOCK_SIZE) player_y = SCREEN_H - BLOCK_SIZE;

    bounce_x += bounce_vx;
    if (bounce_x <= 0) {
        bounce_x = 0;
        bounce_vx = BOUNCER_SPEED;
    } else if (bounce_x >= SCREEN_W - BLOCK_SIZE) {
        bounce_x = SCREEN_W - BLOCK_SIZE;
        bounce_vx = -BOUNCER_SPEED;
    }
}

static uint32_t ticks_to_tenths_ms(uint32_t ticks)
{
    uint32_t t = (ticks * 625UL) / 2048UL;   /* ticks * 10000 / 32768 */
    return t > 9999UL ? 9999UL : t;
}

static void print_tenths(uint32_t tenths)
{
    gfx_PrintUInt((unsigned int)(tenths / 10UL), 1);
    gfx_PrintChar('.');
    gfx_PrintUInt((unsigned int)(tenths % 10UL), 1);
}

void run_timing_test(void)
{
    uint32_t last, now, frame_ticks, delta, t_draw0;
    uint32_t acc = 0;
    uint32_t fps_t0;
    uint32_t frames = 0, logic_steps = 0;
    unsigned int fps = 0, lps = 0;
    uint32_t shown_frame = 0, shown_draw = 0;
    unsigned int steps = 0;
    bool slow = false, prev_2nd = false;

    player_x = (SCREEN_W - BLOCK_SIZE) / 2;
    player_y = 100;
    bounce_x = 0;
    bounce_y = 160;
    bounce_vx = BOUNCER_SPEED;

    gfx_Begin();
    gfx_SetDrawBuffer();
    gfx_SetTextFGColor(COL_WHITE);
    gfx_SetTextBGColor(COL_BLACK);
    gfx_SetTextTransparentColor(COL_TEXT_KEY);

    timer_Set(2, 0);
    timer_Enable(2, TIMER_32K, TIMER_NOINT, TIMER_UP);
    last = fps_t0 = timer_Get(2);

    for (;;) {
        int8_t dx, dy;
        bool k2;

        kb_Scan();
        if (kb_Data[6] & kb_Clear) break;
        dx = (int8_t)(((kb_Data[7] & kb_Right) ? 1 : 0) - ((kb_Data[7] & kb_Left) ? 1 : 0));
        dy = (int8_t)(((kb_Data[7] & kb_Down)  ? 1 : 0) - ((kb_Data[7] & kb_Up)   ? 1 : 0));
        k2 = (kb_Data[1] & kb_2nd) != 0;
        if (k2 && !prev_2nd) slow = !slow;
        prev_2nd = k2;

        /* ---- fixed timestep: logic runs while the screen finishes the last frame ---- */
        now = timer_Get(2);
        frame_ticks = now - last;
        last = now;
        delta = frame_ticks > MAX_DELTA ? MAX_DELTA : frame_ticks;
        acc += delta * LOGIC_HZ;
        steps = 0;
        while (acc >= TICKS_PER_SEC && steps < MAX_STEPS) {
            update(dx, dy);
            acc -= TICKS_PER_SEC;
            steps++;
        }
        if (acc >= TICKS_PER_SEC) acc = 0;
        logic_steps += steps;
        shown_frame = frame_ticks;

        /* ---- wait for the previous swap, then time the drawing ---- */
        gfx_Wait();
        t_draw0 = timer_Get(2);

        gfx_FillScreen(COL_BLACK);
        gfx_SetColor(COL_WHITE);
        gfx_FillRectangle_NoClip(player_x, player_y, BLOCK_SIZE, BLOCK_SIZE);
        gfx_Rectangle_NoClip(bounce_x, bounce_y, BLOCK_SIZE, BLOCK_SIZE);

        gfx_PrintStringXY("FPS ", 4, 4);
        gfx_PrintUInt(fps, 2);
        gfx_PrintString("  LOGIC ");
        gfx_PrintUInt(lps, 2);
        gfx_PrintStringXY("FRAME ", 4, 14);
        print_tenths(ticks_to_tenths_ms(shown_frame));
        gfx_PrintString(" MS");
        gfx_PrintStringXY("DRAW  ", 4, 24);
        print_tenths(ticks_to_tenths_ms(shown_draw));
        gfx_PrintString(" MS");
        gfx_PrintStringXY("STEPS ", 4, 34);
        gfx_PrintUInt(steps, 1);
        gfx_PrintStringXY(slow ? "SLOW MODE: ON" : "SLOW MODE: OFF", 4, 44);
        gfx_PrintStringXY("ARROWS MOVE  2ND SLOW  CLEAR EXIT", 4, SCREEN_H - 12);

        if (slow) {
            uint32_t t0 = timer_Get(2);
            while (timer_Get(2) - t0 < SLOW_WAIT_TICKS) { }
        }

        shown_draw = timer_Get(2) - t_draw0;
        gfx_SwapDraw();

        frames++;
        if (timer_Get(2) - fps_t0 >= TICKS_PER_SEC) {
            fps = (unsigned int)frames;
            lps = (unsigned int)logic_steps;
            frames = 0;
            logic_steps = 0;
            fps_t0 += TICKS_PER_SEC;
        }
    }

    timer_Disable(2);
    gfx_End();
}
