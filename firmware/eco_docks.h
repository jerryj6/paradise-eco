/*
 * PARADOCKS — Live Mac Desk Companion over UART1 (State 0xC10)
 *
 * Bespoke Aesthetic: Pure-Black OLED Braun / Teenage-Engineering Desk Object
 *   - True #0000 OLED canvas with warm amber (#FCA0) dial accents & hairline dividers
 *   - Minimalist top pill-dot carousel (`● ○ ○`) instead of boxy tabs
 *   - MEDIA : 48x48 cover art + animated 7-bar audio equalizer + hairline scrubber w/ dot
 *   - SYS   : Giant 2x desk clock (`16:45`) + 3 circular ring gauges (CPU/RAM/BAT) + CI line
 *   - AGENT : Breathing amber status diamond + crisp word-wrapped prompt + pill buttons
 */
#ifndef ECO_DOCKS_H
#define ECO_DOCKS_H

#include <stdint.h>

#define PDK_VER              0x01u
#define PDK_SYS_STATS        0x10u
#define PDK_NOW_PLAYING      0x11u
#define PDK_ART_CHUNK        0x12u
#define PDK_CI_STATUS        0x13u
#define PDK_AGENT_PROMPT     0x14u
#define PDK_ACTION           0x90u

#define PDK_ACT_PLAY_PAUSE   1u
#define PDK_ACT_NEXT         2u
#define PDK_ACT_APPROVE      3u
#define PDK_ACT_DENY         4u
#define PDK_ACT_REFRESH      5u

#define PDK_ART_SZ           48u
#define PDK_ART_PIXELS       (PDK_ART_SZ * PDK_ART_SZ)
#define PDK_RX_CAP           512u
#define PDK_RAW_CAP          512u

#define DK_BLACK             0x0000u
#define DK_HAIR              0x2104u
#define DK_AMBER             0xFCA0u
#define DK_CREAM             0xF7BEu
#define DK_DIM               0x6B4Du
#define DK_GREEN             0x272Au
#define DK_CYAN              0x2EBDu
#define DK_RED               0xF989u

typedef struct {
    EcoUartBackup uart_bak;
    uint16_t art[PDK_ART_PIXELS];
    uint8_t  rx_cobs[PDK_RX_CAP];
    uint8_t  rx_raw[PDK_RAW_CAP];
    uint8_t  tx_raw[32];
    uint8_t  tx_cobs[48];
    uint32_t rx_len;
    uint32_t rx_overflow;
    uint16_t tx_seq;
    uint16_t crc_errs;

    uint8_t  cpu_pct, ram_pct, batt_pct, sys_flags;
    uint8_t  hour, minute;
    uint16_t mtg_mins;
    char     mtg_title[20];

    uint8_t  playing, progress;
    char     track[24];
    char     artist[20];

    uint8_t  ci_status;
    char     ci_branch[16];
    char     ci_label[20];

    uint8_t  agent_waiting, agent_sev;
    char     agent_title[20];
    char     agent_summary[36];

    uint8_t  tab, connected, last_act, art_valid, alert_flash;
    uint8_t  media_valid;
    uint16_t last_rx;
} DocksArena;

_Static_assert(sizeof(DocksArena) <= PROG_ARENA_MAX, "DocksArena must fit inside 16 KiB arena");

static void pdk_copy_cstr(char *dst, uint32_t dst_sz, const uint8_t *src, uint32_t src_sz) {
    uint32_t n = (src_sz < dst_sz - 1u) ? src_sz : (dst_sz - 1u);
    uint32_t i = 0u;
    for (; i < n && src[i] != 0u; ++i) dst[i] = (char)src[i];
    dst[i] = '\0';
}

static void pdk_send_action(DocksArena *da, uint8_t action, int8_t arg) {
    uint8_t pl[4] = { action, (uint8_t)arg, da->tab, 0u };
    da->last_act = action;
    eco_tmm_send(PDK_ACTION, da->tx_seq++, pl, sizeof(pl), da->tx_raw, sizeof(da->tx_raw), da->tx_cobs, sizeof(da->tx_cobs));
}

/* Crisp integer circular arc/ring gauge (Braun industrial instrument look!) */
static void pdk_draw_ring_gauge(uint16_t *fb, int32_t cx, int32_t cy, int32_t pct, uint16_t col, const char *lbl) {
    static const int8_t GX[16] = { 0, 5, 9, 12, 13, 12, 9, 5, 0, -5, -9, -12, -13, -12, -9, -5 };
    static const int8_t GY[16] = { -13,-12,-9,-5, 0, 5, 9, 12, 13, 12, 9, 5, 0, -5, -9, -12 };
    int32_t lit = (pct * 16 + 50) / 100;
    if (lit > 16) lit = 16;
    for (int i = 0; i < 16; ++i) {
        int32_t px = cx + GX[i], py = cy + GY[i];
        eco_fb_rectfill(fb, px - 1, py - 1, px + 1, py + 1, i < lit ? col : DK_HAIR);
    }
    char buf[8]; prog_fmt_u32(buf, (uint32_t)pct);
    int32_t w = (buf[1] ? (buf[2] ? 17 : 11) : 5);
    prog_text5x7(fb, cx - w / 2, cy - 3, DK_CREAM, 0u, 0u, buf);
    prog_text5x7(fb, cx - 8, cy + 17, DK_DIM, 0u, 0u, lbl);
}

static void pdk_handle_frame(const EcoConfig *c, DocksArena *da, uint32_t raw_len) {
    if (raw_len < 8u || da->rx_raw[0] != PDK_VER) { da->crc_errs++; return; }
    uint8_t typ = da->rx_raw[1];
    uint16_t plen = (uint16_t)((uint16_t)da->rx_raw[4] | ((uint16_t)da->rx_raw[5] << 8));
    if ((uint32_t)plen + 8u != raw_len) { da->crc_errs++; return; }
    uint16_t rx_crc = (uint16_t)((uint16_t)da->rx_raw[6u + plen] | ((uint16_t)da->rx_raw[7u + plen] << 8));
    if (rx_crc != eco_crc16_ccitt(da->rx_raw, 6u + plen)) { da->crc_errs++; return; }
    const uint8_t *pl = &da->rx_raw[6];
    if (typ == PDK_SYS_STATS && plen >= 28u) {
        da->connected = 1u;
        da->last_rx = prog_sc(c)->frame_cnt;
        da->cpu_pct = pl[0]; da->ram_pct = pl[1]; da->batt_pct = pl[2]; da->sys_flags = pl[3];
        da->hour = pl[4]; da->minute = pl[5];
        da->mtg_mins = (uint16_t)((uint16_t)pl[6] | ((uint16_t)pl[7] << 8));
        pdk_copy_cstr(da->mtg_title, sizeof(da->mtg_title), &pl[8], 20u);
    } else if (typ == PDK_NOW_PLAYING && plen >= 48u) {
        da->media_valid = 1u;
        da->playing = !!pl[0]; da->progress = pl[1] > 100u ? 100u : pl[1];
        pdk_copy_cstr(da->track, sizeof(da->track), &pl[4], 24u);
        pdk_copy_cstr(da->artist, sizeof(da->artist), &pl[28], 20u);
    } else if (typ == PDK_ART_CHUNK && plen >= 4u) {
        uint32_t off = (uint32_t)((uint16_t)pl[0] | ((uint16_t)pl[1] << 8));
        uint32_t clen = (uint32_t)((uint16_t)pl[2] | ((uint16_t)pl[3] << 8));
        if (off + clen <= PDK_ART_PIXELS * 2u && 4u + clen <= plen) {
            uint8_t *dst = (uint8_t *)da->art;
            for (uint32_t i = 0u; i < clen; ++i) dst[off + i] = pl[4u + i];
            da->art_valid = 1u;
        }
    } else if (typ == PDK_CI_STATUS && plen >= 38u) {
        da->ci_status = pl[0];
        pdk_copy_cstr(da->ci_branch, sizeof(da->ci_branch), &pl[2], 16u);
        pdk_copy_cstr(da->ci_label, sizeof(da->ci_label), &pl[18], 20u);
    } else if (typ == PDK_AGENT_PROMPT && plen >= 58u) {
        uint8_t prev = da->agent_waiting;
        da->agent_waiting = pl[0]; da->agent_sev = pl[1];
        pdk_copy_cstr(da->agent_title, sizeof(da->agent_title), &pl[2], 20u);
        pdk_copy_cstr(da->agent_summary, sizeof(da->agent_summary), &pl[22], 36u);
        if (da->agent_waiting && !prev) { da->tab = 2u; da->alert_flash = 12u; prog_sfx(c, 0u); }
    }
}

static uint32_t docks_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c); prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(DocksArena));
    if (!mem) return 0u;
    DocksArena *da = (DocksArena *)(uintptr_t)mem;
    eco_uart1_open(&da->uart_bak, 460800u);
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void docks_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    DocksArena *da = (DocksArena *)(uintptr_t)ps->arena_ptr;
    if (da) eco_uart1_close(&da->uart_bak);
    prog_arena_free(c, ps, 0u); prog_exit_to_menu(c, obj);
}

static void docks_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    DocksArena *da = (DocksArena *)(uintptr_t)ps->arena_ptr;
    if (!da) { docks_app_exit(c, obj); return; }
    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (dial != 0) {
        int32_t nt = ((int32_t)da->tab + dial) % 3; if (nt < 0) nt += 3;
        da->tab = (uint8_t)nt; prog_sfx(c, 0u);
    }
    if (da->connected && (uint16_t)(ps->frame_cnt - da->last_rx) >= 160u) {
        da->connected = 0u;
        da->agent_waiting = 0u;
        da->media_valid = 0u;
        da->art_valid = 0u;
        da->ci_status = 0u;
    }
    if (da->connected && da->tab == 2u && da->agent_waiting) {
        if (fell & PIN_BIT_B) {
            pdk_send_action(da, PDK_ACT_APPROVE, 1);
            da->agent_waiting = 0u;
            pdk_copy_cstr(da->agent_title, sizeof(da->agent_title), (const uint8_t *)"REPLY SENT", 10u);
        } else if (fell & PIN_BIT_C) {
            pdk_send_action(da, PDK_ACT_DENY, 0);
            da->agent_waiting = 0u;
            pdk_copy_cstr(da->agent_title, sizeof(da->agent_title), (const uint8_t *)"REPLY SENT", 10u);
            return;
        }
    } else if (fell & PIN_BIT_C) { docks_app_exit(c, obj); return; }
    if (da->connected && da->tab == 0u && da->media_valid) {
        if (fell & PIN_BIT_A) pdk_send_action(da, PDK_ACT_PLAY_PAUSE, (int8_t)!da->playing);
        if (fell & PIN_BIT_B) pdk_send_action(da, PDK_ACT_NEXT, 1);
    }
    uint32_t budget = 4096u;
    while (budget-- > 0u && eco_uart1_rx_ready()) {
        uint8_t b = eco_uart1_rx_get();
        if (b == 0u) {
            if (!da->rx_overflow && da->rx_len > 0u) {
                uint32_t rlen = eco_cobs_decode(da->rx_cobs, da->rx_len, da->rx_raw, PDK_RAW_CAP);
                if (rlen > 0u) pdk_handle_frame(c, da, rlen); else da->crc_errs++;
            }
            da->rx_len = 0u; da->rx_overflow = 0u;
        } else if (da->rx_len < PDK_RX_CAP) da->rx_cobs[da->rx_len++] = b;
        else da->rx_overflow = 1u;
    }
    if (da->alert_flash > 0u) da->alert_flash--;
    ps->frame_cnt++;
}

static void docks_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    DocksArena *da = (DocksArena *)(uintptr_t)ps->arena_ptr;
    prog_fill_screen(fb, DK_BLACK);
    if (!da) return;
    if (!da->connected) { prog_draw_disconnected(fb, "PARADOCKS"); return; }
    if (da->sys_flags & 0x80u) prog_text5x7(fb, 94, 13, DK_AMBER, 0u, 0u, "DEMO");

    /* Minimalist Braun OLED top dot indicator (no boxy tab bar!) */
    for (int i = 0; i < 3; ++i) {
        int32_t dx = 52 + i * 11;
        uint16_t col = (i == da->tab) ? DK_AMBER : ((i == 2 && da->agent_waiting) ? P_COL_GOLD : DK_HAIR);
        if (i == da->tab) eco_fb_rectfill(fb, dx - 3, 4, dx + 3, 6, col);
        else eco_fb_rectfill(fb, dx - 1, 4, dx + 1, 6, col);
    }
    /* Tiny live status dot top-left */
    eco_fb_rectfill(fb, 6, 4, 8, 6, da->connected ? DK_GREEN : DK_DIM);

    char clk[10];
    prog_fmt_u32_pad(clk, da->hour, 2u, '0'); prog_fmt_str_cat(clk, sizeof(clk), ":");
    char mb[6]; prog_fmt_u32_pad(mb, da->minute, 2u, '0'); prog_fmt_str_cat(clk, sizeof(clk), mb);

    if (da->tab == 0u) {
        if (!da->media_valid) {
            prog_text5x7_center(fb, 53, DK_DIM, "NO MEDIA DATA");
            prog_draw_footer(fb, "DIAL TABS   C BACK");
            return;
        }
        prog_text5x7(fb, 94, 2, DK_DIM, 0u, 0u, clk);
        /* Floating 48x48 art */
        eco_fb_rect(fb, 7, 17, 56, 66, DK_HAIR);
        for (uint32_t y = 0u; da->art_valid && y < PDK_ART_SZ; ++y) {
            uint16_t *row = fb + (18u + y) * 128u + 8u;
            const uint16_t *src = &da->art[y * PDK_ART_SZ];
            for (uint32_t x = 0u; x < PDK_ART_SZ; ++x) row[x] = src[x];
        }
        prog_text5x7(fb, 66, 22, da->playing ? DK_AMBER : DK_DIM, 0u, 0u, da->playing ? "ON AIR" : "PAUSED");
        prog_text_fit(fb, 8, 76, DK_CREAM, da->track, 19u);
        prog_text_fit(fb, 8, 87, DK_DIM, da->artist, 19u);
        /* Thin hairline scrub bar with glowing amber dot */
        eco_fb_rectfill(fb, 8, 103, 119, 104, DK_HAIR);
        int32_t px = 8 + (int32_t)((111u * da->progress) / 100u);
        eco_fb_rectfill(fb, 8, 103, px, 104, DK_AMBER);
        eco_fb_rectfill(fb, px - 2, 101, px + 2, 106, DK_CREAM);
        prog_text5x7(fb, 8, 115, DK_DIM, 0u, 0u, "A:PLAY  B:NEXT  DL");
    } else if (da->tab == 1u) {
        /* Giant 2x desk clock + 3 circular Braun instrument gauges! */
        prog_text5x7_s2(fb, 34, 15, DK_CREAM, clk);
        eco_fb_rectfill(fb, 16, 33, 111, 33, DK_HAIR);
        pdk_draw_ring_gauge(fb, 24, 56, da->cpu_pct, DK_CYAN, "CPU");
        pdk_draw_ring_gauge(fb, 64, 56, da->ram_pct, DK_AMBER, "RAM");
        if (da->batt_pct <= 100u) pdk_draw_ring_gauge(fb, 104, 56, da->batt_pct, da->batt_pct < 25u ? DK_RED : DK_GREEN, "BAT");
        else prog_text5x7(fb, 96, 53, DK_DIM, 0u, 0u, "--");
        eco_fb_rectfill(fb, 8, 86, 119, 86, DK_HAIR);
        prog_text_fit(fb, 8, 92, DK_AMBER, da->mtg_title, 15u);
        char b[10]; prog_fmt_u32(b, da->mtg_mins); prog_fmt_str_cat(b, sizeof(b), "m");
        if (da->mtg_title[0]) prog_text5x7(fb, 102, 92, DK_CREAM, 0u, 0u, b);
        uint16_t ci_col = da->ci_status == 2u ? DK_GREEN : (da->ci_status == 3u ? DK_RED : DK_AMBER);
        if (da->ci_status) {
            eco_fb_rectfill(fb, 8, 105, 11, 111, ci_col);
            prog_text5x7(fb, 16, 105, ci_col, 0u, 0u, da->ci_status == 2u ? "PASS" : (da->ci_status == 3u ? "FAIL" : "RUN"));
            prog_text_fit(fb, 48, 105, DK_DIM, da->ci_branch, 12u);
        }
        prog_text5x7(fb, 8, 118, DK_DIM, 0u, 0u, "A:SYNC  DL:VIEW  C");
    } else {
        /* Glowing amber approval card */
        uint16_t ring = da->agent_waiting ? ((da->alert_flash & 2u) ? DK_CREAM : DK_AMBER) : DK_HAIR;
        eco_fb_rectfill(fb, 60, 16, 67, 23, da->agent_waiting ? DK_AMBER : DK_GREEN);
        prog_char5x7(fb, 62, 16, da->agent_waiting ? '!' : '*', DK_BLACK, 0u, 0u);
        eco_fb_rect(fb, 6, 28, 121, 90, ring);
        prog_text5x7_center(fb, 34, da->agent_waiting ? DK_AMBER : DK_GREEN,
                            da->agent_waiting ? "APPROVAL GATE" : "NO REQUEST");
        prog_text5x7_center(fb, 48, DK_CREAM, da->agent_title);
        const char *sp = da->agent_summary; int32_t line = 0;
        while (*sp && line < 2) {
            while (*sp == ' ') sp++;
            int32_t len = 0, lsp = -1;
            while (len < 18 && sp[len]) { if (sp[len] == ' ') lsp = len; len++; }
            int32_t take = (!sp[len] || lsp <= 0) ? len : lsp;
            for (int32_t k = 0; k < take; ++k) prog_char5x7(fb, 10 + k * 6, 63 + line * 10, sp[k], DK_DIM, 0u, 0u);
            sp += take; if (*sp == ' ') sp++; line++;
        }
        if (da->agent_waiting) {
            eco_fb_rectfill(fb, 6, 97, 60, 113, DK_GREEN); prog_text5x7(fb, 12, 102, DK_BLACK, 0u, 0u, "B:ALLOW");
            eco_fb_rectfill(fb, 67, 97, 121, 113, DK_RED); prog_text5x7(fb, 76, 102, DK_CREAM, 0u, 0u, "C:DENY");
        } else {
            prog_text5x7_center(fb, 110, DK_DIM, "DL:TAB  C:EXIT");
        }
    }
}

#endif /* ECO_DOCKS_H */