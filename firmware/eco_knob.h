/*
 * PARAKNOB — CNC Tactile Mac Rotary Controller & Analog VU Meter (State 0xC28)
 *
 * Bespoke Aesthetic: Machined Anodized Silver Studio Knob + Warm-Amber Twin VU Meters
 *   - KNOB Mode : Giant brushed-aluminum rotary dial w/ 16 radial ticks, glowing value arc,
 *                 rotating pointer dot and 2x numeric readout
 *   - VU Mode   : Classic backlit cream/amber twin analog VU needles (L / R) w/ red +dB zone
 *   - Protocol  : PKB1 (COBS + CRC-16/CCITT-FALSE over UART1 0x4000B000, 3.3 V TTL ONLY)
 *   - Restores UART1 registers cleanly on exit.
 *
 * Controls:
 *   - Dial  : turn value (0..100) and emit live PKB_EVT delta back to Mac host
 *   - Click : trigger press/mute/play action (PKB_EVT edge)
 *   - B     : toggle KNOB <-> VU METERS view
 *   - C     : restore UART1 & exit to PROGRAMS
 */
#ifndef ECO_KNOB_H
#define ECO_KNOB_H

#include <stdint.h>

#define PKB_VER          0x01u
#define PKB_STATE        0x20u
#define PKB_EVT          0xA0u

#define PKB_RX_CAP       192u
#define PKB_RAW_CAP      192u

#define KB_FACE          0xC618u /* anodized aluminum */
#define KB_CHASSIS       0x2104u /* dark gunmetal */
#define KB_RING          0x4208u /* bezel shadow */
#define KB_ACCENT        0xFB20u /* bright studio orange */
#define KB_VU_CREAM      0xF716u /* warm backlit amber paper */
#define KB_VU_RED        0xD000u /* +0..+3 dB zone */

typedef struct {
    EcoUartBackup uart_bak;
    uint8_t  rx_cobs[PKB_RX_CAP];
    uint8_t  rx_raw[PKB_RAW_CAP];
    uint8_t  tx_raw[32];
    uint8_t  tx_cobs[48];
    uint32_t rx_len;
    uint32_t rx_overflow;
    uint16_t tx_seq;
    uint16_t crc_errs;
    uint8_t  value;         /* 0..100 */
    uint8_t  vu_l;          /* 0..100 */
    uint8_t  vu_r;          /* 0..100 */
    uint8_t  vu_mode;       /* 0=KNOB, 1=VU */
    uint8_t  connected;
    uint8_t  muted;
    uint8_t  control;
    uint8_t  vu_valid;
    uint16_t last_rx;
    char     label[16];
} KnobArena;

_Static_assert(sizeof(KnobArena) <= PROG_ARENA_MAX, "KnobArena must fit inside 16 KiB arena");

static void pkb_send_evt(KnobArena *ka, int8_t delta, uint8_t edges) {
    uint8_t pl[4] = { 0u, ka->value, (uint8_t)delta, edges };
    eco_tmm_send(PKB_EVT, ka->tx_seq++, pl, sizeof(pl), ka->tx_raw, sizeof(ka->tx_raw), ka->tx_cobs, sizeof(ka->tx_cobs));
}

static void pkb_handle_frame(KnobArena *ka, uint32_t raw_len, uint16_t frame) {
    if (raw_len < 8u || ka->rx_raw[0] != PKB_VER) { ka->crc_errs++; return; }
    uint8_t typ = ka->rx_raw[1];
    uint16_t plen = (uint16_t)((uint16_t)ka->rx_raw[4] | ((uint16_t)ka->rx_raw[5] << 8));
    if ((uint32_t)plen + 8u != raw_len) { ka->crc_errs++; return; }
    uint16_t rx_crc = (uint16_t)((uint16_t)ka->rx_raw[6u + plen] | ((uint16_t)ka->rx_raw[7u + plen] << 8));
    if (rx_crc != eco_crc16_ccitt(ka->rx_raw, 6u + plen)) { ka->crc_errs++; return; }
    const uint8_t *pl = &ka->rx_raw[6];
    if (typ == PKB_STATE && plen >= 20u) {
        ka->connected = 1u;
        ka->last_rx = frame;
        ka->vu_valid = pl[2] <= 100u && pl[3] <= 100u;
        ka->control = plen >= 21u && (pl[20] & 2u);
        ka->muted = plen >= 21u && (pl[20] & 1u);
        ka->value = pl[1] > 100u ? 100u : pl[1];
        ka->vu_l = pl[2] > 100u ? 100u : pl[2];
        ka->vu_r = pl[3] > 100u ? 100u : pl[3];
        uint32_t i = 0u;
        for (; i < 15u && pl[4u + i]; ++i) ka->label[i] = (char)pl[4u + i];
        ka->label[i] = '\0';
    }
}

static uint32_t knob_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c); prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(KnobArena));
    if (!mem) return 0u;
    KnobArena *ka = (KnobArena *)(uintptr_t)mem;
    eco_uart1_open(&ka->uart_bak, 460800u);
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void knob_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    KnobArena *ka = (KnobArena *)(uintptr_t)ps->arena_ptr;
    if (ka) eco_uart1_close(&ka->uart_bak);
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void knob_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    KnobArena *ka = (KnobArena *)(uintptr_t)ps->arena_ptr;
    if (!ka) { knob_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { knob_app_exit(c, obj); return; }
    if (ka->connected && (uint16_t)(ps->frame_cnt - ka->last_rx) >= 160u) ka->connected = 0u;
    if (ka->connected) {
        if (fell & PIN_BIT_B) { ka->vu_mode ^= 1u; prog_sfx(c, 0u); }
        if (ka->control && (fell & PIN_BIT_DIAL_CLICK)) {
            pkb_send_evt(ka, 0, 8u);
            prog_sfx(c, 0u);
        }
        if (ka->control && dial != 0) {
            int8_t d = dial > 127 ? 127 : (dial < -128 ? -128 : (int8_t)dial);
            pkb_send_evt(ka, d, 0u);
            prog_sfx(c, 0u);
        }

    }

    uint32_t budget = 2048u;
    while (budget-- > 0u && eco_uart1_rx_ready()) {
        uint8_t b = eco_uart1_rx_get();
        if (b == 0u) {
            if (!ka->rx_overflow && ka->rx_len > 0u) {
                uint32_t rlen = eco_cobs_decode(ka->rx_cobs, ka->rx_len, ka->rx_raw, PKB_RAW_CAP);
                if (rlen > 0u) pkb_handle_frame(ka, rlen, ps->frame_cnt); else ka->crc_errs++;
            }
            ka->rx_len = 0u; ka->rx_overflow = 0u;
        } else if (ka->rx_len < PKB_RX_CAP) ka->rx_cobs[ka->rx_len++] = b;
        else ka->rx_overflow = 1u;
    }
    ps->frame_cnt++;
}

static void knob_draw_vu_meter(uint16_t *fb, int32_t y0, uint8_t level, const char *ch) {
    eco_fb_rectfill(fb, 6, y0, 121, y0 + 44, KB_VU_CREAM);
    eco_fb_rect(fb, 6, y0, 121, y0 + 44, KB_RING);
    eco_fb_rect(fb, 7, y0 + 1, 120, y0 + 43, 0x736Cu);
    /* Curved scale ticks (-20..+3 dB, red danger zone on right) */
    for (int i = 0; i <= 12; ++i) {
        int32_t tx = 16 + i * 8;
        int32_t dy = (i - 6) * (i - 6);
        int32_t ty = y0 + 10 + (dy / 4);
        uint16_t col = (i >= 9) ? KB_VU_RED : 0x2104u;
        eco_fb_rectfill(fb, tx, ty, tx + 1, ty + ((i % 3 == 0) ? 5 : 3), col);
    }
    prog_text5x7(fb, 11, y0 + 34, 0x2104u, 0u, 0u, ch);
    prog_text5x7(fb, 92, y0 + 34, KB_VU_RED, 0u, 0u, "VU");
    /* Pivoting analog needle */
    int32_t tip_x = 18 + ((int32_t)level * 92) / 100;
    int32_t norm = (int32_t)level - 50;
    int32_t tip_y = y0 + 11 + (norm * norm) / 280;
    prog_draw_line(fb, 64, y0 + 42, tip_x, tip_y, 0x1082u);
    eco_fb_rectfill(fb, 59, y0 + 40, 69, y0 + 43, 0x2104u);
}

static void knob_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    KnobArena *ka = (KnobArena *)(uintptr_t)ps->arena_ptr;
    if (!ka) return;
    if (!ka->connected) { prog_draw_disconnected(fb, "PARAKNOB"); return; }

    if (ka->vu_mode) {
        /* Vintage Analog Twin VU Meter Panel */
        prog_fill_screen(fb, 0x18E3u);
        prog_text5x7(fb, 8, 3, 0xE71Cu, 0u, 0u, "PARAKNOB");
        prog_text5x7(fb, 92, 3, P_COL_GREEN, 0u, 0u, "LIVE");
        if (ka->vu_valid) {
            knob_draw_vu_meter(fb, 16, ka->vu_l, "L");
            knob_draw_vu_meter(fb, 66, ka->vu_r, "R");
        } else prog_text5x7_center(fb, 59, P_COL_MUTED, "NO LEVEL DATA");
        prog_text5x7_center(fb, 116, 0xC618u, "B:KNOB  DL:VAL  C:EX");
        return;
    }

    /* CNC Machined Anodized Silver Rotary Knob Aesthetic */
    static const int8_t RX[16] = { -28,-32,-31,-26,-17,-6, 6,17,26,31,32,28,20,10, 0,-10 };
    static const int8_t RY[16] = {  18,  8, -4,-15,-24,-29,-29,-24,-15,-4, 8,18,26,30,31,30 };
    prog_fill_screen(fb, KB_CHASSIS);
    eco_fb_rect(fb, 3, 3, 124, 124, KB_RING);
    prog_text5x7(fb, 8, 7, 0xDEDBu, 0u, 0u, ka->label[0] ? ka->label : "VOLUME");

    const int32_t cx = 64, cy = 62;
    /* 12-segment value ring arc */
    int32_t lit = ((int32_t)ka->value * 12 + 50) / 100;
    for (int i = 0; i < 12; ++i) {
        int32_t tx = cx + RX[i], ty = cy + RY[i];
        uint16_t col = (i < lit) ? (ka->muted ? 0x6B4Du : KB_ACCENT) : 0x4208u;
        eco_fb_rectfill(fb, tx - 2, ty - 2, tx + 2, ty + 2, col);
    }
    /* Brushed aluminum machined cap */
    for (int dy = -22; dy <= 22; ++dy) for (int dx = -22; dx <= 22; ++dx) {
        int d2 = dx * dx + dy * dy;
        if (d2 <= 484) {
            uint16_t shade = (d2 > 380) ? 0x8410u : ((dy < -6) ? 0xEF5Du : KB_FACE);
            eco_fb_px(fb, cx + dx, cy + dy, shade);
        }
    }
    /* Rotating dimple dot */
    int32_t pi = ((int32_t)ka->value * 11) / 100;
    eco_fb_rectfill(fb, cx + (RX[pi] * 14) / 32 - 2, cy + (RY[pi] * 14) / 32 - 2,
                    cx + (RX[pi] * 14) / 32 + 2, cy + (RY[pi] * 14) / 32 + 2, ka->muted ? P_COL_RED : KB_ACCENT);

    /* Bold numeric readout below knob */
    char buf[12];
    if (ka->muted) {
        prog_text5x7_center(fb, 94, P_COL_RED, "MUTE");
    } else {
        prog_fmt_u32(buf, ka->value);
        prog_fmt_str_cat(buf, sizeof(buf), "%");
        prog_text5x7_s2(fb, ka->value == 100u ? 40 : (ka->value < 10u ? 52 : 46), 88, 0xFFFFu, buf);
    }
    prog_text5x7_center(fb, 113, 0x9CD3u, ka->control ? "B:VU  CLICK:MUTE" : "READ ONLY  B:VU");
}

#endif /* ECO_KNOB_H */
