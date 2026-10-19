/*
 * Module 2 demo: exercises the GBDK shim with made-up tiles (no GB Dash art).
 *
 *   arrows left/right : scroll speed   2nd : jump (A)   alpha : window on/off (B)
 *   enter : 40-sprite stress test (START)               clear : quit
 *
 * What to look for:
 *   - three scrolling bands (top+ground, middle) = LCD interrupt (add_LCD/LYC)
 *   - a cube made of four 8x8 sprites that jumps
 *   - four copies of one tile with flip X / flip Y / both / none
 *   - two dots near the middle: the left one hides behind the pillars
 *     (S_PRIORITY), the lower one is always drawn over them
 *   - the sky changes colour smoothly (palette writes every frame)
 *   - the window (alpha): right-hand panel, drawn with tile 130, which lives
 *     in sprite memory (BG/sprite tile sharing, as GB Dash relies on)
 *   - top border: RENDER = draw time, FPS = frames drawn per second,
 *     CALLS = game logic frames per second (should stay 60), SKIP = dropped
 */
#include <graphx.h>
#include <stdint.h>
#include <stdbool.h>
#include "gb_shim.h"
#include "tests.h"

/* ---- tile art: ROW(p0..p7), each pixel is a colour 0-3 ---- */
#define DLO(a,b,c,d,e,f,g,h) ((uint8_t)((((a)&1)<<7)|(((b)&1)<<6)|(((c)&1)<<5)|(((d)&1)<<4)| \
                                         (((e)&1)<<3)|(((f)&1)<<2)|(((g)&1)<<1)|((h)&1)))
#define DHI(a,b,c,d,e,f,g,h) ((uint8_t)(((((a)>>1)&1)<<7)|((((b)>>1)&1)<<6)|((((c)>>1)&1)<<5)|((((d)>>1)&1)<<4)| \
                                         ((((e)>>1)&1)<<3)|((((f)>>1)&1)<<2)|((((g)>>1)&1)<<1)|(((h)>>1)&1)))
#define ROW(a,b,c,d,e,f,g,h) DLO(a,b,c,d,e,f,g,h), DHI(a,b,c,d,e,f,g,h)

enum { T_BLANK, T_GROUND_TOP, T_GROUND, T_SPIKE, T_PILLAR, T_CLOUD, T_BLOCK, NUM_BG_TILES };
enum { S_CUBE_TL, S_CUBE_TR, S_CUBE_BL, S_CUBE_BR, S_DOT, S_STAR, NUM_SPR_TILES };
#define ALT_TILE 130          /* BG tile 130 shares memory with sprite tile 130 */

static const uint8_t bg_tiles[NUM_BG_TILES][16] = {
    { ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0),
      ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0) },
    { ROW(3,3,3,3,3,3,3,3), ROW(2,2,2,2,2,2,2,2), ROW(1,1,1,1,1,1,1,1), ROW(1,2,1,1,1,2,1,1),
      ROW(1,1,1,1,1,1,1,1), ROW(1,1,2,1,1,1,2,1), ROW(1,1,1,1,1,1,1,1), ROW(2,1,1,1,2,1,1,1) },
    { ROW(1,2,1,2,1,2,1,2), ROW(2,1,2,1,2,1,2,1), ROW(1,2,1,2,1,2,1,2), ROW(2,1,2,1,2,1,2,1),
      ROW(1,2,1,2,1,2,1,2), ROW(2,1,2,1,2,1,2,1), ROW(1,2,1,2,1,2,1,2), ROW(2,1,2,1,2,1,2,1) },
    { ROW(0,0,0,3,3,0,0,0), ROW(0,0,0,3,3,0,0,0), ROW(0,0,3,3,3,3,0,0), ROW(0,0,3,2,2,3,0,0),
      ROW(0,3,3,2,2,3,3,0), ROW(0,3,2,2,2,2,3,0), ROW(3,3,2,2,2,2,3,3), ROW(3,3,3,3,3,3,3,3) },
    { ROW(3,2,2,2,2,2,2,3), ROW(3,2,2,2,2,2,2,3), ROW(3,2,2,2,2,2,2,3), ROW(3,2,2,2,2,2,2,3),
      ROW(3,2,2,2,2,2,2,3), ROW(3,2,2,2,2,2,2,3), ROW(3,2,2,2,2,2,2,3), ROW(3,2,2,2,2,2,2,3) },
    { ROW(0,0,1,1,1,1,0,0), ROW(0,1,1,1,1,1,1,0), ROW(1,1,1,1,1,1,1,1), ROW(1,1,2,2,2,2,1,1),
      ROW(0,2,2,2,2,2,2,0), ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0), ROW(0,0,0,0,0,0,0,0) },
    { ROW(3,3,3,3,3,3,3,3), ROW(3,1,1,1,1,1,1,3), ROW(3,1,2,2,2,2,1,3), ROW(3,1,2,1,1,2,1,3),
      ROW(3,1,2,1,1,2,1,3), ROW(3,1,2,2,2,2,1,3), ROW(3,1,1,1,1,1,1,3), ROW(3,3,3,3,3,3,3,3) },
};

static const uint8_t spr_tiles[NUM_SPR_TILES][16] = {
    { ROW(3,3,3,3,3,3,3,3), ROW(3,2,2,1,1,1,1,1), ROW(3,2,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1),
      ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1) },
    { ROW(3,3,3,3,3,3,3,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3),
      ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3) },
    { ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1),
      ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1), ROW(3,1,1,1,1,1,1,1), ROW(3,3,3,3,3,3,3,3) },
    { ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3),
      ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(1,1,1,1,1,1,1,3), ROW(3,3,3,3,3,3,3,3) },
    { ROW(0,0,1,1,1,1,0,0), ROW(0,1,2,2,2,2,1,0), ROW(1,2,3,3,3,3,2,1), ROW(1,2,3,3,3,3,2,1),
      ROW(1,2,3,3,3,3,2,1), ROW(1,2,3,3,3,3,2,1), ROW(0,1,2,2,2,2,1,0), ROW(0,0,1,1,1,1,0,0) },
    { ROW(0,0,0,3,3,0,0,0), ROW(0,0,0,3,3,0,0,0), ROW(0,3,3,3,3,3,3,0), ROW(3,3,2,2,2,2,3,3),
      ROW(0,3,3,3,3,3,3,0), ROW(0,0,3,0,0,3,0,0), ROW(0,3,0,0,0,0,3,0), ROW(3,0,0,0,0,0,0,3) },
};

static const uint8_t alt_tile[16] = {
    ROW(3,2,3,2,3,2,3,2), ROW(2,3,2,3,2,3,2,3), ROW(3,2,3,2,3,2,3,2), ROW(2,3,2,3,2,3,2,3),
    ROW(3,2,3,2,3,2,3,2), ROW(2,3,2,3,2,3,2,3), ROW(3,2,3,2,3,2,3,2), ROW(2,3,2,3,2,3,2,3),
};

/* ---- palettes (Game Boy Color 15-bit) ---- */
static const palette_color_t bkg_pals[6][4] = {
    { RGB(9,17,31),  RGB(31,31,31), RGB(20,20,28), RGB(0,0,0)    },   /* 0 sky      */
    { RGB(3,8,3),    RGB(10,26,6),  RGB(6,16,4),   RGB(31,28,6)  },   /* 1 ground   */
    { RGB(9,17,31),  RGB(24,24,24), RGB(31,6,6),   RGB(31,31,31) },   /* 2 spikes   */
    { RGB(4,4,10),   RGB(14,14,31), RGB(8,8,20),   RGB(31,31,31) },   /* 3 window   */
    { RGB(9,17,31),  RGB(12,6,20),  RGB(20,10,28), RGB(26,16,31) },   /* 4 pillars  */
    { RGB(9,17,31),  RGB(31,31,31), RGB(25,27,31), RGB(18,22,31) },   /* 5 clouds   */
};
static const palette_color_t spr_pals[2][4] = {
    { 0, RGB(31,14,2), RGB(31,28,4),  RGB(0,0,0)   },
    { 0, RGB(2,28,31), RGB(31,31,31), RGB(2,6,20)  },
};

/* ---- state ---- */
#define MIDDLE 15             /* same split lines as GB Dash's scroll_intro() */
#define BOTTOM 127
#define CUBE_X 40
#define CUBE_GROUND_Y 120     /* cube top when standing: bottom edge at y = 136 */
#define FIRST_STAR 14
#define NUM_SPRITES 40

static uint8_t off_ground, off_mid;
static uint8_t spd = 2, mid_acc;
static int16_t cube_y, cube_vy;           /* 8.8 fixed point */
static bool on_ground = true, stress = false, win_on = false;
static uint8_t prev_pad, star_x[NUM_SPRITES];
static uint8_t tick;
static uint32_t vbl_count;

static uint32_t sec_t0, last_calls, last_rendered, last_skipped;
static unsigned hud_fps, hud_calls, hud_skip, hud_vbl;
static uint32_t vbl_at_sec;

/* ---- handlers ---- */
static void lcd_scroll(void)
{
    switch (LYC_REG) {
    case 0:      move_bkg(off_ground, 0); LYC_REG = MIDDLE; break;
    case MIDDLE: move_bkg(off_mid, 0);    LYC_REG = BOTTOM; break;
    case BOTTOM: move_bkg(off_ground, 0); LYC_REG = 0;      break;
    default:     LYC_REG = 0;             break;
    }
}

static void vbl_tick(void) { vbl_count++; }

static uint32_t tenths(uint32_t ticks)
{
    uint32_t t = (ticks * 625UL) / 2048UL;
    return t > 9999UL ? 9999UL : t;
}

static void hud(void)
{
    uint32_t t = tenths(gb_stats.render_ticks);
    gfx_PrintStringXY("RENDER ", 4, 4);
    gfx_PrintUInt((unsigned)(t / 10), 1);
    gfx_PrintChar('.');
    gfx_PrintUInt((unsigned)(t % 10), 1);
    gfx_PrintString(" MS");
    gfx_PrintStringXY("FPS ", 4, 14);
    gfx_PrintUInt(hud_fps, 2);
    gfx_PrintString("  CALLS ");
    gfx_PrintUInt(hud_calls, 2);
    gfx_PrintString("  SKIP ");
    gfx_PrintUInt(hud_skip, 2);
    gfx_PrintString("  VBL ");
    gfx_PrintUInt(hud_vbl, 2);
    gfx_PrintStringXY(stress ? "STRESS: 40 SPRITES" : "STRESS: OFF", 4, 24);
    gfx_PrintStringXY(gb_layout_ok ? "BUFFER LAYOUT OK" : "BUFFER LAYOUT BAD", 4, 34);
    gfx_PrintStringXY("LEFT/RIGHT SPEED  2ND JUMP  ALPHA WINDOW", 4, 198);
    gfx_PrintStringXY("ENTER STRESS  CLEAR EXIT", 4, 210);
}

/* ---- scene ---- */
static void put(uint8_t x, uint8_t y, uint8_t tile, uint8_t pal)
{
    set_bkg_tile_xy(x, y, tile);
    set_bkg_attribute_xy(x, y, pal);
}

static void build_scene(void)
{
    uint8_t x, y;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) put(x, y, T_BLANK, 0);
    for (x = 0; x < 32; x++) {
        if (x % 6 == 1) put(x, 0, T_CLOUD, 5);
        if (x % 8 == 3) for (y = 6; y < 16; y++) put(x, y, T_PILLAR, 4);
        if (x % 9 == 5) put(x, 16, T_SPIKE, 2);
    }
    /* ground row: tile numbers, then palettes through VBK_REG like GB Dash does */
    for (x = 0; x < 32; x++) set_bkg_tile_xy(x, 17, T_GROUND_TOP);
    VBK_REG = 1;
    for (x = 0; x < 32; x++) set_bkg_tile_xy(x, 17, 1);
    VBK_REG = 0;

    /* window panel: tile 130 (stored as sprite data) and tile 6 */
    for (y = 0; y < 18; y++)
        for (x = 0; x < 8; x++) {
            set_win_tile_xy(x, y, ((x ^ y) & 1) ? T_BLOCK : ALT_TILE);
            VBK_REG = 1;
            set_win_tile_xy(x, y, 3);
            VBK_REG = 0;
        }
}

static void init_sprites(void)
{
    uint8_t n;
    for (n = 0; n < NUM_SPRITES; n++) { set_sprite_prop(n, 0); move_sprite(n, 0, 0); }

    set_sprite_tile(0, S_CUBE_TL); set_sprite_tile(1, S_CUBE_TR);
    set_sprite_tile(2, S_CUBE_BL); set_sprite_tile(3, S_CUBE_BR);

    /* flip test: same tile, four property combinations, palette 1 */
    set_sprite_tile(8,  S_CUBE_TL); set_sprite_prop(8,  1);
    set_sprite_tile(9,  S_CUBE_TL); set_sprite_prop(9,  1 | S_FLIPX);
    set_sprite_tile(10, S_CUBE_TL); set_sprite_prop(10, 1 | S_FLIPY);
    set_sprite_tile(11, S_CUBE_TL); set_sprite_prop(11, 1 | S_FLIPX | S_FLIPY);
    move_sprite(8,  8 + 120, 16 + 24);
    move_sprite(9,  8 + 132, 16 + 24);
    move_sprite(10, 8 + 144, 16 + 24);
    move_sprite(11, 8 + 156 - 8, 16 + 36);

    /* priority test: left dot hides behind pillars, lower dot does not */
    set_sprite_tile(12, S_DOT); set_sprite_prop(12, S_PRIORITY);
    set_sprite_tile(13, S_DOT); set_sprite_prop(13, 1);
    move_sprite(12, 8 + 96, 16 + 72);
    move_sprite(13, 8 + 96, 16 + 92);

    for (n = FIRST_STAR; n < NUM_SPRITES; n++) {
        set_sprite_tile(n, S_STAR);
        set_sprite_prop(n, 1);
        star_x[n] = (uint8_t)(16 + ((n - FIRST_STAR) % 13) * 11);
    }
}

static void place_cube(void)
{
    uint8_t y = (uint8_t)((cube_y >> 8) + 16);
    move_sprite(0, 8 + CUBE_X,     y);
    move_sprite(1, 8 + CUBE_X + 8, y);
    move_sprite(2, 8 + CUBE_X,     y + 8);
    move_sprite(3, 8 + CUBE_X + 8, y + 8);
}

static void set_stress(bool on)
{
    uint8_t n;
    stress = on;
    for (n = FIRST_STAR; n < NUM_SPRITES; n++) {
        if (on) move_sprite(n, star_x[n], (uint8_t)(16 + 40 + ((n - FIRST_STAR) / 13) * 14));
        else move_sprite(n, 0, 0);
    }
}

static void sky_colour(void)
{
    uint8_t k = (uint8_t)((tick >> 1) & 31);
    palette_color_t c;
    if (k > 15) k = (uint8_t)(31 - k);
    c = RGB(9 + k / 2, 17 - k / 4, 31 - k);
    set_bkg_palette_entry(0, 0, c);
    set_bkg_palette_entry(2, 0, c);
    set_bkg_palette_entry(4, 0, c);
    set_bkg_palette_entry(5, 0, c);
}

void run_shim_demo(void)
{
    gb_init();
    gb_dbg("S1 gb_init returned");

    set_bkg_data(0, NUM_BG_TILES, &bg_tiles[0][0]);
    set_sprite_data(0, NUM_SPR_TILES, &spr_tiles[0][0]);
    set_sprite_data(ALT_TILE, 1, alt_tile);
    set_bkg_palette(0, 6, &bkg_pals[0][0]);
    set_sprite_palette(0, 2, &spr_pals[0][0]);
    gb_dbg("S2 tiles+palettes loaded");

    build_scene();
    gb_dbg("S3 scene built");
    init_sprites();
    gb_dbg("S4 sprites ready");
    move_win(7 + 96, 0);
    cube_y = (int16_t)(CUBE_GROUND_Y << 8);
    place_cube();

    add_VBL(vbl_tick);
    add_LCD(lcd_scroll);
    STAT_REG = 0x40;                  /* LYC interrupt on, like GB Dash's main.c */
    LYC_REG = 0;
    SHOW_BKG; SHOW_SPRITES; DISPLAY_ON;
    gb_overlay_hook = hud;
    sec_t0 = gb_ticks();
    gb_dbg("S5 entering main loop");

    for (;;) {
        uint8_t pad = joypad();
        uint8_t pressed = (uint8_t)(pad & ~prev_pad);
        prev_pad = pad;

        if ((pressed & J_RIGHT) && spd < 6) spd++;
        if ((pressed & J_LEFT) && spd > 0) spd--;
        if ((pressed & J_B)) { win_on = !win_on; if (win_on) SHOW_WIN; else HIDE_WIN; }
        if ((pressed & J_START)) set_stress(!stress);
        if ((pressed & J_A) && on_ground) { cube_vy = -0x0380; on_ground = false; }

        if (!on_ground) {
            cube_vy += 0x0040;
            cube_y += cube_vy;
            if (cube_y >= (int16_t)(CUBE_GROUND_Y << 8)) {
                cube_y = (int16_t)(CUBE_GROUND_Y << 8);
                cube_vy = 0;
                on_ground = true;
            }
        }
        place_cube();

        off_ground = (uint8_t)(off_ground + spd);
        mid_acc = (uint8_t)(mid_acc + spd);
        off_mid = (uint8_t)(off_mid + (mid_acc >> 1));
        mid_acc &= 1;
        move_bkg(off_ground, 0);      /* line 0 uses the current ground offset */

        if (stress) {
            uint8_t n;
            for (n = FIRST_STAR; n < NUM_SPRITES; n++) {
                star_x[n] = (uint8_t)(star_x[n] - 1);
                if (star_x[n] < 9) star_x[n] = 160;
                move_sprite(n, star_x[n], (uint8_t)(16 + 40 + ((n - FIRST_STAR) / 13) * 14));
            }
        }

        tick++;
        sky_colour();
        vsync();
        if (tick == 1) gb_dbg("S6 first vsync returned");

        if (gb_ticks() - sec_t0 >= 32768UL) {
            hud_fps = (unsigned)(gb_stats.rendered - last_rendered);
            hud_calls = (unsigned)(gb_stats.calls - last_calls);
            hud_skip = (unsigned)(gb_stats.skipped - last_skipped);
            hud_vbl = (unsigned)(vbl_count - vbl_at_sec);
            last_rendered = gb_stats.rendered;
            last_calls = gb_stats.calls;
            last_skipped = gb_stats.skipped;
            vbl_at_sec = vbl_count;
            sec_t0 += 32768UL;
        }
    }
}
