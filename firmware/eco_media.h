/*
 * PARAMEDIA — Offline Video & Animated GIF Viewer (State 0xC20)
 *
 * Bespoke Aesthetic: Retro 35mm Pocket Cinema & CRT Filmstrip
 *   - Cinema letterbox bars with perforated 35mm filmstrip sprocket holes
 *   - Crisp frame counter (`F004/008`) & speed indicator (`0.5X / 1X / 2X`)
 *   - Click cycles view modes: HUD -> CRT SCANLINES -> CLEAN full-bleed
 *   - PMV1 delta-RLE + optional 256-color palette (`c->media_bank_va`) or 3 procedural clips
 */
#ifndef ECO_MEDIA_H
#define ECO_MEDIA_H

#include <stdint.h>

#define PMV1_MAGIC           0x31564D50u
#define PMV_MAX_CLIPS        8u

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint16_t clip_count;
    uint16_t reserved;
    uint32_t off_clips;
} PmvBankHdr;

typedef struct __attribute__((packed)) {
    char     name[12];
    uint8_t  fps;
    uint8_t  mode;
    uint16_t frame_count;
    uint32_t off_palette;
    uint32_t off_frame_tbl;
} PmvClip;

typedef struct {
    uint32_t bank_va;
    uint16_t clip_count, clip_idx, cur_frame, decoded_frame, frame_count, tick_acc;
    uint8_t  playing, loop, speed_idx, hud_mode, need_clear; /* hud_mode: 0=CINEMA,1=SCANLINE,2=CLEAN */
    uint8_t  pad[3];
} MediaArena;

_Static_assert(sizeof(MediaArena) <= PROG_ARENA_MAX, "MediaArena must fit inside 16 KiB arena");

static const PmvClip *pmv_get_clip(const MediaArena *ma, uint16_t idx) {
    if (!ma->bank_va) return 0;
    const PmvBankHdr *bh = (const PmvBankHdr *)(uintptr_t)ma->bank_va;
    if (bh->magic != PMV1_MAGIC || idx >= bh->clip_count) return 0;
    return ((const PmvClip *)(uintptr_t)(ma->bank_va + bh->off_clips)) + idx;
}

static inline uint16_t pmv_rd_u16le(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void pmv_decode_frame(const MediaArena *ma, uint16_t *fb, const PmvClip *cl, uint16_t fidx) {
    const uint32_t *ftbl = (const uint32_t *)(uintptr_t)(ma->bank_va + cl->off_frame_tbl);
    const uint8_t *src = (const uint8_t *)(uintptr_t)(ma->bank_va + ftbl[fidx]);
    const uint16_t *pal = (cl->mode == 0u) ? (const uint16_t *)(uintptr_t)(ma->bank_va + cl->off_palette) : 0;
    uint32_t px = 0u;
    const uint32_t total = 128u * 128u;
    while (px < total) {
        uint8_t op = *src++;
        if (op < 0x80u) px += (uint32_t)op + 1u;
        else if (op < 0xC0u) {
            uint32_t run = (uint32_t)(op & 0x3Fu) + 1u;
            uint16_t col = (cl->mode == 0u) ? pal[*src++] : pmv_rd_u16le(src);
            if (cl->mode != 0u) src += 2u;
            while (run-- > 0u && px < total) fb[px++] = col;
        } else {
            uint32_t lit = (uint32_t)(op & 0x3Fu) + 1u;
            while (lit-- > 0u && px < total) {
                fb[px++] = (cl->mode == 0u) ? pal[*src++] : pmv_rd_u16le(src);
                if (cl->mode != 0u) src += 2u;
            }
        }
    }
}

static void pmv_draw_builtin(uint16_t *fb, uint16_t clip_idx, uint16_t frame) {
    if (clip_idx == 0u) {
        int32_t cx = 64 + (((int32_t)(frame * 5u % 96u) < 48) ? (int32_t)(frame * 5u % 48u) - 24 : 24 - (int32_t)(frame * 5u % 48u));
        int32_t cy = 48;
        for (int32_t y = 0; y < 128; ++y) {
            uint16_t *row = fb + y * 128;
            for (int32_t x = 0; x < 128; ++x) {
                if (y < 78) {
                    int32_t dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy;
                    if (d2 < 361 && ((y & 3u) != 1u || y < 44)) row[x] = (y < 42) ? P_COL_GOLD : ((y < 54) ? P_COL_ORANGE : P_COL_PINK);
                    else row[x] = (uint16_t)((((uint32_t)y >> 3) << 11) | (1u << 5) | (6u + ((uint32_t)y >> 4)));
                } else {
                    uint32_t g = (((uint32_t)(y - 78 + (frame & 7u)) & 7u) == 0u) || (((uint32_t)(x + y) & 15u) == 0u);
                    row[x] = g ? P_COL_PINK : 0x0822u;
                }
            }
        }
    } else if (clip_idx == 1u) {
        static const uint16_t BARS[8] = { 0xFFFFu,0xFFE0u,0x07FFu,0x07E0u,0xF81Fu,0xF800u,0x001Fu,0x0000u };
        uint32_t shift = (uint32_t)frame * 4u;
        for (uint32_t y = 0u; y < 128u; ++y) for (uint32_t x = 0u; x < 128u; ++x)
            fb[y * 128u + x] = (y < 96u) ? BARS[((x + shift) >> 4) & 7u] : ((((x + y + shift) & 8u) != 0u) ? 0x2104u : 0xC618u);
    } else {
        prog_fill_screen(fb, P_COL_BLACK);
        for (uint32_t i = 0u; i < 32u; ++i) {
            uint32_t seed = (i + 1u) * 2654435761u;
            int32_t sx = (int32_t)((seed >> 24) & 127u) - 64, sy = (int32_t)((seed >> 16) & 127u) - 64;
            int32_t z = (int32_t)(((i * 9u + frame * 3u) & 31u) + 1u);
            eco_fb_px(fb, 64 + (sx * z) / 20, 64 + (sy * z) / 20, z > 20 ? P_COL_WHITE : P_COL_CYAN);
        }
    }
}

static void media_select_clip(MediaArena *ma, uint16_t idx) {
    if (!ma->clip_count) return;
    ma->clip_idx = (uint16_t)(idx % ma->clip_count);
    ma->cur_frame = 0u; ma->decoded_frame = 0xFFFFu; ma->tick_acc = 0u;
    const PmvClip *cl = pmv_get_clip(ma, ma->clip_idx);
    ma->frame_count = cl ? cl->frame_count : 60u;
}

static uint32_t media_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c); prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(MediaArena));
    if (!mem) return 0u;
    MediaArena *ma = (MediaArena *)(uintptr_t)mem;
    ma->bank_va = c->media_bank_va;
    if (ma->bank_va) {
        const PmvBankHdr *bh = (const PmvBankHdr *)(uintptr_t)ma->bank_va;
        if (bh->magic == PMV1_MAGIC && bh->clip_count > 0u) ma->clip_count = bh->clip_count > PMV_MAX_CLIPS ? PMV_MAX_CLIPS : bh->clip_count;
        else ma->bank_va = 0u;
    }
    if (!ma->bank_va) ma->clip_count = 3u;
    ma->playing = 1u; ma->loop = 1u; ma->speed_idx = 1u; ma->hud_mode = 0u;
    media_select_clip(ma, 0u);
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void media_app_exit(const EcoConfig *c, uint32_t *obj) {
    prog_arena_free(c, prog_sc(c), 0u); prog_exit_to_menu(c, obj);
}

static void media_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    MediaArena *ma = (MediaArena *)(uintptr_t)ps->arena_ptr;
    if (!ma) { media_app_exit(c, obj); return; }
    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { media_app_exit(c, obj); return; }
    if (fell & PIN_BIT_A) { ma->playing ^= 1u; prog_sfx(c, 0u); }
    if (fell & PIN_BIT_B) { ma->speed_idx = (uint8_t)((ma->speed_idx + 1u) % 3u); prog_sfx(c, 0u); }
    if (fell & PIN_BIT_DIAL_CLICK) { ma->hud_mode = (uint8_t)((ma->hud_mode + 1u) % 3u); prog_sfx(c, 0u); }
    if (dial != 0) {
        if (!ma->playing) {
            int32_t nf = ((int32_t)ma->cur_frame + dial) % (int32_t)(ma->frame_count ? ma->frame_count : 1u);
            if (nf < 0) nf += (int32_t)ma->frame_count; ma->cur_frame = (uint16_t)nf;
        } else {
            int32_t nc = ((int32_t)ma->clip_idx + dial) % (int32_t)ma->clip_count;
            if (nc < 0) nc += (int32_t)ma->clip_count; media_select_clip(ma, (uint16_t)nc);
        }
        prog_sfx(c, 0u);
    }
    if (ma->playing && ma->frame_count > 1u) {
        uint32_t step = (ma->speed_idx == 0u) ? 1u : (ma->speed_idx == 1u ? 2u : 4u);
        ma->tick_acc = (uint16_t)(ma->tick_acc + step);
        if (ma->tick_acc >= 2u) {
            ma->tick_acc = 0u;
            uint16_t next = (uint16_t)(ma->cur_frame + 1u);
            if (next >= ma->frame_count) next = ma->loop ? 0u : (uint16_t)(ma->frame_count - 1u);
            ma->cur_frame = next;
        }
    }
    ps->frame_cnt++;
}

static void media_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    MediaArena *ma = (MediaArena *)(uintptr_t)ps->arena_ptr;
    if (!ma) return;

    if (ma->bank_va) {
        const PmvClip *cl = pmv_get_clip(ma, ma->clip_idx);
        if (cl) {
            /* Reconstruct the selected frame even when paused. Stock clears
             * the buffer, and the HUD must never feed into the next delta. */
            const PmvBankHdr *bank = (const PmvBankHdr *)(uintptr_t)ma->bank_va;
            uint32_t start = bank->reserved == 4u ? ma->cur_frame & ~3u : 0u;
            prog_fill_screen(fb, P_COL_BLACK);
            for (uint32_t f = start; f <= ma->cur_frame; ++f)
                pmv_decode_frame(ma, fb, cl, (uint16_t)f);
            ma->decoded_frame = ma->cur_frame;
        }
    } else pmv_draw_builtin(fb, ma->clip_idx, ma->cur_frame);

    /* Authentic CRT Scanline mode (hud_mode == 1) */
    if (ma->hud_mode == 1u) {
        for (uint32_t y = 13u; y < 115u; y += 2u) {
            uint16_t *row = fb + y * 128u;
            for (uint32_t x = 0u; x < 128u; ++x) row[x] = (uint16_t)((row[x] >> 1) & 0x7BEFu);
        }
    }

    if (ma->hud_mode != 2u) {
        static const char BI_NAMES[3][10] = { "NEON SUN", "SMPTE BAR", "STARFIELD" };
        static const char SPD_LBL[3][5] = { "0.5X", "1X", "2X" };
        const PmvClip *cl = pmv_get_clip(ma, ma->clip_idx);
        /* 35mm filmstrip cinema letterbox + sprocket holes */
        eco_fb_rectfill(fb, 0, 0, 127, 11, P_COL_BLACK);
        eco_fb_rectfill(fb, 0, 116, 127, 127, P_COL_BLACK);
        for (int32_t x = 3; x < 125; x += 10) {
            eco_fb_rectfill(fb, x, 1, x + 4, 2, 0x39E7u);
            eco_fb_rectfill(fb, x, 125, x + 4, 126, 0x39E7u);
        }
        prog_text5x7(fb, 3, 4, P_COL_GOLD, 0u, 0u, cl ? cl->name : BI_NAMES[ma->clip_idx % 3u]);
        prog_text5x7(fb, 100, 4, ma->playing ? P_COL_GREEN : P_COL_ORANGE, 0u, 0u, SPD_LBL[ma->speed_idx]);

        /* Play/Pause geometric icon + film frame counter */
        if (ma->playing) {
            for (int i = 0; i < 4; ++i) eco_fb_rectfill(fb, 4 + i, 117 + i / 2, 4 + i, 122 - i / 2, P_COL_GOLD);
        } else {
            eco_fb_rectfill(fb, 4, 117, 5, 122, P_COL_ORANGE); eco_fb_rectfill(fb, 7, 117, 8, 122, P_COL_ORANGE);
        }
        eco_fb_rectfill(fb, 13, 119, 86, 120, 0x3186u);
        int32_t px = 13 + (int32_t)((73u * (ma->cur_frame + 1u)) / (ma->frame_count ? ma->frame_count : 1u));
        eco_fb_rectfill(fb, 13, 119, px, 120, P_COL_GOLD);
        char fc[12]; prog_fmt_u32_pad(fc, ma->cur_frame + 1u, 2u, '0');
        prog_fmt_str_cat(fc, sizeof(fc), "/");
        char tot[6]; prog_fmt_u32_pad(tot, ma->frame_count, 2u, '0');
        prog_fmt_str_cat(fc, sizeof(fc), tot);
        prog_text5x7(fb, 92, 116, 0xDEDBu, 0u, 0u, fc);
    }
}

#endif /* ECO_MEDIA_H */