/*
 * THERMODRIFT — Dual-Oscillator RC-vs-Quartz Drift & Palm-Warmth Lab (State 0xBF8)
 *
 * Experimental silicon-physics PoC (zero extra sensors, zero clock-mux changes!):
 *   - Measures exact elapsed SysTick cycles per 1-second RTC quartz tick
 *   - Computes signed ppm drift relative to a user-zeroed room-temp baseline
 *   - EMA-filters noise and plots a 48-sample live thermal/drift sparkline
 *   - Includes a SHA-256d self-heating stress toggle (A) reusing eco_sha256.h!
 *
 * Honest caveat: Whether ppm/C is ~20 ppm/C (XTAL-PLL) or ~500+ ppm/C (IHRC-PLL)
 * depends on physical SNC73410 clock routing — dial adjusts sensitivity 10..2000 ppm/C.
 *
 * Controls:
 *   - A         : toggle SHA-256d self-heating burst
 *   - B         : re-zero room-temp baseline
 *   - Dial turn : adjust ppm/C sensitivity (10..2000)
 *   - C         : exit cleanly to PROGRAMS
 */
#ifndef ECO_THERMO_H
#define ECO_THERMO_H

#include <stdint.h>

#define TH_SAMPLES 48u

typedef struct {
    uint32_t last_epoch;
    uint32_t base_ticks_per_sec; /* nominal ~96_000_000 (or calibrated baseline) */
    uint32_t accum_ticks;
    uint32_t last_cvr;
    uint32_t last_raw_tps;
    int32_t  last_ppm;
    int32_t  ema_ppm_x16;        /* fixed-point x16 smoothed ppm */
    int32_t  peak_ppm;
    uint16_t spark[TH_SAMPLES];  /* shifted +2000 -> 0..4000 for unsigned sparkline */
    uint16_t spark_head;
    uint16_t spark_cnt;
    uint16_t sens_ppm_per_c;     /* dial-adjustable 10..2000 (default 500) */
    uint16_t heat_iters;
    uint8_t  heat_on;
    uint8_t  calibrated;
    uint8_t  pad[2];
    uint32_t heat_hash[8];
} ThermoState;

_Static_assert(sizeof(ThermoState) <= PROG_ARENA_MAX, "ThermoState must fit arena");

static uint32_t thermo_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(ThermoState));
    if (!mem) return 0u;
    ThermoState *ts = (ThermoState *)(uintptr_t)mem;
    ts->base_ticks_per_sec = 96000000u;
    ts->sens_ppm_per_c = 500u;
    ts->last_epoch = focus_read_epoch(c);
    ts->last_cvr = REG_SYST_CVR;
    eco_sha256_init_state(ts->heat_hash);
    for (uint32_t i = 0u; i < TH_SAMPLES; ++i) ts->spark[i] = 2000u;
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void thermo_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void thermo_record_window(ThermoState *ts, uint32_t tps) {
    ts->last_raw_tps = tps;
    if (!ts->calibrated && tps > 1000000u) {
        ts->base_ticks_per_sec = tps;
        ts->calibrated = 1u;
    }
    if (ts->base_ticks_per_sec == 0u) return;
    int64_t diff = (int64_t)tps - (int64_t)ts->base_ticks_per_sec;
    uint32_t neg = diff < 0;
    uint64_t adiff = (uint64_t)(neg ? -diff : diff);
    uint32_t uppm = p8_udiv64_32(adiff * 1000000ull, ts->base_ticks_per_sec);
    int32_t ppm = neg ? -(int32_t)uppm : (int32_t)uppm;
    ts->last_ppm = ppm;
    if (ppm > ts->peak_ppm || ppm < -ts->peak_ppm) ts->peak_ppm = ppm;
    /* EMA alpha = 1/4 */
    ts->ema_ppm_x16 = (ts->ema_ppm_x16 * 3 + (ppm * 16)) / 4;
    int32_t bar = 2000 + (ts->ema_ppm_x16 / 16);
    if (bar < 0) bar = 0;
    if (bar > 4000) bar = 4000;
    ts->spark[ts->spark_head] = (uint16_t)bar;
    ts->spark_head = (uint16_t)((ts->spark_head + 1u) % TH_SAMPLES);
    if (ts->spark_cnt < TH_SAMPLES) ts->spark_cnt++;
}

static void thermo_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    ThermoState *ts = (ThermoState *)(uintptr_t)ps->arena_ptr;
    if (!ts) { thermo_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { thermo_app_exit(c, obj); return; }

    if (dial != 0) {
        int32_t s = (int32_t)ts->sens_ppm_per_c + dial * 25;
        if (s < 10) s = 10;
        if (s > 2000) s = 2000;
        ts->sens_ppm_per_c = (uint16_t)s;
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_A) {
        ts->heat_on ^= 1u;
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_B) {
        ts->calibrated = 0u;
        ts->peak_ppm = 0;
        ts->ema_ppm_x16 = 0;
        for (uint32_t i = 0u; i < TH_SAMPLES; ++i) ts->spark[i] = 2000u;
        prog_sfx(c, 0u);
    }

    /* Optional silicon self-heating burst using clean-room SHA-256 compression */
    if (ts->heat_on) {
        uint32_t w[16];
        for (uint32_t i = 0u; i < 8u; ++i) w[i] = ts->heat_hash[i];
        w[8] = 0x80000000u;
        for (uint32_t i = 9u; i < 15u; ++i) w[i] = 0u;
        w[15] = 256u;
        for (uint32_t k = 0u; k < 24u; ++k) {
            eco_sha256_compress(ts->heat_hash, w);
            ts->heat_iters++;
        }
    }

    /* Integrate down-counting SysTick cycles cleanly */
    uint32_t cvr = REG_SYST_CVR;
    uint32_t rvr = REG_SYST_RVR;
    uint32_t dt_cyc = (ts->last_cvr >= cvr) ? (ts->last_cvr - cvr)
                                            : (ts->last_cvr + (rvr - cvr) + 1u);
    ts->last_cvr = cvr;
    ts->accum_ticks += dt_cyc;

    uint32_t ep = focus_read_epoch(c);
    if (ep != 0u && ep > ts->last_epoch) {
        uint32_t dsec = ep - ts->last_epoch;
        ts->last_epoch = ep;
        if (dsec <= 4u) {
            thermo_record_window(ts, ts->accum_ticks / dsec);
        }
        ts->accum_ticks = 0u;
    }
    ps->frame_cnt++;
}

static void thermo_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    ThermoState *ts = (ThermoState *)(uintptr_t)ps->arena_ptr;
    prog_fill_screen(fb, P_COL_BG);
    if (!ts) { prog_draw_header(fb, "THERMODRIFT", "ERR", P_COL_RED); return; }

    int32_t ppm = ts->ema_ppm_x16 / 16;
    int32_t dt_x10 = (ts->sens_ppm_per_c > 0u) ? ((ppm * 10) / (int32_t)ts->sens_ppm_per_c) : 0;
    uint16_t accent = ts->heat_on ? P_COL_ORANGE :
                      (ppm > 150 || ppm < -150) ? P_COL_GOLD : P_COL_CYAN;
    prog_draw_header(fb, "THERMODRIFT", ts->heat_on ? "HEAT" : "PPM", accent);

    char buf[28];
    /* Signed Δ°C estimate (scale-2!) */
    char *p = buf;
    *p++ = (dt_x10 < 0) ? '-' : '+';
    int32_t adt = (dt_x10 < 0) ? -dt_x10 : dt_x10;
    p = prog_fmt_u32(p, (uint32_t)(adt / 10));
    *p++ = '.';
    *p++ = (char)('0' + (adt % 10));
    *p++ = 'C'; *p = '\0';
    prog_text5x7_s2(fb, 26, 18, accent, buf);

    /* Bipolar baseline line chart across full 120px width (2000 = 0 ppm center!) */
    eco_fb_rectfill(fb, 4, 38, 123, 70, P_COL_PANEL);
    eco_fb_rect(fb, 4, 38, 123, 70, P_COL_BORDER);
    eco_fb_rectfill(fb, 5, 54, 122, 54, P_COL_BORDER);
    int32_t prev_x = -1, prev_y = -1;
    for (uint32_t i = 0u; i < TH_SAMPLES; ++i) {
        uint32_t idx = (ts->spark_head + i) % TH_SAMPLES;
        int32_t v = (int32_t)ts->spark[idx] - 2000; /* -2000..+2000 ppm */
        int32_t px = 6 + (int32_t)((i * 115u) / (TH_SAMPLES - 1u));
        int32_t py = 54 - ((v * 14) / 2000);
        if (py < 40) py = 40;
        if (py > 68) py = 68;
        uint16_t col = (v >= 0) ? (ts->heat_on ? P_COL_ORANGE : P_COL_GOLD) : P_COL_CYAN;
        if (prev_x >= 0) prog_draw_line(fb, prev_x, prev_y, px, py, col);
        else eco_fb_px(fb, px, py, col);
        prev_x = px; prev_y = py;
    }

    buf[0] = '\0';
    prog_fmt_str_cat(buf, sizeof(buf), "DRIFT: ");
    p = buf + 7;
    if (ppm < 0) { *p++ = '-'; p = prog_fmt_u32(p, (uint32_t)(-ppm)); }
    else         { *p++ = '+'; p = prog_fmt_u32(p, (uint32_t)ppm); }
    prog_fmt_str_cat(buf, sizeof(buf), " PPM");
    prog_text5x7(fb, 6, 75, P_COL_TEXT, 0u, 0u, buf);

    buf[0] = '\0';
    prog_fmt_str_cat(buf, sizeof(buf), "SENS: ");
    p = buf + 6; p = prog_fmt_u32(p, ts->sens_ppm_per_c);
    prog_fmt_str_cat(buf, sizeof(buf), " PPM/C");
    prog_text5x7(fb, 6, 87, P_COL_MUTED, 0u, 0u, buf);

    buf[0] = '\0';
    prog_fmt_str_cat(buf, sizeof(buf), "HEAT: ");
    p = buf + 6; p = prog_fmt_u32(p, ts->heat_iters);
    prog_fmt_str_cat(buf, sizeof(buf), " SHA256");
    prog_text5x7(fb, 6, 99, ts->heat_on ? P_COL_ORANGE : P_COL_MUTED, 0u, 0u, buf);

    eco_fb_text(fb, 6, 109, P_COL_MUTED, 1u, "EXP: NEEDS XTAL/RC CAL");
    prog_draw_footer(fb, "A:HEAT B:ZERO DIAL:CAL");
}

#endif /* ECO_THERMO_H */
