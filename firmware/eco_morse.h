/*
 * PARAMORSE — Vintage Brass Telegraph Morse Trainer & Keyer (State 0xC38)
 *
 * Bespoke Aesthetic: Dark Walnut Wood Desk + Burnished Brass Lever Key + Ivory Ticker Tape
 *   - KEYER Mode : Hold A to key live 700 Hz CT32B7 sidetone! Measures dot vs dash timing,
 *                  decodes Morse automatically onto a scrolling ivory paper ticker tape,
 *                  and animates the brass telegraph lever dipping down while pressed.
 *   - DRILL Mode : Koch-method audio drill (plays letter over CT32B7 + amber signal lamp),
 *                  dial selects guess A..Z, A submits, tracks score/accuracy!
 *   - Cleanly restores CT32B7 buzzer registers on exit.
 */
#ifndef ECO_MORSE_H
#define ECO_MORSE_H

#include <stdint.h>

#define MR_CT32B7_BASE   0x40007000u
#define MR_TCR           (*(volatile uint32_t *)(MR_CT32B7_BASE + 0x00u))
#define MR_PR            (*(volatile uint32_t *)(MR_CT32B7_BASE + 0x0Cu))
#define MR_MR0           (*(volatile uint32_t *)(MR_CT32B7_BASE + 0x18u))
#define MR_MR3           (*(volatile uint32_t *)(MR_CT32B7_BASE + 0x24u))
#define MR_PWMC          (*(volatile uint32_t *)(MR_CT32B7_BASE + 0x34u))

#define MR_WALNUT        0x3921u
#define MR_BRASS         0xD524u
#define MR_BRASS_HI      0xFEA6u
#define MR_TAPE          0xF738u
#define MR_INK           0x2082u

typedef struct {
    uint32_t bak_tcr, bak_pr, bak_mr0, bak_mr3, bak_pwmc;
    uint32_t rng;
    char     tape[18];       /* decoded ASCII ticker tape */
    uint8_t  tape_len;
    char     cur_pat[8];     /* active dots/dashes ('.'/'-') */
    uint8_t  pat_len;
    uint8_t  saved_bak;
    uint8_t  mode;           /* 0=KEYER, 1=DRILL */
    uint8_t  key_down;
    uint8_t  hold_ticks;
    uint8_t  idle_ticks;
    uint8_t  target_idx;     /* 0..25 drill target letter */
    uint8_t  guess_idx;      /* 0..25 dial selection */
    uint8_t  drill_pos;
    uint8_t  drill_tmr;
    uint8_t  lamp_on;
    uint16_t right_cnt;
    uint16_t total_cnt;
    uint8_t  feedback;       /* 0=none, 1=ok, 2=miss */
    uint8_t  pad0;
} MorseArena;

_Static_assert(sizeof(MorseArena) <= PROG_ARENA_MAX, "MorseArena must fit inside 16 KiB arena");

static const char MORSE_AZ[26][6] = {
    ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---",
    "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-",
    "..-","...-",".--","-..-","-.--","--.."
};

static void mr_bz_save(MorseArena *ma) {
    if (ma->saved_bak) return;
    ma->bak_tcr = MR_TCR; ma->bak_pr = MR_PR; ma->bak_mr0 = MR_MR0; ma->bak_mr3 = MR_MR3; ma->bak_pwmc = MR_PWMC;
    ma->saved_bak = 1u;
}
static void mr_tone(uint32_t on) {
    if (!on) { MR_TCR = 0u; MR_PWMC = 0u; return; }
    uint32_t mr3 = 72000000u / 700u; /* crisp 700 Hz CW sidetone */
    MR_TCR = 0x02u; MR_PR = 0u; MR_MR3 = mr3; MR_MR0 = mr3 >> 1; MR_PWMC = 1u; MR_TCR = 0x01u;
}
static void mr_bz_restore(MorseArena *ma) {
    if (!ma->saved_bak) return;
    MR_TCR = 0u; MR_PR = ma->bak_pr; MR_MR0 = ma->bak_mr0; MR_MR3 = ma->bak_mr3; MR_PWMC = ma->bak_pwmc; MR_TCR = ma->bak_tcr;
    ma->saved_bak = 0u;
}

static char mr_decode_pat(const char *pat, uint8_t len) {
    for (int i = 0; i < 26; ++i) {
        const char *m = MORSE_AZ[i]; uint8_t j = 0u;
        while (j < len && m[j] == pat[j]) j++;
        if (j == len && m[j] == '\0') return (char)('A' + i);
    }
    return '?';
}

static void mr_push_tape(MorseArena *ma, char ch) {
    if (ma->tape_len < 16u) { ma->tape[ma->tape_len++] = ch; }
    else {
        for (int i = 0; i < 15; ++i) ma->tape[i] = ma->tape[i + 1];
        ma->tape[15] = ch;
    }
    ma->tape[ma->tape_len] = '\0';
}

static uint32_t morse_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c); prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(MorseArena));
    if (!mem) return 0u;
    MorseArena *ma = (MorseArena *)(uintptr_t)mem;
    mr_bz_save(ma);
    ma->rng = 0xC05EA5E5u;
    const char *seed_txt = "CQ DE TAMA ";
    for (int i = 0; seed_txt[i]; ++i) mr_push_tape(ma, seed_txt[i]);
    ma->target_idx = 18u; /* 'S' */
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void morse_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    MorseArena *ma = (MorseArena *)(uintptr_t)ps->arena_ptr;
    if (ma) mr_bz_restore(ma);
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void morse_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    MorseArena *ma = (MorseArena *)(uintptr_t)ps->arena_ptr;
    if (!ma) { morse_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t p0 = REG_GPIO_P0_DATA;
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { morse_app_exit(c, obj); return; }
    if (fell & PIN_BIT_B) {
        ma->mode ^= 1u; ma->pat_len = 0u; ma->cur_pat[0] = '\0';
        ma->drill_pos = 0u; ma->drill_tmr = 0u; ma->feedback = 0u;
        mr_tone(0u);
    }

    if (ma->mode == 0u) {
        /* Live Brass Keyer */
        uint32_t a_held = ((p0 & PIN_BIT_A) == 0u);
        if (a_held) {
            if (!ma->key_down) { ma->key_down = 1u; ma->hold_ticks = 0u; mr_tone(1u); }
            if (ma->hold_ticks < 250u) ma->hold_ticks++;
            ma->idle_ticks = 0u;
            ma->lamp_on = 1u;
        } else {
            if (ma->key_down) {
                ma->key_down = 0u; mr_tone(0u);
                if (ma->pat_len < 6u) {
                    ma->cur_pat[ma->pat_len++] = (ma->hold_ticks >= 4u) ? '-' : '.';
                    ma->cur_pat[ma->pat_len] = '\0';
                }
            }
            ma->lamp_on = 0u;
            if (ma->pat_len > 0u && ++ma->idle_ticks >= 10u) {
                mr_push_tape(ma, mr_decode_pat(ma->cur_pat, ma->pat_len));
                ma->pat_len = 0u; ma->cur_pat[0] = '\0'; ma->idle_ticks = 0u;
            }
        }
        if (fell & PIN_BIT_DIAL_CLICK) { ma->tape_len = 0u; ma->tape[0] = '\0'; }
    } else {
        /* Koch Audio Drill */
        if (dial != 0) {
            int32_t g = ((int32_t)ma->guess_idx + dial) % 26;
            if (g < 0) g += 26; ma->guess_idx = (uint8_t)g;
        }
        const char *m = MORSE_AZ[ma->target_idx % 26u];
        if (ma->drill_tmr > 0u) {
            ma->drill_tmr--;
            if (ma->drill_tmr == 0u) { mr_tone(0u); ma->lamp_on = 0u; }
        } else if (m[ma->drill_pos]) {
            char sym = m[ma->drill_pos++];
            ma->drill_tmr = (sym == '-') ? 6u : 2u;
            ma->lamp_on = 1u; mr_tone(1u);
        } else if (fell & PIN_BIT_DIAL_CLICK) {
            ma->drill_pos = 0u;
        }
        if (fell & PIN_BIT_A) {
            ma->total_cnt++;
            if (ma->guess_idx == ma->target_idx) { ma->right_cnt++; ma->feedback = 1u; }
            else ma->feedback = 2u;
            ma->rng = ma->rng * 1664525u + 1013904223u;
            ma->target_idx = (uint8_t)((ma->rng >> 16) % 26u);
            ma->drill_pos = 0u; ma->drill_tmr = 0u;
        }
    }
    ps->frame_cnt++;
}

static void morse_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    MorseArena *ma = (MorseArena *)(uintptr_t)ps->arena_ptr;
    if (!ma) return;

    /* Warm Walnut Wood + Burnished Brass Telegraph Aesthetic */
    prog_fill_screen(fb, MR_WALNUT);
    eco_fb_rect(fb, 2, 2, 125, 125, MR_BRASS);
    prog_text5x7(fb, 7, 6, MR_BRASS_HI, 0u, 0u, "PARAMORSE");
    prog_text5x7(fb, 90, 6, MR_TAPE, 0u, 0u, ma->mode ? "DRILL" : "KEYER");

    /* Glowing amber signal lamp */
    eco_fb_rectfill(fb, 68, 5, 76, 13, ma->lamp_on ? 0xFFE0u : 0x5280u);
    eco_fb_rect(fb, 68, 5, 76, 13, MR_BRASS_HI);

    if (ma->mode == 0u) {
        /* Scrolling ivory paper ticker tape */
        eco_fb_rectfill(fb, 6, 22, 121, 44, MR_TAPE);
        eco_fb_rect(fb, 6, 22, 121, 44, MR_BRASS);
        prog_text5x7(fb, 10, 29, MR_INK, 0u, 0u, ma->tape);
        /* Active dit/dah buffer */
        eco_fb_rectfill(fb, 20, 50, 108, 66, 0x2102u);
        eco_fb_rect(fb, 20, 50, 108, 66, MR_BRASS);
        prog_text5x7_center(fb, 54, 0xFFE0u, ma->pat_len ? ma->cur_pat : "HOLD A");
        /* Animated brass telegraph key lever */
        int32_t dip = ma->key_down ? 6 : 0;
        eco_fb_rectfill(fb, 18, 95, 109, 105, 0x2102u); /* ebonite base */
        eco_fb_rectfill(fb, 28, 86 + dip, 88, 92 + dip, MR_BRASS_HI); /* lever bar */
        eco_fb_rectfill(fb, 84, 77 + dip, 102, 86 + dip, 0x1082u); /* round finger knob */
        eco_fb_rectfill(fb, 26, 92, 34, 96, MR_BRASS); /* contact post */
        prog_text5x7_center(fb, 113, MR_TAPE, "A:KEY B:DRILL C:EX");
    } else {
        /* Koch Audio Drill Card */
        eco_fb_rectfill(fb, 10, 22, 117, 50, MR_TAPE);
        eco_fb_rect(fb, 10, 22, 117, 50, MR_BRASS);
        prog_text5x7_center(fb, 32, MR_INK, MORSE_AZ[ma->target_idx % 26u]);
        char gbuf[2] = { (char)('A' + (ma->guess_idx % 26u)), '\0' };
        prog_text5x7_center(fb, 60, 0xFFE0u, "GUESS:");
        prog_text5x7_s2(fb, 58, 72, MR_BRASS_HI, gbuf);
        if (ma->feedback) {
            prog_text5x7_center(fb, 94, ma->feedback == 1u ? P_COL_GREEN : P_COL_RED,
                                ma->feedback == 1u ? "COPY!" : "MISSED");
        }
        char sc[16]; prog_fmt_u32(sc, ma->right_cnt); prog_fmt_str_cat(sc, sizeof(sc), "/");
        char tot[8]; prog_fmt_u32(tot, ma->total_cnt); prog_fmt_str_cat(sc, sizeof(sc), tot);
        prog_text5x7_center(fb, 104, MR_TAPE, sc);
        prog_text5x7_center(fb, 114, MR_BRASS_HI, "DL:LTR A:OK B:KEY");
    }
}

#endif /* ECO_MORSE_H */