/*
 * gb_shim.c - see gb_shim.h
 *
 * Pixel format inside the CE frame buffer (one byte per pixel):
 *   BG / window : palette * 4 + colour     -> 0..31   (graphx palette 0..31)
 *   sprites     : 32 + palette * 4 + colour -> 32..63
 * Changing a Game Boy palette therefore just rewrites graphx palette entries;
 * nothing has to be redrawn.
 *
 * Tile memory is stored already expanded: 64 bytes per tile (one byte per
 * pixel, value 0-3), so drawing needs no bit twiddling.
 */
#include "gb_shim.h"

#include <graphx.h>
#include <keypadc.h>
#include <sys/timers.h>
#include <stdlib.h>
#include <string.h>

#define STRIDE        320
#define TICKS_PER_SEC 32768L
#define FRAME_TICKS   546L    /* 32768 / 60 = 546 + 8/60 */
#define FRAME_REM     8
#define MAX_SKIP      3       /* never skip more than this many frames in a row */
#define MAX_HANDLERS  8

#define LCDC_BG   0x01u
#define LCDC_OBJ  0x02u
#define LCDC_WIN  0x20u
#define LCDC_ON   0x80u

/* ------------------------------------------------------------------ */
/* emulated video state                                                */
/* ------------------------------------------------------------------ */
uint8_t VBK_REG;
uint8_t LYC_REG;
uint8_t STAT_REG;
uint8_t gb_lcdc = LCDC_ON | LCDC_BG;
uint8_t _cpu = CGB_TYPE;

gb_stats_t gb_stats;
bool gb_layout_ok;
void (*gb_overlay_hook)(void);

static uint8_t tile_px[384][64];            /* 384 tiles, see slot mapping below */
static uint8_t bkg_map[1024], bkg_attr[1024];
static uint8_t win_map[1024], win_attr[1024];
typedef struct { uint8_t y, x, tile, prop; } oam_t;
static oam_t oam[40];
static palette_color_t bkg_pal[8][4], obj_pal[8][4];
static uint8_t bkg_pal_dirty, obj_pal_dirty;   /* one bit per palette */
static uint8_t scx, scy, wx, wy;

static int_handler vbl_list[MAX_HANDLERS];
static int_handler lcd_list[MAX_HANDLERS];

/* frame pacing */
static uint32_t due;                         /* ideal time this vsync() returns */
static uint8_t due_rem;
static uint8_t skip_run;

/* ---- DEBUG (temporary): print a line on the VISIBLE screen, then pause ~0.6 s ---- */
static uint8_t dbg_y = 4;
void gb_dbg(const char *msg)
{
    uint8_t prev_draw = gfx_GetDraw();
    uint8_t old_fg, old_bg, old_tr;
    uint32_t t0;

    gfx_SetDraw(gfx_screen);
    old_fg = gfx_SetTextFGColor(255);
    old_bg = gfx_SetTextBGColor(0);
    old_tr = gfx_SetTextTransparentColor(252);
    gfx_PrintStringXY(msg, 4, dbg_y);
    gfx_SetTextFGColor(old_fg);
    gfx_SetTextBGColor(old_bg);
    gfx_SetTextTransparentColor(old_tr);
    gfx_SetDraw(prev_draw);
    dbg_y = (uint8_t)(dbg_y + 10);
    if (dbg_y > 230) dbg_y = 4;
    t0 = timer_Get(2);
    while ((uint32_t)(timer_Get(2) - t0) < 20000UL) { }
}
/* only during the very first drawn frame */
#define DBG1(msg) do { if (gb_stats.rendered <= 1) gb_dbg(msg); } while (0)

/* BG tile n -> memory slot. With LCDC bit 4 clear (GBDK default),
 * tiles 0-127 live at 0x9000 (slots 256-383) and 128-255 at 0x8800
 * (slots 128-255), which sprites also use as their tiles 128-255. */
static unsigned bkg_slot(uint8_t t)
{
    return (t < 128) ? (unsigned)(256 + t) : (unsigned)t;
}

/* ------------------------------------------------------------------ */
/* tiles                                                               */
/* ------------------------------------------------------------------ */
static void expand_tile(uint8_t *dst, const uint8_t *src)
{
    uint8_t r, c;
    for (r = 0; r < 8; r++) {
        uint8_t lo = src[2 * r], hi = src[2 * r + 1];
        for (c = 0; c < 8; c++) {
            uint8_t bit = (uint8_t)(7 - c);
            dst[r * 8 + c] = (uint8_t)((((hi >> bit) & 1) << 1) | ((lo >> bit) & 1));
        }
    }
}

void set_bkg_data(uint8_t first_tile, uint8_t nb_tiles, const uint8_t *data)
{
    uint8_t i;
    for (i = 0; i < nb_tiles; i++) {
        expand_tile(tile_px[bkg_slot((uint8_t)(first_tile + i))], data + (unsigned)i * 16);
    }
}

void set_sprite_data(uint8_t first_tile, uint8_t nb_tiles, const uint8_t *data)
{
    uint8_t i;
    for (i = 0; i < nb_tiles; i++) {
        expand_tile(tile_px[(uint8_t)(first_tile + i)], data + (unsigned)i * 16);
    }
}

/* ------------------------------------------------------------------ */
/* maps                                                                */
/* ------------------------------------------------------------------ */
static void map_write(uint8_t *tiles, uint8_t *attrs, uint8_t x, uint8_t y, uint8_t v)
{
    unsigned idx = ((unsigned)(y & 31) << 5) | (x & 31);
    if (VBK_REG & 1) attrs[idx] = v; else tiles[idx] = v;
}

static void map_block(uint8_t *tiles, uint8_t *attrs, uint8_t x, uint8_t y,
                      uint8_t w, uint8_t h, const uint8_t *src)
{
    uint8_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            map_write(tiles, attrs, (uint8_t)(x + i), (uint8_t)(y + j), *src++);
}

void set_bkg_tiles(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const uint8_t *t)
{ map_block(bkg_map, bkg_attr, x, y, w, h, t); }

void get_bkg_tiles(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint8_t *out)
{
    uint8_t i, j;
    const uint8_t *plane = (VBK_REG & 1) ? bkg_attr : bkg_map;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            *out++ = plane[((unsigned)((y + j) & 31) << 5) | ((x + i) & 31)];
}

void set_bkg_tile_xy(uint8_t x, uint8_t y, uint8_t t)
{ map_write(bkg_map, bkg_attr, x, y, t); }

uint8_t get_bkg_tile_xy(uint8_t x, uint8_t y)
{
    const uint8_t *plane = (VBK_REG & 1) ? bkg_attr : bkg_map;
    return plane[((unsigned)(y & 31) << 5) | (x & 31)];
}

void set_bkg_attributes(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const uint8_t *a)
{
    uint8_t i, j;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            bkg_attr[((unsigned)((y + j) & 31) << 5) | ((x + i) & 31)] = *a++;
}

void set_bkg_attribute_xy(uint8_t x, uint8_t y, uint8_t a)
{ bkg_attr[((unsigned)(y & 31) << 5) | (x & 31)] = a; }

void set_win_tiles(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const uint8_t *t)
{ map_block(win_map, win_attr, x, y, w, h, t); }

void set_win_tile_xy(uint8_t x, uint8_t y, uint8_t t)
{ map_write(win_map, win_attr, x, y, t); }

/* Raw VRAM access, only for the two tile maps:
 * 0x9800-0x9BFF = BG map, 0x9C00-0x9FFF = window map (GBDK default). */
void set_vram_byte(uint8_t *addr, uint8_t v)
{
    unsigned a = (unsigned)(uintptr_t)addr;
    if (a >= 0x9800u && a < 0x9C00u) {
        a -= 0x9800u;
        if (VBK_REG & 1) bkg_attr[a] = v; else bkg_map[a] = v;
    } else if (a >= 0x9C00u && a < 0xA000u) {
        a -= 0x9C00u;
        if (VBK_REG & 1) win_attr[a] = v; else win_map[a] = v;
    }
}

uint8_t get_vram_byte(uint8_t *addr)
{
    unsigned a = (unsigned)(uintptr_t)addr;
    if (a >= 0x9800u && a < 0x9C00u)
        return (VBK_REG & 1) ? bkg_attr[a - 0x9800u] : bkg_map[a - 0x9800u];
    if (a >= 0x9C00u && a < 0xA000u)
        return (VBK_REG & 1) ? win_attr[a - 0x9C00u] : win_map[a - 0x9C00u];
    return 0xFF;
}

void move_bkg(uint8_t x, uint8_t y) { scx = x; scy = y; }
void scroll_bkg(int8_t dx, int8_t dy) { scx = (uint8_t)(scx + dx); scy = (uint8_t)(scy + dy); }
void move_win(uint8_t x, uint8_t y) { wx = x; wy = y; }

/* ------------------------------------------------------------------ */
/* sprites                                                             */
/* ------------------------------------------------------------------ */
void set_sprite_tile(uint8_t nb, uint8_t tile) { oam[nb % 40].tile = tile; }
uint8_t get_sprite_tile(uint8_t nb) { return oam[nb % 40].tile; }
void set_sprite_prop(uint8_t nb, uint8_t prop) { oam[nb % 40].prop = prop; }
uint8_t get_sprite_prop(uint8_t nb) { return oam[nb % 40].prop; }
void move_sprite(uint8_t nb, uint8_t x, uint8_t y) { oam[nb % 40].x = x; oam[nb % 40].y = y; }
void scroll_sprite(uint8_t nb, int8_t dx, int8_t dy)
{
    oam_t *o = &oam[nb % 40];
    o->x = (uint8_t)(o->x + dx);
    o->y = (uint8_t)(o->y + dy);
}

/* ------------------------------------------------------------------ */
/* palettes                                                            */
/* ------------------------------------------------------------------ */
void set_bkg_palette(uint8_t first, uint8_t count, const palette_color_t *rgb)
{
    uint8_t p, c;
    for (p = 0; p < count && (uint8_t)(first + p) < 8; p++) {
        for (c = 0; c < 4; c++) bkg_pal[first + p][c] = *rgb++;
        bkg_pal_dirty |= (uint8_t)(1u << (first + p));
    }
}

void set_sprite_palette(uint8_t first, uint8_t count, const palette_color_t *rgb)
{
    uint8_t p, c;
    for (p = 0; p < count && (uint8_t)(first + p) < 8; p++) {
        for (c = 0; c < 4; c++) obj_pal[first + p][c] = *rgb++;
        obj_pal_dirty |= (uint8_t)(1u << (first + p));
    }
}

void set_bkg_palette_entry(uint8_t palette, uint8_t entry, uint16_t rgb)
{
    bkg_pal[palette & 7][entry & 3] = rgb;
    bkg_pal_dirty |= (uint8_t)(1u << (palette & 7));
}

void set_sprite_palette_entry(uint8_t palette, uint8_t entry, uint16_t rgb)
{
    obj_pal[palette & 7][entry & 3] = rgb;
    obj_pal_dirty |= (uint8_t)(1u << (palette & 7));
}

static uint16_t to_ce_color(palette_color_t c)
{
    uint8_t r = (uint8_t)(c & 31), g = (uint8_t)((c >> 5) & 31), b = (uint8_t)((c >> 10) & 31);
    return (uint16_t)gfx_RGBTo1555((uint8_t)((r << 3) | (r >> 2)),
                                   (uint8_t)((g << 3) | (g >> 2)),
                                   (uint8_t)((b << 3) | (b >> 2)));
}

static void apply_palettes(void)
{
    uint8_t p, c;
    for (p = 0; p < 8; p++) {
        if (bkg_pal_dirty & (1u << p))
            for (c = 0; c < 4; c++) gfx_palette[GB_PAL_BKG + p * 4 + c] = to_ce_color(bkg_pal[p][c]);
        if (obj_pal_dirty & (1u << p))
            for (c = 0; c < 4; c++) gfx_palette[GB_PAL_OBJ + p * 4 + c] = to_ce_color(obj_pal[p][c]);
    }
    bkg_pal_dirty = 0;
    obj_pal_dirty = 0;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */
/* ------------------------------------------------------------------ */

/* one 160-pixel background line */
static void draw_bkg_line(uint8_t *out, uint8_t ly)
{
    uint8_t line[168];
    uint8_t y = (uint8_t)(scy + ly);
    unsigned rowbase = (unsigned)(y >> 3) << 5;
    const uint8_t *mrow = bkg_map + rowbase;
    const uint8_t *arow = bkg_attr + rowbase;
    uint8_t fy = (uint8_t)(y & 7);
    uint8_t col = (uint8_t)(scx >> 3);
    uint8_t *d = line;
    uint8_t i;

    for (i = 0; i < 21; i++, col++, d += 8) {
        uint8_t c = (uint8_t)(col & 31);
        uint8_t attr = arow[c];
        const uint8_t *s = tile_px[bkg_slot(mrow[c])] + ((attr & 0x40u) ? (7 - fy) : fy) * 8;
        uint8_t pb = (uint8_t)((attr & 7u) << 2);
        if (attr & 0x20u) {
            d[0] = s[7] | pb; d[1] = s[6] | pb; d[2] = s[5] | pb; d[3] = s[4] | pb;
            d[4] = s[3] | pb; d[5] = s[2] | pb; d[6] = s[1] | pb; d[7] = s[0] | pb;
        } else {
            d[0] = s[0] | pb; d[1] = s[1] | pb; d[2] = s[2] | pb; d[3] = s[3] | pb;
            d[4] = s[4] | pb; d[5] = s[5] | pb; d[6] = s[6] | pb; d[7] = s[7] | pb;
        }
    }
    memcpy(out, line + (scx & 7), GB_SCREEN_W);
}

/* window line, drawn over the background from screen column wx - 7 */
static void draw_win_line(uint8_t *out, uint8_t ly)
{
    uint8_t wline = (uint8_t)(ly - wy);
    unsigned rowbase = (unsigned)((wline >> 3) & 31) << 5;
    uint8_t fy = (uint8_t)(wline & 7);
    int x0 = (int)wx - 7;
    uint8_t i;

    for (i = 0; i < 21; i++) {
        int sx = x0 + i * 8;
        uint8_t attr, pb, k;
        const uint8_t *s;
        if (sx >= GB_SCREEN_W) break;
        if (sx <= -8) continue;
        attr = win_attr[rowbase + i];
        s = tile_px[bkg_slot(win_map[rowbase + i])] + ((attr & 0x40u) ? (7 - fy) : fy) * 8;
        pb = (uint8_t)((attr & 7u) << 2);
        for (k = 0; k < 8; k++) {
            int x = sx + k;
            if (x >= 0 && x < GB_SCREEN_W)
                out[x] = (uint8_t)(s[(attr & 0x20u) ? (7 - k) : k] | pb);
        }
    }
}

/* All sprites, after the background. Highest OAM number first, so that
 * lower numbers end up on top (CGB rule). */
static void draw_sprites(uint8_t *out)
{
    int n;
    for (n = 39; n >= 0; n--) {
        const oam_t *o = &oam[n];
        int sx, sy;
        uint8_t r, c, pb;
        if (o->y == 0 || o->y >= 160 || o->x == 0 || o->x >= 168) continue;
        sx = (int)o->x - 8;
        sy = (int)o->y - 16;
        pb = (uint8_t)(GB_PAL_OBJ + ((o->prop & 7u) << 2));
        for (r = 0; r < 8; r++) {
            int y = sy + r;
            const uint8_t *s;
            if (y < 0 || y >= GB_SCREEN_H) continue;
            s = tile_px[o->tile] + ((o->prop & S_FLIPY) ? (7 - r) : r) * 8;
            for (c = 0; c < 8; c++) {
                int x = sx + c;
                uint8_t p = s[(o->prop & S_FLIPX) ? (7 - c) : c];
                uint8_t *d;
                if (p == 0 || x < 0 || x >= GB_SCREEN_W) continue;
                d = out + (unsigned)y * STRIDE + x;
                /* behind-BG sprites hide where the BG pixel is colour 1-3 */
                if ((o->prop & S_PRIORITY) && *d < GB_PAL_OBJ && (*d & 3u)) continue;
                *d = (uint8_t)(pb | p);
            }
        }
    }
}

static void run_lcd_handlers(void)
{
    uint8_t i;
    int_handler copy[MAX_HANDLERS];
    memcpy(copy, lcd_list, sizeof copy);
    for (i = 0; i < MAX_HANDLERS; i++)
        if (copy[i]) copy[i]();
}

static void render_frame(void)
{
    uint8_t *out;
    uint8_t ly;
    uint32_t t0;

    gfx_Wait();                       /* back buffer is free from here */
    t0 = timer_Get(2);
    apply_palettes();
    DBG1("R1 palettes applied");
    out = (uint8_t *)gfx_vbuffer + GB_ORIGIN_Y * STRIDE + GB_ORIGIN_X;

    if (!(gb_lcdc & LCDC_ON)) {
        for (ly = 0; ly < GB_SCREEN_H; ly++)
            memset(out + (unsigned)ly * STRIDE, GB_COL_WHITE, GB_SCREEN_W);
    } else {
        for (ly = 0; ly < GB_SCREEN_H; ly++) {
            uint8_t *line = out + (unsigned)ly * STRIDE;
            if (gb_lcdc & LCDC_BG) draw_bkg_line(line, ly);
            else memset(line, 0, GB_SCREEN_W);
            if ((gb_lcdc & LCDC_WIN) && ly >= wy && wx < 167) draw_win_line(line, ly);
            /* LCD interrupt: fires once line LYC is done, so changes made by
             * the handler apply from the next line (what GB Dash expects). */
            if ((STAT_REG & 0x40u) && ly == LYC_REG) run_lcd_handlers();
        }
        if (gb_lcdc & LCDC_OBJ) draw_sprites(out);
    }

    DBG1("R2 background+sprites drawn");
    if (gb_overlay_hook) gb_overlay_hook();
    DBG1("R3 overlay hook ok");
    gb_stats.render_ticks = timer_Get(2) - t0;
    gfx_SwapDraw();                   /* queued; the next draw call waits for it */
    DBG1("R4 swap queued");
}

/* ------------------------------------------------------------------ */
/* interrupts, input, timing                                           */
/* ------------------------------------------------------------------ */
static void list_add(int_handler *list, int_handler h)
{
    uint8_t i;
    for (i = 0; i < MAX_HANDLERS; i++) if (list[i] == h) return;
    for (i = 0; i < MAX_HANDLERS; i++) if (!list[i]) { list[i] = h; return; }
}

static void list_remove(int_handler *list, int_handler h)
{
    uint8_t i;
    for (i = 0; i < MAX_HANDLERS; i++) if (list[i] == h) list[i] = 0;
}

void add_VBL(int_handler h) { list_add(vbl_list, h); }
void remove_VBL(int_handler h) { list_remove(vbl_list, h); }
void add_LCD(int_handler h) { list_add(lcd_list, h); }
void remove_LCD(int_handler h) { list_remove(lcd_list, h); }
void set_interrupts(uint8_t flags) { (void)flags; /* handlers are always live */ }

uint8_t joypad(void)
{
    uint8_t j = 0;
    kb_Scan();
    if (kb_Data[7] & kb_Right)  j |= J_RIGHT;
    if (kb_Data[7] & kb_Left)   j |= J_LEFT;
    if (kb_Data[7] & kb_Up)     j |= J_UP;
    if (kb_Data[7] & kb_Down)   j |= J_DOWN;
    if (kb_Data[1] & kb_2nd)    j |= J_A;        /* [2nd]   = A      */
    if (kb_Data[2] & kb_Alpha)  j |= J_B;        /* [alpha] = B      */
    if (kb_Data[6] & kb_Enter)  j |= J_START;    /* [enter] = START  */
    if (kb_Data[1] & kb_Mode)   j |= J_SELECT;   /* [mode]  = SELECT */
    return j;
}

void waitpad(uint8_t mask) { while (!(joypad() & mask)) vsync(); }
void waitpadup(void) { while (joypad()) vsync(); }

void delay(uint16_t ms)
{
    uint32_t n = ((uint32_t)ms * 60UL + 500UL) / 1000UL;
    while (n--) vsync();
}

uint32_t gb_ticks(void) { return timer_Get(2); }

/*
 * vsync(): the heart of the pacing.
 * The game calls it once per logic frame. It draws the current video state
 * (unless we are a whole frame behind, then it skips drawing to catch up),
 * runs the VBL handlers, and waits until the next 1/60 s boundary.
 * Logic therefore stays at 60 per second even if drawing needs 25 ms;
 * only the number of drawn frames drops.
 */
void vsync(void)
{
    uint32_t now = timer_Get(2);
    int32_t late = (int32_t)(now - due);      /* signed: negative = ahead of schedule */
    bool draw = true;
    int_handler copy[MAX_HANDLERS];
    uint8_t i;

    if (late > 10 * FRAME_TICKS) {            /* long stall (loading): resync */
        due = now;
        late = 0;
    } else if (late >= FRAME_TICKS && skip_run < MAX_SKIP) {
        draw = false;
    }

    gb_stats.calls++;
    if (draw) {
        skip_run = 0;
        gb_stats.rendered++;
        render_frame();
    } else {
        skip_run++;
        gb_stats.skipped++;
    }

    kb_Scan();
    if (kb_Data[6] & kb_Clear) gb_quit();

    memcpy(copy, vbl_list, sizeof copy);
    for (i = 0; i < MAX_HANDLERS; i++)
        if (copy[i]) copy[i]();

    while ((int32_t)(timer_Get(2) - due) < 0) { }
    due += (uint32_t)FRAME_TICKS;
    due_rem += FRAME_REM;
    if (due_rem >= 60) { due_rem -= 60; due++; }
}

/* ------------------------------------------------------------------ */
/* life cycle                                                          */
/* ------------------------------------------------------------------ */
void gb_init(void)
{
    uint8_t p;

    gfx_Begin();
    gfx_SetDrawBuffer();
    timer_Set(2, 0);
    timer_Enable(2, TIMER_32K, TIMER_NOINT, TIMER_UP);
    gb_dbg("I1 gfx_Begin + timer ok");

    gfx_palette[GB_COL_WHITE] = gfx_RGBTo1555(255, 255, 255);
    gfx_palette[GB_COL_BLACK] = gfx_RGBTo1555(0, 0, 0);
    gb_dbg("I2 palette write ok");
    gfx_SetTextFGColor(255);                 /* default palette: 255 = white */
    gfx_SetTextBGColor(GB_COL_BLACK);
    gfx_SetTextTransparentColor(252);        /* default is 255 = our text colour */

    memset(tile_px, 0, sizeof tile_px);
    gb_dbg("I3 memset 24KB ok");
    memset(bkg_map, 0, sizeof bkg_map);
    memset(bkg_attr, 0, sizeof bkg_attr);
    memset(win_map, 0, sizeof win_map);
    memset(win_attr, 0, sizeof win_attr);
    memset(oam, 0, sizeof oam);
    memset(&gb_stats, 0, sizeof gb_stats);
    memset(vbl_list, 0, sizeof vbl_list);
    memset(lcd_list, 0, sizeof lcd_list);
    scx = scy = wx = wy = 0;
    VBK_REG = 0;
    LYC_REG = 0;
    STAT_REG = 0;
    gb_lcdc = LCDC_ON | LCDC_BG;
    skip_run = 0;
    gb_overlay_hook = 0;

    for (p = 0; p < 8; p++) {                /* default grey ramp */
        bkg_pal[p][0] = obj_pal[p][0] = RGB(31, 31, 31);
        bkg_pal[p][1] = obj_pal[p][1] = RGB(21, 21, 21);
        bkg_pal[p][2] = obj_pal[p][2] = RGB(10, 10, 10);
        bkg_pal[p][3] = obj_pal[p][3] = RGB(0, 0, 0);
    }
    bkg_pal_dirty = obj_pal_dirty = 0xFF;
    gb_dbg("I4 state reset ok");

    /* Self-test: is the buffer really 320 bytes per row? */
    gfx_FillScreen(GB_COL_BLACK);
    gfx_SetColor(77);
    gfx_SetPixel(5, 3);
    gfx_Wait();
    gb_layout_ok = (((uint8_t *)gfx_vbuffer)[3 * STRIDE + 5] == 77);
    gb_dbg(gb_layout_ok ? "I5 buffer layout OK" : "I5 buffer layout BAD");

    /* Black border in both buffers; later frames only touch the 160x144 area. */
    gfx_FillScreen(GB_COL_BLACK);
    gfx_SwapDraw();
    gfx_FillScreen(GB_COL_BLACK);
    gb_dbg("I6 border + swap ok");

    due = timer_Get(2) + (uint32_t)FRAME_TICKS;
    due_rem = FRAME_REM;
    gb_dbg("I7 gb_init done");
}

void gb_exit(void)
{
    timer_Disable(2);
    gfx_End();
}

void gb_quit(void)
{
    gb_exit();
    exit(0);
}
