/*
 * PARACHIRP — Zero-Cable Acoustic 4-FSK Data Modem & Chromatic Tuner (State 0xBE8)
 *
 * Repurposes the stock Tamagotchi Paradise piezo buzzer (CT32B7 @ 0x40007000,
 * 72 MHz / (PR+1) / MR3, verified against Capybara timers.rs) to beam
 * CRC-8-protected data packets straight through the air to any laptop/phone mic!
 *
 * 4-FSK Modulation (piezo sweet-spot, zero 2nd-harmonic collisions in band):
 *   - sym 00 : 1800 Hz (MR3 = 40000)
 *   - sym 01 : 2200 Hz (MR3 = 32727)
 *   - sym 10 : 2600 Hz (MR3 = 27692)
 *   - sym 11 : 3000 Hz (MR3 = 24000)
 *   - Sync   : 3000 Hz start marker after alternating 1800/2600 preamble
 *   - Frame  : [0xA5][0x5A]['C'][LEN<=16][PAYLOAD...][CRC8-poly0x07]
 *
 * Controls:
 *   - Dial turn : select beacon slot (TX view) or semitone C4..C6 (TUNER view)
 *   - A         : transmit chirp burst (TX) or toggle continuous tone (TUNER)
 *   - B         : toggle ROBUST/FAST speed (TX) or switch TX <-> TUNER view
 *   - Dial click: switch TX <-> TUNER view
 *   - C         : silence buzzer, restore CT32B7 & exit to PROGRAMS
 */
#ifndef ECO_CHIRP_H
#define ECO_CHIRP_H

#include <stdint.h>

#define CHIRP_CT32B7_BASE   0x40007000u
#define CHIRP_TCR           (*(volatile uint32_t *)(CHIRP_CT32B7_BASE + 0x00u))
#define CHIRP_PR            (*(volatile uint32_t *)(CHIRP_CT32B7_BASE + 0x0Cu))
#define CHIRP_MR0           (*(volatile uint32_t *)(CHIRP_CT32B7_BASE + 0x18u))
#define CHIRP_MR3           (*(volatile uint32_t *)(CHIRP_CT32B7_BASE + 0x24u))
#define CHIRP_PWMC          (*(volatile uint32_t *)(CHIRP_CT32B7_BASE + 0x34u))

#define CHIRP_CLK_HZ        72000000u
#define CHIRP_MAX_SYMS      112u  /* up to 28 bytes * 4 symbols */

typedef struct {
    uint32_t bak_tcr, bak_pr, bak_mr0, bak_mr3, bak_pwmc;
    uint32_t cur_hz;
    uint8_t  syms[CHIRP_MAX_SYMS];
    uint8_t  sym_count;
    uint8_t  sym_idx;
    uint8_t  sym_ticks;
    uint8_t  ticks_per_sym;    /* 1 (~37ms FAST) or 2 (~74ms ROBUST) */
    uint8_t  tx_active;
    uint8_t  slot_idx;         /* 0..3 beacon slot */
    uint8_t  tuner_note;       /* 0..24 (C4..C6, 9=A4=440Hz) */
    uint8_t  tuner_on;
    uint8_t  tx_done_count;
    uint8_t  saved_bak;
    uint8_t  pad[2];
    char     msg_preview[20];
} ChirpState;

_Static_assert(sizeof(ChirpState) <= PROG_ARENA_MAX, "ChirpState must fit arena");

/* Exact CT32B7 PWM periods at 72 MHz (PR=0) for 1800, 2200, 2600, 3000 Hz */
static const uint16_t CHIRP_FSK_HZ[4] = { 1800u, 2200u, 2600u, 3000u };
/* C4..C6 equal-temperament frequencies (25 semitones, A4=440 Hz) */
static const uint16_t CHIRP_NOTES_HZ[25] = {
    262u, 277u, 294u, 311u, 330u, 349u, 370u, 392u, 415u, 440u, 466u, 494u,
    523u, 554u, 587u, 622u, 659u, 698u, 740u, 784u, 831u, 880u, 932u, 988u, 1047u
};

static uint8_t chirp_crc8(const uint8_t *data, uint32_t len) {
    uint8_t crc = 0x00u;
    for (uint32_t i = 0u; i < len; ++i) {
        crc ^= data[i];
        for (uint32_t b = 0u; b < 8u; ++b) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x07u) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static void chirp_tone_off(ChirpState *cs) {
    CHIRP_TCR  = 0u;
    CHIRP_PWMC = 0u;
    cs->cur_hz = 0u;
}

static void chirp_tone_hz(ChirpState *cs, uint32_t hz) {
    if (hz == 0u) { chirp_tone_off(cs); return; }
    uint32_t period = CHIRP_CLK_HZ / hz;
    if (period < 4u) period = 4u;
    CHIRP_TCR  = 2u;            /* reset counter */
    CHIRP_PR   = 0u;
    CHIRP_MR3  = period;
    CHIRP_MR0  = period >> 1;   /* 50% duty square wave for max fundamental power */
    CHIRP_PWMC = 1u;
    CHIRP_TCR  = 1u;            /* enable PWM */
    cs->cur_hz = hz;
}

static void chirp_encode_packet(ChirpState *cs, const char *text) {
    uint8_t frame[24];
    uint32_t plen = 0u;
    while (text[plen] != '\0' && plen < 16u) plen++;
    frame[0] = 0xA5u; /* alternating sync byte 1 (10 10 01 01) */
    frame[1] = 0x5Au; /* alternating sync byte 2 (01 01 10 10) */
    frame[2] = (uint8_t)'C';
    frame[3] = (uint8_t)plen;
    for (uint32_t i = 0u; i < plen; ++i) {
        frame[4u + i] = (uint8_t)text[i];
        cs->msg_preview[i] = text[i];
    }
    cs->msg_preview[plen] = '\0';
    frame[4u + plen] = chirp_crc8(frame + 2, 2u + plen);
    uint32_t total = 5u + plen;
    uint32_t ns = 0u;
    for (uint32_t i = 0u; i < total && (ns + 4u) <= CHIRP_MAX_SYMS; ++i) {
        uint8_t byte = frame[i];
        /* MSB-first 2-bit dibits */
        cs->syms[ns++] = (uint8_t)((byte >> 6) & 3u);
        cs->syms[ns++] = (uint8_t)((byte >> 4) & 3u);
        cs->syms[ns++] = (uint8_t)((byte >> 2) & 3u);
        cs->syms[ns++] = (uint8_t)(byte & 3u);
    }
    cs->sym_count = (uint8_t)ns;
}

static void chirp_build_slot_msg(const EcoConfig *c, ChirpState *cs, char out[17]) {
    if (cs->slot_idx == 0u) {
        const char *m = "PARACHIRP OK!";
        for (uint32_t i = 0u; m[i]; ++i) { out[i] = m[i]; out[i + 1u] = '\0'; }
    } else if (cs->slot_idx == 1u) {
        uint32_t mv = prog_batt_mv(c);
        out[0] = 'B'; out[1] = 'A'; out[2] = 'T'; out[3] = 'T'; out[4] = ':';
        char *p = prog_fmt_u32(out + 5, mv);
        *p++ = 'm'; *p++ = 'V'; *p = '\0';
    } else if (cs->slot_idx == 2u) {
        const char *m = "HELLO TAMA";
        for (uint32_t i = 0u; m[i]; ++i) { out[i] = m[i]; out[i + 1u] = '\0'; }
    } else {
        const char *m = "TAMAMINE 96MHZ";
        for (uint32_t i = 0u; m[i]; ++i) { out[i] = m[i]; out[i + 1u] = '\0'; }
    }
}

static uint32_t chirp_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(ChirpState));
    if (!mem) return 0u;
    ChirpState *cs = (ChirpState *)(uintptr_t)mem;
    cs->bak_tcr  = CHIRP_TCR;
    cs->bak_pr   = CHIRP_PR;
    cs->bak_mr0  = CHIRP_MR0;
    cs->bak_mr3  = CHIRP_MR3;
    cs->bak_pwmc = CHIRP_PWMC;
    cs->saved_bak = 1u;
    cs->ticks_per_sym = 2u; /* ROBUST default */
    cs->tuner_note = 9u;    /* A4 = 440 Hz */
    char tmp[17];
    chirp_build_slot_msg(c, cs, tmp);
    chirp_encode_packet(cs, tmp);
    ps->view = 0u;
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void chirp_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    if (ps->arena_ptr) {
        ChirpState *cs = (ChirpState *)(uintptr_t)ps->arena_ptr;
        chirp_tone_off(cs);
        if (cs->saved_bak) {
            CHIRP_PR   = cs->bak_pr;
            CHIRP_MR0  = cs->bak_mr0;
            CHIRP_MR3  = cs->bak_mr3;
            CHIRP_PWMC = cs->bak_pwmc;
            CHIRP_TCR  = cs->bak_tcr;
        }
    }
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void chirp_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    ChirpState *cs = (ChirpState *)(uintptr_t)ps->arena_ptr;
    if (!cs) { chirp_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { chirp_app_exit(c, obj); return; }

    if (dial != 0) {
        if (ps->view == 0u && !cs->tx_active) {
            int32_t sl = ((int32_t)cs->slot_idx + dial) % 4;
            if (sl < 0) sl += 4;
            cs->slot_idx = (uint8_t)sl;
            char tmp[17]; chirp_build_slot_msg(c, cs, tmp);
            chirp_encode_packet(cs, tmp);
        } else if (ps->view == 1u) {
            int32_t nt = (int32_t)cs->tuner_note + dial;
            if (nt < 0) nt = 0;
            if (nt > 24) nt = 24;
            cs->tuner_note = (uint8_t)nt;
            if (cs->tuner_on) chirp_tone_hz(cs, CHIRP_NOTES_HZ[cs->tuner_note]);
        }
    }
    if (fell & PIN_BIT_DIAL_CLICK) {
        chirp_tone_off(cs);
        cs->tx_active = 0u;
        cs->tuner_on = 0u;
        ps->view ^= 1u;
    }
    if (fell & PIN_BIT_B) {
        if (ps->view == 0u) {
            cs->ticks_per_sym = (cs->ticks_per_sym == 1u) ? 2u : 1u;
        } else {
            chirp_tone_off(cs); cs->tuner_on = 0u; ps->view = 0u;
        }
    }
    if (fell & PIN_BIT_A) {
        if (ps->view == 0u) {
            char tmp[17]; chirp_build_slot_msg(c, cs, tmp);
            chirp_encode_packet(cs, tmp);
            cs->sym_idx = 0u;
            cs->sym_ticks = 0u;
            cs->tx_active = 1u;
            chirp_tone_hz(cs, CHIRP_FSK_HZ[cs->syms[0] & 3u]);
        } else {
            cs->tuner_on ^= 1u;
            if (cs->tuner_on) chirp_tone_hz(cs, CHIRP_NOTES_HZ[cs->tuner_note]);
            else chirp_tone_off(cs);
        }
    }

    if (cs->tx_active) {
        cs->sym_ticks++;
        if (cs->sym_ticks >= cs->ticks_per_sym) {
            cs->sym_ticks = 0u;
            cs->sym_idx++;
            if (cs->sym_idx >= cs->sym_count) {
                chirp_tone_off(cs);
                cs->tx_active = 0u;
                cs->tx_done_count++;
            } else {
                chirp_tone_hz(cs, CHIRP_FSK_HZ[cs->syms[cs->sym_idx] & 3u]);
            }
        }
    }
    ps->frame_cnt++;
}

static void chirp_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    ChirpState *cs = (ChirpState *)(uintptr_t)ps->arena_ptr;
    prog_fill_screen(fb, P_COL_BG);
    if (!cs) { prog_draw_header(fb, "PARACHIRP", "ERR", P_COL_RED); return; }

    prog_draw_header(fb, "PARACHIRP", ps->view ? "TUNE" : "4FSK", cs->tx_active || cs->tuner_on ? P_COL_GREEN : P_COL_CYAN);
    char buf[28];

    if (ps->view == 0u) {
        /* Visual 4-carrier spectrum bar display */
        static const char flbl[4][5] = { "1.8K", "2.2K", "2.6K", "3.0K" };
        for (uint32_t i = 0u; i < 4u; ++i) {
            uint32_t active = (cs->cur_hz == CHIRP_FSK_HZ[i]);
            int32_t bx = 10 + (int32_t)(i * 28u);
            eco_fb_rectfill(fb, bx, 20, bx + 20, 56, P_COL_PANEL);
            eco_fb_rect(fb, bx, 20, bx + 20, 56, active ? P_COL_GREEN : P_COL_BORDER);
            int32_t bh = active ? 30 : 6;
            eco_fb_rectfill(fb, bx + 3, 54 - bh, bx + 17, 54, active ? P_COL_GREEN : P_COL_CYAN);
            eco_fb_text(fb, bx + 2, 59, active ? P_COL_GREEN : P_COL_MUTED, 1u, flbl[i]);
        }

        eco_fb_rectfill(fb, 4, 69, 123, 94, P_COL_PANEL);
        eco_fb_rect(fb, 4, 69, 123, 94, P_COL_BORDER);
        eco_fb_text(fb, 8, 73, P_COL_MUTED, 1u, cs->tx_active ? "BEAMING PACKET:" : "PAYLOAD SLOT:");
        prog_text5x7(fb, 8, 82, P_COL_GOLD, 0u, 0u, cs->msg_preview);

        prog_draw_hbar(fb, 4, 98, 120, 8, cs->tx_active ? cs->sym_idx : 0u, cs->sym_count ? cs->sym_count : 1u,
                       cs->tx_active ? P_COL_GREEN : P_COL_CYAN, P_COL_PANEL);

        buf[0] = '\0';
        prog_fmt_str_cat(buf, sizeof(buf), cs->ticks_per_sym == 1u ? "FAST  TX:" : "ROBUST TX:");
        char *p = buf; while (*p) p++;
        prog_fmt_u32(p, cs->tx_done_count);
        prog_text5x7(fb, 6, 108, P_COL_MUTED, 0u, 0u, buf);
        prog_draw_footer(fb, "A:BEAM B:SPD CLK:TUNE");
    } else {
        static const char names[12][3] = { "C","C#","D","D#","E","F","F#","G","G#","A","A#","B" };
        uint32_t oct = 4u + (cs->tuner_note / 12u);
        uint32_t ni = cs->tuner_note % 12u;
        buf[0] = '\0';
        prog_fmt_str_cat(buf, sizeof(buf), names[ni]);
        char *p = buf; while (*p) p++;
        *p++ = (char)('0' + oct); *p = '\0';
        prog_text5x7_center(fb, 26, P_COL_MUTED, "CT32B7 REF TONE");
        int32_t nw = (buf[1] != '\0' && buf[2] != '\0') ? 34 : 22;
        prog_text5x7_s2(fb, (128 - nw) / 2, 42, cs->tuner_on ? P_COL_GREEN : P_COL_WHITE, buf);
        prog_fmt_u32(buf, CHIRP_NOTES_HZ[cs->tuner_note]);
        prog_fmt_str_cat(buf, sizeof(buf), " HZ");
        prog_text5x7_center(fb, 68, P_COL_GOLD, buf);
        prog_text5x7_center(fb, 86, cs->tuner_on ? P_COL_GREEN : P_COL_MUTED,
                            cs->tuner_on ? "PLAYING 50% PWM" : "PRESS A TO PLAY");
        prog_draw_footer(fb, "DIAL:NOTE A:TONE C:X");
    }
}

#endif /* ECO_CHIRP_H */
