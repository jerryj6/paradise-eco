/*
 * TAMABEAT — Teenage Engineering EP-133 / PO-33 Pocket Drum Machine (State 0xC30)
 *
 * Bespoke Aesthetic: TE Matte Charcoal + Industrial Orange + Acid-Yellow Step LEDs
 *   - 4 synthesized CT32B7 piezo voices (cleanly restores CT32B7 on exit!):
 *       0 KCK : low punch pitch sweep (175 Hz -> 62 Hz)
 *       1 SNR : rapid LFSR noise burst (900..2800 Hz)
 *       2 HAT : crisp high-frequency tick (5500 Hz)
 *       3 BAS : pentatonic bassline (110/131/147/165/196 Hz)
 *   - 16-step x 4-track pattern grid w/ scrolling glowing playhead
 *   - 4 built-in editable groove patterns (HOUSE, BREAK, TRAP, CHIP)
 *
 * Controls:
 *   - Dial  : select step 0..15 (or BPM when stopped + holding B? keep simple: step cursor)
 *   - A     : toggle hit at cursor (track, step)
 *   - Click : switch active track (KCK -> SNR -> HAT -> BAS)
 *   - B     : cycle groove pattern & BPM preset
 *   - C     : silence buzzer, restore CT32B7 & exit to PROGRAMS
 */
#ifndef ECO_BEAT_H
#define ECO_BEAT_H

#include <stdint.h>

#define BT_CT32B7_BASE   0x40007000u
#define BT_TCR           (*(volatile uint32_t *)(BT_CT32B7_BASE + 0x00u))
#define BT_PR            (*(volatile uint32_t *)(BT_CT32B7_BASE + 0x0Cu))
#define BT_MR0           (*(volatile uint32_t *)(BT_CT32B7_BASE + 0x18u))
#define BT_MR3           (*(volatile uint32_t *)(BT_CT32B7_BASE + 0x24u))
#define BT_PWMC          (*(volatile uint32_t *)(BT_CT32B7_BASE + 0x34u))

#define BT_BG            0x18E3u /* matte TE charcoal */
#define BT_ORANGE        0xFB20u /* iconic TE orange */
#define BT_CREAM         0xF7BEu
#define BT_YELLOW        0xFFE0u
#define BT_PAD           0x2965u

typedef struct {
    uint32_t bak_tcr, bak_pr, bak_mr0, bak_mr3, bak_pwmc;
    uint16_t tracks[4];      /* 16-bit step mask per voice */
    uint32_t rng;
    uint16_t cur_hz;
    uint8_t  saved_bak;
    uint8_t  playing;
    uint8_t  step;           /* 0..15 playhead */
    uint8_t  cursor;         /* 0..15 edit cursor */
    uint8_t  track;          /* 0..3 selected voice */
    uint8_t  preset;         /* 0..3 preset groove */
    uint8_t  tick_acc;
    uint8_t  ticks_per_step; /* 3..6 (~120..200 BPM at 30 Hz) */
    uint8_t  voice_ttl;
    uint8_t  pad0;
} BeatArena;

_Static_assert(sizeof(BeatArena) <= PROG_ARENA_MAX, "BeatArena must fit inside 16 KiB arena");

static void beat_bz_save(BeatArena *ba) {
    if (ba->saved_bak) return;
    ba->bak_tcr = BT_TCR; ba->bak_pr = BT_PR; ba->bak_mr0 = BT_MR0; ba->bak_mr3 = BT_MR3; ba->bak_pwmc = BT_PWMC;
    ba->saved_bak = 1u;
}
static void beat_bz_set(BeatArena *ba, uint32_t hz) {
    ba->cur_hz = (uint16_t)hz;
    if (hz == 0u) { BT_TCR = 0u; BT_PWMC = 0u; return; }
    uint32_t mr3 = 72000000u / hz;
    if (mr3 < 4u) mr3 = 4u;
    BT_TCR = 0x02u; BT_PR = 0u; BT_MR3 = mr3; BT_MR0 = mr3 >> 1; BT_PWMC = 1u; BT_TCR = 0x01u;
}
static void beat_bz_restore(BeatArena *ba) {
    if (!ba->saved_bak) return;
    BT_TCR = 0u; BT_PR = ba->bak_pr; BT_MR0 = ba->bak_mr0; BT_MR3 = ba->bak_mr3; BT_PWMC = ba->bak_pwmc; BT_TCR = ba->bak_tcr;
    ba->cur_hz = 0u; ba->saved_bak = 0u;
}

static void beat_load_preset(BeatArena *ba, uint8_t p) {
    static const uint16_t PAT[4][4] = {
        { 0x1111u, 0x1010u, 0x5555u, 0x0905u }, /* HOUSE 125 */
        { 0x0481u, 0x1010u, 0xAAAAu, 0x8021u }, /* BREAK 135 */
        { 0x0109u, 0x0100u, 0xFFFFu, 0x0041u }, /* TRAP  145 */
        { 0x1211u, 0x0808u, 0xEEEEu, 0x5A5Au }, /* CHIP  155 */
    };
    static const uint8_t SPD[4] = { 4u, 4u, 3u, 3u };
    ba->preset = (uint8_t)(p & 3u);
    for (int t = 0; t < 4; ++t) ba->tracks[t] = PAT[ba->preset][t];
    ba->ticks_per_step = SPD[ba->preset];
}

static uint32_t beat_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c); prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(BeatArena));
    if (!mem) return 0u;
    BeatArena *ba = (BeatArena *)(uintptr_t)mem;
    beat_bz_save(ba);
    ba->rng = 0x1337C0DEu;
    ba->playing = 1u;
    beat_load_preset(ba, 0u);
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void beat_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    BeatArena *ba = (BeatArena *)(uintptr_t)ps->arena_ptr;
    if (ba) beat_bz_restore(ba);
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void beat_trigger_step(BeatArena *ba, uint8_t s) {
    static const uint16_t BASS[4] = { 110u, 131u, 147u, 165u };
    uint16_t bit = (uint16_t)(1u << s);
    if (ba->tracks[0] & bit) { beat_bz_set(ba, 175u); ba->voice_ttl = 2u; }
    else if (ba->tracks[1] & bit) {
        ba->rng = ba->rng * 1664525u + 1013904223u;
        beat_bz_set(ba, 1100u + (ba->rng & 1023u)); ba->voice_ttl = 2u;
    } else if (ba->tracks[3] & bit) {
        beat_bz_set(ba, BASS[(s >> 2) & 3u]); ba->voice_ttl = 2u;
    } else if (ba->tracks[2] & bit) {
        beat_bz_set(ba, 5200u); ba->voice_ttl = 1u;
    } else {
        beat_bz_set(ba, 0u);
    }
}

static void beat_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    BeatArena *ba = (BeatArena *)(uintptr_t)ps->arena_ptr;
    if (!ba) { beat_app_exit(c, obj); return; }
    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { beat_app_exit(c, obj); return; }
    if (dial != 0) {
        ba->cursor = (uint8_t)(((int32_t)ba->cursor + dial) & 15);
    }
    if (fell & PIN_BIT_A) {
        ba->tracks[ba->track] ^= (uint16_t)(1u << ba->cursor);
        beat_trigger_step(ba, ba->cursor);
    }
    if (fell & PIN_BIT_DIAL_CLICK) {
        ba->track = (uint8_t)((ba->track + 1u) & 3u);
    }
    if (fell & PIN_BIT_B) {
        beat_load_preset(ba, (uint8_t)(ba->preset + 1u));
    }

    if (ba->playing) {
        if (++ba->tick_acc >= ba->ticks_per_step) {
            ba->tick_acc = 0u;
            ba->step = (uint8_t)((ba->step + 1u) & 15u);
            beat_trigger_step(ba, ba->step);
        } else if (ba->voice_ttl > 0u) {
            if (--ba->voice_ttl == 0u) beat_bz_set(ba, 0u);
            else if (ba->cur_hz == 175u) beat_bz_set(ba, 68u); /* punchy kick pitch drop! */
        }
    }
    ps->frame_cnt++;
}

static void beat_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    BeatArena *ba = (BeatArena *)(uintptr_t)ps->arena_ptr;
    if (!ba) return;

    static const char PNM[4][6] = { "HOUSE", "BREAK", "TRAP ", "CHIP " };
    static const char VNM[4][4] = { "KCK", "SNR", "HAT", "BAS" };
    static const uint16_t VCOL[4] = { BT_ORANGE, BT_YELLOW, 0x2EBDu, 0xF9B6u };

    /* TE EP-133 Industrial Charcoal + Orange Keypad Aesthetic */
    prog_fill_screen(fb, BT_BG);
    eco_fb_rectfill(fb, 0, 0, 127, 17, 0x0841u);
    prog_text5x7(fb, 4, 5, BT_ORANGE, 0u, 0u, "TAMABEAT");
    prog_text5x7(fb, 66, 5, BT_CREAM, 0u, 0u, PNM[ba->preset & 3u]);
    char bpm[8]; prog_fmt_u32(bpm, ba->ticks_per_step == 3u ? 148u : 124u);
    prog_text5x7(fb, 102, 5, BT_YELLOW, 0u, 0u, bpm);

    /* 4 tracks x 16 LED step sequencer grid */
    for (int t = 0; t < 4; ++t) {
        int32_t y = 24 + t * 20;
        eco_fb_rectfill(fb, 2, y, 22, y + 14, t == ba->track ? VCOL[t] : BT_PAD);
        prog_text5x7(fb, 4, y + 4, t == ba->track ? 0x0000u : BT_CREAM, 0u, 0u, VNM[t]);
        for (int s = 0; s < 16; ++s) {
            int32_t x = 25 + s * 6 + (s / 4) * 1;
            uint32_t on = (ba->tracks[t] >> s) & 1u;
            uint32_t ph = (s == ba->step);
            uint16_t col = on ? (ph ? 0xFFFFu : VCOL[t]) : (ph ? 0x528Au : BT_PAD);
            eco_fb_rectfill(fb, x, y + 1, x + 4, y + 13, col);
            if (t == ba->track && s == ba->cursor) {
                eco_fb_rect(fb, x - 1, y, x + 5, y + 14, 0xFFFFu);
            }
        }
    }

    /* Live playhead indicator bar */
    for (int s = 0; s < 16; ++s) {
        int32_t x = 25 + s * 6 + (s / 4) * 1;
        eco_fb_rectfill(fb, x, 106, x + 4, 109, s == ba->step ? BT_ORANGE : 0x3186u);
    }

    eco_fb_rectfill(fb, 0, 114, 127, 127, 0x0841u);
    prog_text5x7_center(fb, 117, BT_CREAM, "DL:STP A:HIT B:PAT");
}

#endif /* ECO_BEAT_H */