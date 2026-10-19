/*
 * gb_shim.h - GBDK-2020 look-alike layer for the TI-84 Plus CE (Module 2)
 *
 * Goal: GB Dash's game code keeps calling set_bkg_tiles(), move_sprite(),
 * vsync() and friends. This layer keeps a software copy of the Game Boy
 * Color's video memory (tiles, two tile maps + attribute maps, 40 sprites,
 * palettes, scroll registers) and draws it with graphx at 160x144, 1:1,
 * centered on the 320x240 screen.
 *
 * Emulated on purpose:
 *   - BG tile numbers 128-255 share memory with sprite tiles 128-255
 *     (GB Dash relies on this: COL_SEL_START = 211).
 *   - VBK_REG = 1 redirects map writes to the attribute map (palette/flip).
 *   - The LCD interrupt (add_LCD + LYC_REG): the handler runs after line
 *     LYC has been drawn, so its scroll change applies from line LYC + 1.
 *   - Window layer (move_win / SHOW_WIN), sprite flips, sprite priority.
 *
 * NOT emulated (yet): tile bank 1, BG-over-sprite attribute bit, 8x16 sprite
 * mode, DMG palette registers, audio, raw VRAM addresses outside the two
 * tile maps (0x9800-0x9FFF).
 */
#ifndef GB_SHIM_H
#define GB_SHIM_H

#include <stdint.h>
#include <stdbool.h>

/* ---- geometry ---- */
#define GB_SCREEN_W   160
#define GB_SCREEN_H   144
#define GB_ORIGIN_X   80      /* (320 - 160) / 2 */
#define GB_ORIGIN_Y   48      /* (240 - 144) / 2 */

/* graphx palette slots the shim owns */
#define GB_PAL_BKG    0       /* 0..31  : 8 BG palettes x 4 colours      */
#define GB_PAL_OBJ    32      /* 32..63 : 8 sprite palettes x 4 colours  */
#define GB_COL_WHITE  253     /* "display off" fill                      */
#define GB_COL_BLACK  254     /* border / text background                */

/* ---- colours: Game Boy Color 15-bit, red in the low bits ---- */
typedef uint16_t palette_color_t;
#define RGB(r, g, b) ((palette_color_t)((((b) & 31) << 10) | (((g) & 31) << 5) | ((r) & 31)))
#define RGB_WHITE     RGB(31, 31, 31)
#define RGB_BLACK     RGB(0, 0, 0)
#define RGB_RED       RGB(31, 0, 0)
#define RGB_GREEN     RGB(0, 31, 0)
#define RGB_BLUE      RGB(0, 0, 31)
#define RGB_YELLOW    RGB(31, 31, 0)
#define RGB_LIGHTGRAY RGB(21, 21, 21)
#define RGB_DARKGRAY  RGB(10, 10, 10)

/* ---- joypad bits (same values as GBDK) ---- */
#define J_RIGHT   0x01u
#define J_LEFT    0x02u
#define J_UP      0x04u
#define J_DOWN    0x08u
#define J_A       0x10u
#define J_B       0x20u
#define J_SELECT  0x40u
#define J_START   0x80u

/* ---- sprite property bits (same values as GBDK) ---- */
#define S_PRIORITY 0x80u
#define S_FLIPY    0x40u
#define S_FLIPX    0x20u
#define S_PALETTE  0x10u      /* DMG only, ignored */

/* ---- "registers" (plain variables here) ---- */
extern uint8_t VBK_REG;       /* 0 = map writes go to tile numbers, 1 = attributes */
extern uint8_t LYC_REG;
extern uint8_t STAT_REG;      /* bit 6 (0x40) = LYC interrupt enabled */
extern uint8_t gb_lcdc;       /* bit 7 on, 5 window, 1 sprites, 0 background */
extern uint8_t _cpu;
#define CGB_TYPE 0x11

#define SHOW_BKG      (gb_lcdc |= 0x01u)
#define HIDE_BKG      (gb_lcdc &= (uint8_t)~0x01u)
#define SHOW_SPRITES  (gb_lcdc |= 0x02u)
#define HIDE_SPRITES  (gb_lcdc &= (uint8_t)~0x02u)
#define SHOW_WIN      (gb_lcdc |= 0x20u)
#define HIDE_WIN      (gb_lcdc &= (uint8_t)~0x20u)
#define DISPLAY_ON    (gb_lcdc |= 0x80u)
#define DISPLAY_OFF   (gb_lcdc &= (uint8_t)~0x80u)

/* Handlers only ever run inside vsync(), so there is nothing to protect. */
#define CRITICAL

#define VBL_IFLAG 0x01u
#define LCD_IFLAG 0x02u
typedef void (*int_handler)(void);

/* ---- life cycle ---- */
void gb_init(void);           /* gfx_Begin + timer + border + self-test */
void gb_exit(void);           /* timer off + gfx_End                    */
void gb_quit(void);           /* gb_exit() then exit(0); [clear] calls this */
uint32_t gb_ticks(void);      /* 32768 Hz ticks */
void gb_dbg(const char *msg); /* DEBUG: print a line on the visible screen, pause ~0.6 s */

/* ---- tiles ---- */
void set_bkg_data(uint8_t first_tile, uint8_t nb_tiles, const uint8_t *data);
void set_sprite_data(uint8_t first_tile, uint8_t nb_tiles, const uint8_t *data);

/* ---- background / window maps (obey VBK_REG) ---- */
void set_bkg_tiles(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const uint8_t *tiles);
void get_bkg_tiles(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t *tiles);
void set_bkg_tile_xy(uint8_t x, uint8_t y, uint8_t t);
uint8_t get_bkg_tile_xy(uint8_t x, uint8_t y);
void set_bkg_attributes(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const uint8_t *attrs);
void set_bkg_attribute_xy(uint8_t x, uint8_t y, uint8_t a);
void set_win_tiles(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const uint8_t *tiles);
void set_win_tile_xy(uint8_t x, uint8_t y, uint8_t t);
void set_vram_byte(uint8_t *addr, uint8_t v);   /* only 0x9800-0x9FFF */
uint8_t get_vram_byte(uint8_t *addr);

/* ---- scrolling ---- */
void move_bkg(uint8_t x, uint8_t y);
void scroll_bkg(int8_t dx, int8_t dy);
void move_win(uint8_t x, uint8_t y);            /* raw WX/WY: x = 7 is screen column 0 */

/* ---- sprites (8x8 mode) ---- */
void set_sprite_tile(uint8_t nb, uint8_t tile);
uint8_t get_sprite_tile(uint8_t nb);
void set_sprite_prop(uint8_t nb, uint8_t prop);
uint8_t get_sprite_prop(uint8_t nb);
void move_sprite(uint8_t nb, uint8_t x, uint8_t y);   /* OAM coords: x + 8, y + 16 */
void scroll_sprite(uint8_t nb, int8_t dx, int8_t dy);

/* ---- palettes ---- */
void set_bkg_palette(uint8_t first, uint8_t count, const palette_color_t *rgb);
void set_sprite_palette(uint8_t first, uint8_t count, const palette_color_t *rgb);
void set_bkg_palette_entry(uint8_t palette, uint8_t entry, uint16_t rgb);
void set_sprite_palette_entry(uint8_t palette, uint8_t entry, uint16_t rgb);

/* ---- input and timing ---- */
uint8_t joypad(void);
void waitpad(uint8_t mask);   /* until any button in mask is down */
void waitpadup(void);         /* until everything is released */
void vsync(void);
#define wait_vbl_done vsync
void delay(uint16_t ms);

/* ---- interrupts ---- */
void add_VBL(int_handler h);
void remove_VBL(int_handler h);
void add_LCD(int_handler h);
void remove_LCD(int_handler h);
void set_interrupts(uint8_t flags);

/* ---- diagnostics ---- */
typedef struct {
    uint32_t calls;           /* vsync() calls (= game logic frames) */
    uint32_t rendered;        /* frames actually drawn               */
    uint32_t skipped;         /* frames dropped to keep logic at 60  */
    uint32_t render_ticks;    /* last draw time, 32768 Hz ticks      */
} gb_stats_t;
extern gb_stats_t gb_stats;
extern bool gb_layout_ok;     /* graphx buffer is 320 bytes per row, as assumed */
extern void (*gb_overlay_hook)(void);   /* called after drawing, before the swap */

#endif
