/*
 * Paradise Eco Programs Suite — Shared Clean-Room UI, Arena & Math Helpers
 *
 * Strictly position-independent ARMv7-M Thumb-2:
 *   - 0 static mutable globals
 *   - halfword-only RGB565 framebuffer stores (Bandai FB is 2-byte aligned)
 *   - reuses eco_totp.h primitives (eco_fb_px, eco_fb_rectfill, app_*)
 *
 * License: GNU GPL v3 or later (see LICENSE).
 */
#ifndef ECO_PROG_COMMON_H
#define ECO_PROG_COMMON_H

#include <stdint.h>

/* ---- Palette (RGB565) ---- */
#define P_COL_BG       0x0842u /* deep slate navy */
#define P_COL_PANEL    0x10A4u /* card surface */
#define P_COL_PANEL2   0x18E6u /* elevated strip */
#define P_COL_BORDER   0x3A6Bu /* soft steel border */
#define P_COL_TEXT     0xF7BEu /* crisp warm white */
#define P_COL_MUTED    0x9CD3u /* muted cool gray */
#define P_COL_CYAN     0x2EBDu /* telemetry cyan */
#define P_COL_GREEN    0x272Au /* emerald OK */
#define P_COL_GOLD     0xFE44u /* bitcoin / warning gold */
#define P_COL_ORANGE   0xFCA0u /* active accent */
#define P_COL_RED      0xF989u /* error / alert red */
#define P_COL_PINK     0xF9B6u /* tama accent pink */
#define P_COL_BLACK    0x0000u
#define P_COL_WHITE    0xFFFFu

/* Application allocations belong to the stock heap. Resource decoding can
 * use the LZ4 staging area even while a modal application owns the screen. */
#define PROG_ARENA_MAX 16384u  /* Application RAM budget, excluding guards. */
#define PROG_GUARD 0xEC0A11C0u

/* Application state lives before the lifecycle fields in EcoScratch. */
typedef struct {
    uint32_t arena_ptr;
    uint32_t arena_size;
    uint8_t  reserved;
    uint8_t  view;           /* active screen/tab */
    uint8_t  last_detent;
    uint8_t  pad0;
    uint16_t prev_p0;
    uint16_t frame_cnt;
} ProgScratch;

_Static_assert(sizeof(ProgScratch) <= 80u, "ProgScratch exceeds application storage");

static inline ProgScratch *prog_sc(const EcoConfig *c) {
    return (ProgScratch *)(uintptr_t)&eco_scratch(c)->app_buf[0];
}

static inline void prog_memzero(void *dst, uint32_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (uint32_t i = 0u; i < n; ++i) p[i] = 0u;
}

static inline void prog_memcpy(void *dst, const void *src, uint32_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < n; ++i) d[i] = s[i];
}

static uint32_t prog_heap_alloc(const EcoConfig *c, uint32_t size) {
    uint32_t *raw = eco_app_malloc(c, size + 8u);
    if (!raw) return 0u;
    raw[0] = PROG_GUARD;
    uint32_t ptr = (uint32_t)(uintptr_t)(raw + 1);
    *reg32(ptr + size) = PROG_GUARD;
    prog_memzero(raw + 1, size);
    return ptr;
}

static inline uint32_t prog_heap_valid(uint32_t ptr, uint32_t size) {
    return ptr && *reg32(ptr - 4u) == PROG_GUARD && *reg32(ptr + size) == PROG_GUARD;
}

static void prog_heap_free(const EcoConfig *c, uint32_t ptr, uint32_t size, uint32_t wipe) {
    if (!ptr) return;
    if (wipe) {
        volatile uint8_t *p = reg8(ptr);
        for (uint32_t i = 0u; i < size; ++i) p[i] = 0u;
    }
    ((free_fn)c->fn_free)((void *)(uintptr_t)(ptr - 4u));
}

static inline uint32_t prog_arena_alloc(const EcoConfig *c, ProgScratch *ps, uint32_t size) {
    ps->arena_size = (size + 3u) & ~3u;
    ps->arena_ptr = prog_heap_alloc(c, ps->arena_size);
    return ps->arena_ptr;
}

static inline void prog_arena_free(const EcoConfig *c, ProgScratch *ps, uint32_t zero_wipe) {
    prog_heap_free(c, ps->arena_ptr, ps->arena_size, zero_wipe);
    ps->arena_ptr = 0u;
    ps->arena_size = 0u;
}

static inline void prog_exit_to_menu(const EcoConfig *c, uint32_t *obj) {
    if (!obj) return;
    if (eco_scratch(c)->app_owner) {
        eco_scratch(c)->app_owner = 0u;
        v2_apply_idle_timeouts();
    }
    if (c->fn_sfx_play) ((sfx_play_fn)c->fn_sfx_play)(1u, 100u);
    ((state_set_fn)c->fn_state_set)(obj, 0xBD0u);
    ((substate_set_fn)c->fn_substate_set)(obj, 0);
}

static inline void prog_sfx(const EcoConfig *c, uint32_t id) {
    if (c->fn_sfx_play) ((sfx_play_fn)c->fn_sfx_play)(id, 100u);
}

static inline uint16_t *prog_fb(const EcoConfig *c) {
    return (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
}

/* ---- Compact 5x7 ASCII Font (0x20..0x7E, 95 * 5 = 475 B in .rodata) ---- */
static const uint8_t ECO_FONT_5X7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* '\'' */
    {0x00,0x1C,0x22,0x41,0x00}, /* '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* '\\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* '^' */
    {0x40,0x40,0x40,0x40,0x40}, /* '_' */
    {0x00,0x01,0x02,0x04,0x00}, /* '`' */
    {0x20,0x54,0x54,0x54,0x78}, /* 'a' */
    {0x7F,0x48,0x44,0x44,0x38}, /* 'b' */
    {0x38,0x44,0x44,0x44,0x20}, /* 'c' */
    {0x38,0x44,0x44,0x48,0x7F}, /* 'd' */
    {0x38,0x54,0x54,0x54,0x18}, /* 'e' */
    {0x08,0x7E,0x09,0x01,0x02}, /* 'f' */
    {0x0C,0x52,0x52,0x52,0x3E}, /* 'g' */
    {0x7F,0x08,0x04,0x04,0x78}, /* 'h' */
    {0x00,0x44,0x7D,0x40,0x00}, /* 'i' */
    {0x20,0x40,0x44,0x3D,0x00}, /* 'j' */
    {0x7F,0x10,0x28,0x44,0x00}, /* 'k' */
    {0x00,0x41,0x7F,0x40,0x00}, /* 'l' */
    {0x7C,0x04,0x18,0x04,0x78}, /* 'm' */
    {0x7C,0x08,0x04,0x04,0x78}, /* 'n' */
    {0x38,0x44,0x44,0x44,0x38}, /* 'o' */
    {0x7C,0x14,0x14,0x14,0x08}, /* 'p' */
    {0x08,0x14,0x14,0x18,0x7C}, /* 'q' */
    {0x7C,0x08,0x04,0x04,0x08}, /* 'r' */
    {0x48,0x54,0x54,0x54,0x20}, /* 's' */
    {0x04,0x3F,0x44,0x40,0x20}, /* 't' */
    {0x3C,0x40,0x40,0x20,0x7C}, /* 'u' */
    {0x1C,0x20,0x40,0x20,0x1C}, /* 'v' */
    {0x3C,0x40,0x30,0x40,0x3C}, /* 'w' */
    {0x44,0x28,0x10,0x28,0x44}, /* 'x' */
    {0x0C,0x50,0x50,0x50,0x3C}, /* 'y' */
    {0x44,0x64,0x54,0x4C,0x44}, /* 'z' */
    {0x00,0x08,0x36,0x41,0x00}, /* '{' */
    {0x00,0x00,0x7F,0x00,0x00}, /* '|' */
    {0x00,0x41,0x36,0x08,0x00}, /* '}' */
    {0x10,0x08,0x08,0x10,0x08}, /* '~' */
};

__attribute__((noinline))
static void prog_char5x7(uint16_t *fb, int32_t x, int32_t y, char ch, uint16_t fg, uint16_t bg, uint32_t opaque) {
    uint32_t idx = (ch >= 0x20 && ch <= 0x7E) ? (uint32_t)(ch - 0x20) : 0u;
    const uint8_t *cols = ECO_FONT_5X7[idx];
    for (int32_t cx = 0; cx < 5; ++cx) {
        uint32_t bits = cols[cx];
        for (int32_t cy = 0; cy < 7; ++cy) {
            if ((bits & (1u << cy)) != 0u) {
                eco_fb_px(fb, x + cx, y + cy, fg);
            } else if (opaque) {
                eco_fb_px(fb, x + cx, y + cy, bg);
            }
        }
    }
    if (opaque) {
        for (int32_t cy = 0; cy < 7; ++cy) {
            eco_fb_px(fb, x + 5, y + cy, bg);
        }
    }
}

__attribute__((noinline))
static void prog_text5x7(uint16_t *fb, int32_t x, int32_t y, uint16_t fg, uint16_t bg, uint32_t opaque, const char *s) {
    int32_t cx = x;
    while (*s != '\0') {
        prog_char5x7(fb, cx, y, *s++, fg, bg, opaque);
        cx += 6;
    }
}

__attribute__((noinline))
static void prog_text5x7_s2(uint16_t *fb, int32_t x, int32_t y, uint16_t fg, const char *s) {
    int32_t cx = x;
    while (*s != '\0') {
        char ch = *s++;
        uint32_t idx = (ch >= 0x20 && ch <= 0x7E) ? (uint32_t)(ch - 0x20) : 0u;
        const uint8_t *cols = ECO_FONT_5X7[idx];
        for (int32_t col = 0; col < 5; ++col) {
            uint32_t bits = cols[col];
            for (int32_t row = 0; row < 7; ++row) {
                if ((bits & (1u << row)) != 0u) {
                    eco_fb_rectfill(fb, cx + col * 2, y + row * 2, cx + col * 2 + 1, y + row * 2 + 1, fg);
                }
            }
        }
        cx += 12;
    }
}

static void prog_text5x7_center(uint16_t *fb, int32_t y, uint16_t fg, const char *s) {
    int32_t n = 0;
    while (s[n] != '\0') n++;
    int32_t w = n * 6 - (n > 0 ? 1 : 0);
    prog_text5x7(fb, (128 - w) / 2, y, fg, 0u, 0u, s);
}

static void prog_fill_screen(uint16_t *fb, uint16_t col) {
    eco_fb_rectfill(fb, 0, 0, 127, 127, col);
}

static uint32_t prog_text_length(const char *text, uint32_t max) {
    uint32_t len = 0;
    while (len < max && text[len]) ++len;
    return len;
}

static void prog_text_fit(uint16_t *fb, int32_t x, int32_t y, uint16_t fg,
                          const char *text, uint32_t cells) {
    uint32_t len = prog_text_length(text, cells + 1u);
    uint32_t shown = len <= cells ? len : cells > 3u ? cells - 3u : 0u;
    for (uint32_t i = 0; i < shown; ++i) prog_char5x7(fb, x + 6 * (int32_t)i, y, text[i], fg, 0u, 0u);
    if (len > cells)
        for (uint32_t i = shown; i < cells; ++i) prog_char5x7(fb, x + 6 * (int32_t)i, y, '.', fg, 0u, 0u);
}

static void prog_draw_header(uint16_t *fb, const char *title, const char *badge, uint16_t accent) {
    eco_fb_rectfill(fb, 0, 0, 127, 12, P_COL_PANEL2);
    eco_fb_rectfill(fb, 0, 12, 127, 12, accent);
    uint32_t badge_len = badge ? prog_text_length(badge, 8u) : 0u;
    prog_text_fit(fb, 3, 3, P_COL_TEXT, title, badge_len ? 19u - badge_len : 20u);
    if (badge_len)
        prog_text_fit(fb, 126 - (int32_t)badge_len * 6, 3, accent, badge, badge_len);
}

static void prog_draw_footer(uint16_t *fb, const char *hint) {
    eco_fb_rectfill(fb, 0, 117, 127, 127, P_COL_PANEL);
    eco_fb_rectfill(fb, 0, 116, 127, 116, P_COL_BORDER);
    char line[31];
    uint32_t n = prog_text_length(hint, sizeof(line));
    for (uint32_t i = 0; i < n && i < sizeof(line) - 1u; ++i) line[i] = hint[i];
    if (n == sizeof(line)) {
        line[27] = '.'; line[28] = '.'; line[29] = '.';
        n = 30;
    }
    line[n] = 0;
    eco_fb_text(fb, 3, 120, P_COL_MUTED, 1u, line);
}

static void prog_draw_disconnected(uint16_t *fb, const char *title) {
    prog_fill_screen(fb, P_COL_BG);
    prog_draw_header(fb, title, 0, P_COL_CYAN);
    prog_text5x7_center(fb, 45, P_COL_TEXT, "WAITING FOR HOST");
    prog_text5x7_center(fb, 66, P_COL_MUTED, "CONNECT USB UART");
    prog_draw_footer(fb, "C BACK");
}

static void prog_draw_hbar(uint16_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t val, uint32_t max_v, uint16_t fg, uint16_t bg) {
    eco_fb_rectfill(fb, x, y, x + w - 1, y + h - 1, bg);
    eco_fb_rect(fb, x, y, x + w - 1, y + h - 1, P_COL_BORDER);
    if (max_v == 0u || w <= 2 || h <= 2) return;
    if (val > max_v) val = max_v;
    int32_t fw = (int32_t)(((uint32_t)(w - 2) * val) / max_v);
    if (fw > 0) {
        eco_fb_rectfill(fb, x + 1, y + 1, x + fw, y + h - 2, fg);
    }
}

static void prog_draw_sparkline(uint16_t *fb, int32_t x, int32_t y, int32_t w, int32_t h,
                                const uint16_t *samples, uint32_t count, uint32_t head,
                                uint32_t max_v, uint16_t fg, uint16_t bg) {
    eco_fb_rectfill(fb, x, y, x + w - 1, y + h - 1, bg);
    eco_fb_rect(fb, x, y, x + w - 1, y + h - 1, P_COL_BORDER);
    if (count == 0u || max_v == 0u || w <= 2 || h <= 2) return;
    int32_t inner_w = w - 2;
    int32_t inner_h = h - 2;
    int32_t n = (int32_t)count;
    if (n > inner_w) n = inner_w;
    for (int32_t i = 0; i < n; ++i) {
        uint32_t idx = (head + count - (uint32_t)n + (uint32_t)i) % count;
        uint32_t v = samples[idx];
        if (v > max_v) v = max_v;
        int32_t bh = (int32_t)((v * (uint32_t)inner_h) / max_v);
        if (bh > 0) {
            int32_t px = x + 1 + i;
            eco_fb_rectfill(fb, px, y + 1 + inner_h - bh, px, y + inner_h, fg);
        }
    }
}

__attribute__((noinline))
static void prog_draw_line(uint16_t *fb, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t col) {
    int32_t dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = (y1 >= y0) ? (y0 - y1) : (y1 - y0);
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;
    for (;;) {
        eco_fb_px(fb, x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        int32_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

__attribute__((noinline))
static void prog_draw_circle(uint16_t *fb, int32_t cx, int32_t cy, int32_t r, uint16_t col) {
    int32_t x = r, y = 0, err = 1 - r;
    while (x >= y) {
        eco_fb_px(fb, cx + x, cy + y, col);
        eco_fb_px(fb, cx + y, cy + x, col);
        eco_fb_px(fb, cx - y, cy + x, col);
        eco_fb_px(fb, cx - x, cy + y, col);
        eco_fb_px(fb, cx - x, cy - y, col);
        eco_fb_px(fb, cx - y, cy - x, col);
        eco_fb_px(fb, cx + y, cy - x, col);
        eco_fb_px(fb, cx + x, cy - y, col);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

/* ---- Compact Formatting Helpers ---- */
static char *prog_fmt_u32(char *dst, uint32_t v) {
    char tmp[12];
    uint32_t n = 0u;
    if (v == 0u) {
        *dst++ = '0';
        *dst = '\0';
        return dst;
    }
    while (v != 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n != 0u) *dst++ = tmp[--n];
    *dst = '\0';
    return dst;
}

static char *prog_fmt_u32_pad(char *dst, uint32_t v, uint32_t width, char pad) {
    char tmp[12];
    uint32_t n = 0u;
    if (v == 0u) tmp[n++] = '0';
    else while (v != 0u && n < 10u) { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n < width) tmp[n++] = pad;
    while (n != 0u) *dst++ = tmp[--n];
    *dst = '\0';
    return dst;
}

static inline char prog_hex_nib(uint32_t v) {
    v &= 0xFu;
    return (char)(v < 10u ? ('0' + v) : ('A' + v - 10u));
}

static char *prog_fmt_hex32(char *dst, uint32_t v) {
    for (int32_t s = 28; s >= 0; s -= 4) {
        *dst++ = prog_hex_nib(v >> (uint32_t)s);
    }
    *dst = '\0';
    return dst;
}

static char *prog_fmt_hex8(char *dst, uint8_t v) {
    *dst++ = prog_hex_nib((uint32_t)v >> 4);
    *dst++ = prog_hex_nib((uint32_t)v);
    *dst = '\0';
    return dst;
}

static void prog_fmt_str_cat(char *dst, uint32_t max_len, const char *src) {
    uint32_t i = 0u;
    while (i + 1u < max_len && dst[i] != '\0') i++;
    uint32_t j = 0u;
    while (i + 1u < max_len && src[j] != '\0') dst[i++] = src[j++];
    dst[i] = '\0';
}

/* Safe battery mV estimate using Bandai getter (Q16.16 volts) */
static uint32_t prog_batt_mv(const EcoConfig *c) {
    if (!c->fn_batt_get) return 0u;
    uint32_t v = ((u32_void_fn)c->fn_batt_get)();
    return (v * 1000u) >> 16;
}

#endif /* ECO_PROG_COMMON_H */
