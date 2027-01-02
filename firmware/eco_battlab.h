/*
 * BATTLAB — Active Battery Impedance & Chemistry Fingerprinter (State 0xBD8 -> wait 0xBE0!)
 *
 * "MacBook-trackpad-as-scale" style physics hack on Tamagotchi Paradise:
 *   - Paradise has NO fuel-gauge IC and NO current shunt — only SAR ADC V_batt!
 *   - Drives a controlled step-load pulse via backlight PWM (0 -> 15 -> 0) + CPU load,
 *     capturing 48 real voltage samples across OCV -> LOAD -> RECOVERY phases.
 *   - Computes calibration-free voltage sag (dV mV), polarization rebound (%),
 *     estimated internal resistance (mOhm = dV / dI_cal), and fingerprints cell chemistry:
 *       LITHIUM L92 | NiMH RECHG | ALKALINE OK | AGED/MIXED | WEAK/HIGH-R
 *   - Includes brownout safety abort (< 1950 mV) & restores saved BL on exit.
 *
 * Controls:
 *   - A         : trigger fresh load-pulse sweep (48 samples)
 *   - B         : switch view (TRACE / REPORT)
 *   - Dial turn : adjust ΔI calibration (10..100 mA) in REPORT, or switch view
 *   - C         : restore BL & exit cleanly to PROGRAMS
 */
#ifndef ECO_BATTLAB_H
#define ECO_BATTLAB_H

#include <stdint.h>

#define BL_SAMPLES      48u
#define BL_PHASE_OCV    1u
#define BL_PHASE_LOAD   2u
#define BL_PHASE_REC    3u
#define BL_PHASE_DONE   4u
#define BL_PHASE_ABORT  5u

typedef struct {
    uint16_t trace_mv[BL_SAMPLES];
    uint16_t v_oc_mv;
    uint16_t v_load_mv;
    uint16_t v_rec_mv;
    uint16_t dv_mv;
    uint16_t r_int_mohm;
    uint16_t cal_ma;          /* assumed BL+CPU step current in mA (default 35 mA) */
    uint8_t  rebound_pct;
    uint8_t  phase;           /* 0=IDLE, 1=OCV, 2=LOAD, 3=REC, 4=DONE, 5=ABORT */
    uint8_t  sample_idx;
    uint8_t  saved_bl;
    uint8_t  chem_id;         /* 0=WAIT, 1=LITH, 2=NIMH, 3=ALK, 4=AGED, 5=WEAK */
    uint8_t  sweeps;
    uint8_t  pad[2];
    uint32_t load_sink;       /* volatile sink for brief CPU load during PULSE phase */
} BattLabState;

_Static_assert(sizeof(BattLabState) <= PROG_ARENA_MAX, "BattLabState must fit arena");

static void battlab_start_sweep(const EcoConfig *c, BattLabState *bs) {
    bs->sample_idx = 0u;
    bs->phase = BL_PHASE_OCV;
    bs->v_oc_mv = 0u;
    bs->v_load_mv = 0u;
    bs->v_rec_mv = 0u;
    bs->dv_mv = 0u;
    bs->r_int_mohm = 0u;
    bs->rebound_pct = 0u;
    bs->chem_id = 0u;
    for (uint32_t i = 0u; i < BL_SAMPLES; ++i) bs->trace_mv[i] = 0u;
    v2_bl_set(0u);
    prog_sfx(c, 0u);
}

static void battlab_classify(BattLabState *bs) {
    /* Average last 8 samples of each phase (settled reading!) */
    uint32_t sum_oc = 0u, sum_ld = 0u, sum_rc = 0u;
    for (uint32_t i = 8u; i < 16u; ++i)  sum_oc += bs->trace_mv[i];
    for (uint32_t i = 24u; i < 32u; ++i) sum_ld += bs->trace_mv[i];
    for (uint32_t i = 40u; i < 48u; ++i) sum_rc += bs->trace_mv[i];
    bs->v_oc_mv   = (uint16_t)(sum_oc / 8u);
    bs->v_load_mv = (uint16_t)(sum_ld / 8u);
    bs->v_rec_mv  = (uint16_t)(sum_rc / 8u);
    bs->dv_mv = (bs->v_oc_mv > bs->v_load_mv) ? (uint16_t)(bs->v_oc_mv - bs->v_load_mv) : 0u;
    if (bs->cal_ma > 0u) {
        bs->r_int_mohm = (uint16_t)(((uint32_t)bs->dv_mv * 1000u) / (uint32_t)bs->cal_ma);
    }
    if (bs->dv_mv > 0u && bs->v_rec_mv >= bs->v_load_mv) {
        uint32_t rb = ((uint32_t)(bs->v_rec_mv - bs->v_load_mv) * 100u) / (uint32_t)bs->dv_mv;
        if (rb > 100u) rb = 100u;
        bs->rebound_pct = (uint8_t)rb;
    } else {
        bs->rebound_pct = 0u;
    }

    /* 2x AAA cell chemistry fingerprinting (honest heuristic thresholds!) */
    if (bs->v_load_mv < 2050u || bs->r_int_mohm >= 900u) {
        bs->chem_id = 5u; /* WEAK / HIGH-R */
    } else if (bs->v_oc_mv >= 3120u && bs->r_int_mohm < 450u) {
        bs->chem_id = 1u; /* LITHIUM L92 */
    } else if (bs->v_oc_mv >= 2250u && bs->v_oc_mv <= 2780u && bs->r_int_mohm < 320u && bs->rebound_pct >= 65u) {
        bs->chem_id = 2u; /* NiMH ENELOOP */
    } else if (bs->v_oc_mv >= 2800u && bs->r_int_mohm < 620u) {
        bs->chem_id = 3u; /* ALKALINE OK */
    } else {
        bs->chem_id = 4u; /* AGED / MIXED */
    }
    bs->sweeps++;
}

static uint32_t battlab_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(BattLabState));
    if (!mem) return 0u;
    BattLabState *bs = (BattLabState *)(uintptr_t)mem;
    bs->saved_bl = (uint8_t)((*reg32(c->reg_save_cfg) >> V2_BL_SHIFT) & 0x0Fu);
    bs->cal_ma = 35u;
    ps->view = 0u;
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    battlab_start_sweep(c, bs);
    return 1u;
}

static void battlab_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    if (ps->arena_ptr) {
        BattLabState *bs = (BattLabState *)(uintptr_t)ps->arena_ptr;
        v2_bl_set(bs->saved_bl);
    }
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void battlab_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    BattLabState *bs = (BattLabState *)(uintptr_t)ps->arena_ptr;
    if (!bs) { battlab_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { battlab_app_exit(c, obj); return; }

    if (dial != 0) {
        if (ps->view == 1u) {
            int32_t m = (int32_t)bs->cal_ma + dial * 5;
            if (m < 10) m = 10;
            if (m > 100) m = 100;
            bs->cal_ma = (uint16_t)m;
            if (bs->phase == BL_PHASE_DONE && bs->dv_mv > 0u) {
                bs->r_int_mohm = (uint16_t)(((uint32_t)bs->dv_mv * 1000u) / (uint32_t)bs->cal_ma);
            }
        } else {
            ps->view ^= 1u;
        }
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_B) {
        ps->view ^= 1u;
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_A) {
        battlab_start_sweep(c, bs);
    }

    /* Active 48-sample step-load pulse state machine */
    if (bs->phase == BL_PHASE_OCV || bs->phase == BL_PHASE_LOAD || bs->phase == BL_PHASE_REC) {
        if (bs->phase == BL_PHASE_LOAD) {
            /* Brief deterministic ALU load burst to accentuate cell sag */
            volatile uint32_t acc = bs->load_sink;
            for (uint32_t k = 0u; k < 2000u; ++k) acc = acc * 1664525u + 1013904223u;
            bs->load_sink = acc;
        }
        if (c->fn_adc_update) ((void_fn)c->fn_adc_update)();
        uint32_t mv = prog_batt_mv(c);
        if (mv < 1950u && bs->phase == BL_PHASE_LOAD) {
            bs->phase = BL_PHASE_ABORT;
            v2_bl_set(bs->saved_bl);
            prog_sfx(c, 1u);
            return;
        }
        bs->trace_mv[bs->sample_idx++] = (uint16_t)mv;
        if (bs->sample_idx == 16u) {
            bs->phase = BL_PHASE_LOAD;
            v2_bl_set(15u);
        } else if (bs->sample_idx == 32u) {
            bs->phase = BL_PHASE_REC;
            v2_bl_set(0u);
        } else if (bs->sample_idx >= BL_SAMPLES) {
            bs->phase = BL_PHASE_DONE;
            v2_bl_set(bs->saved_bl);
            battlab_classify(bs);
            prog_sfx(c, 1u);
        }
    }
    ps->frame_cnt++;
}

static void battlab_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    BattLabState *bs = (BattLabState *)(uintptr_t)ps->arena_ptr;
    prog_fill_screen(fb, P_COL_BG);
    if (!bs) { prog_draw_header(fb, "BATTLAB", "ERR", P_COL_RED); return; }

    static const char chem_str[6][12] = {
        "PULSING...", "LITHIUM L92", "NiMH RECHG", "ALKALINE OK", "AGED/MIXED", "WEAK/HIGH-R"
    };
    uint16_t chem_col = (bs->chem_id == 1u || bs->chem_id == 2u) ? P_COL_GREEN :
                        (bs->chem_id == 3u) ? P_COL_CYAN :
                        (bs->chem_id == 4u) ? P_COL_GOLD :
                        (bs->chem_id == 5u) ? P_COL_RED : P_COL_ORANGE;

    const char *badge = (bs->phase == BL_PHASE_LOAD) ? "LOAD!" :
                        (bs->phase == BL_PHASE_ABORT) ? "ABORT" :
                        (bs->phase == BL_PHASE_DONE) ? "DONE" : "SCAN";
    prog_draw_header(fb, "BATTLAB", badge, chem_col);

    char buf[28];
    if (bs->phase == BL_PHASE_ABORT && ps->view == 1u) {
        prog_text5x7_center(fb, 54, P_COL_RED, "BROWNOUT GUARD");
        prog_text5x7_center(fb, 70, P_COL_MUTED, "CELL < 1.95V");
        prog_draw_footer(fb, "A:RETRY B:TRACE C:X");
        return;
    }
    if (ps->view == 0u) {
        /* Voltage-sag oscilloscope trace (48 samples, auto-scaled around min..max) */
        int32_t gx = 6, gy = 18, gw = 116, gh = 52;
        eco_fb_rectfill(fb, gx, gy, gx + gw - 1, gy + gh - 1, P_COL_PANEL);
        eco_fb_rect(fb, gx, gy, gx + gw - 1, gy + gh - 1, P_COL_BORDER);
        /* Shade LOAD phase zone (samples 16..31) */
        int32_t lx0 = gx + 1 + ((gw - 2) * 16) / 48;
        int32_t lx1 = gx + 1 + ((gw - 2) * 32) / 48;
        eco_fb_rectfill(fb, lx0, gy + 1, lx1, gy + gh - 2, 0x2084u);

        uint32_t mn = 5000u, mx = 0u;
        for (uint32_t i = 0u; i < bs->sample_idx; ++i) {
            uint32_t v = bs->trace_mv[i];
            if (v > 0u) {
                if (v < mn) mn = v;
                if (v > mx) mx = v;
            }
        }
        if (mn >= mx) { mn = 2400u; mx = 3100u; }
        else { mn = (mn > 20u) ? (mn - 20u) : 0u; mx += 20u; }
        uint32_t span = (mx > mn) ? (mx - mn) : 1u;

        int32_t prev_x = -1, prev_y = -1;
        for (uint32_t i = 0u; i < bs->sample_idx; ++i) {
            int32_t px = gx + 2 + (int32_t)(((gw - 4) * (int32_t)i) / 47);
            int32_t py = gy + gh - 3 - (int32_t)(((uint32_t)(gh - 6) * (bs->trace_mv[i] - mn)) / span);
            if (prev_x >= 0) {
                prog_draw_line(fb, prev_x, prev_y, px, py,
                               (i >= 16u && i < 32u) ? P_COL_ORANGE : P_COL_GREEN);
            } else {
                eco_fb_px(fb, px, py, P_COL_GREEN);
            }
            prev_x = px; prev_y = py;
        }
        eco_fb_text(fb, 9, 20, P_COL_MUTED, 1u, "OCV");
        eco_fb_text(fb, 51, 20, P_COL_ORANGE, 1u, "LOAD");
        eco_fb_text(fb, 94, 20, P_COL_CYAN, 1u, "REC");

        if (bs->phase == BL_PHASE_ABORT) {
            prog_text5x7_center(fb, 76, P_COL_RED, "BROWNOUT GUARD");
            prog_text5x7_center(fb, 88, P_COL_MUTED, "CELL < 1.95V");
        } else {
            prog_text5x7_center(fb, 75, chem_col, chem_str[bs->chem_id]);
            buf[0] = '\0';
            prog_fmt_str_cat(buf, sizeof(buf), "dV:");
            char *p = buf + 3; p = prog_fmt_u32(p, bs->dv_mv);
            prog_fmt_str_cat(buf, sizeof(buf), "mV  R~");
            p = buf; while (*p) p++; p = prog_fmt_u32(p, bs->r_int_mohm);
            prog_fmt_str_cat(buf, sizeof(buf), "m");
            prog_text5x7_center(fb, 89, P_COL_TEXT, buf);

            buf[0] = '\0';
            prog_fmt_str_cat(buf, sizeof(buf), "OC:");
            p = buf + 3; p = prog_fmt_u32(p, bs->v_oc_mv);
            prog_fmt_str_cat(buf, sizeof(buf), " REB:");
            p = buf; while (*p) p++; p = prog_fmt_u32(p, bs->rebound_pct);
            *p++ = '%'; *p = '\0';
            prog_text5x7_center(fb, 102, P_COL_MUTED, buf);
        }
        prog_draw_footer(fb, "A:PULSE B:CAL C:EXIT");
    } else {
        /* View 1: Calibration & Detailed Metrics */
        prog_text5x7(fb, 5, 18, P_COL_CYAN, 0u, 0u, "IMPEDANCE REPORT");
        eco_fb_rectfill(fb, 4, 29, 123, 111, P_COL_PANEL);
        eco_fb_rect(fb, 4, 29, 123, 111, P_COL_BORDER);
        prog_text5x7(fb, 8, 35, P_COL_MUTED, 0u, 0u, "CHEM:");
        prog_text5x7(fb, 42, 35, chem_col, 0u, 0u, chem_str[bs->chem_id]);

        prog_text5x7(fb, 8, 48, P_COL_MUTED, 0u, 0u, "V_OC:");
        char *p = prog_fmt_u32(buf, bs->v_oc_mv); prog_fmt_str_cat(buf, sizeof(buf), " mV");
        (void)p;
        prog_text5x7(fb, 48, 48, P_COL_TEXT, 0u, 0u, buf);

        prog_text5x7(fb, 8, 60, P_COL_MUTED, 0u, 0u, "V_LD:");
        prog_fmt_u32(buf, bs->v_load_mv); prog_fmt_str_cat(buf, sizeof(buf), " mV");
        prog_text5x7(fb, 48, 60, P_COL_ORANGE, 0u, 0u, buf);

        prog_text5x7(fb, 8, 72, P_COL_MUTED, 0u, 0u, "V_RC:");
        prog_fmt_u32(buf, bs->v_rec_mv); prog_fmt_str_cat(buf, sizeof(buf), " mV");
        prog_text5x7(fb, 48, 72, P_COL_CYAN, 0u, 0u, buf);

        prog_text5x7(fb, 8, 84, P_COL_MUTED, 0u, 0u, "R_INT~");
        prog_fmt_u32(buf, bs->r_int_mohm); prog_fmt_str_cat(buf, sizeof(buf), " mOhm");
        prog_text5x7(fb, 48, 84, chem_col, 0u, 0u, buf);

        prog_text5x7(fb, 8, 97, P_COL_GOLD, 0u, 0u, "CAL dI:");
        prog_fmt_u32(buf, bs->cal_ma); prog_fmt_str_cat(buf, sizeof(buf), " mA");
        prog_text5x7(fb, 56, 97, P_COL_GOLD, 0u, 0u, buf);
        prog_draw_footer(fb, "DIAL:CAL A:PULSE C:X");
    }
}

#endif /* ECO_BATTLAB_H */
