/*
 * PARAFOCUS — Ultra-Low-Power IDMON Pomodoro & Productivity Companion (State 0xBF0)
 *
 * Specifically engineered for continuous desk glanceability with minimal battery drain:
 *   - ST7735S IDMON (0x39) 8-color idle mode while focusing (restores 0x38 NORON on break/exit)
 *   - Pure MSB-safe high-contrast RGB565 palette so digits stay razor-sharp in IDMON
 *   - Smooth 1-step backlight ramp (never jarring off/on cycles; dial-tunable dim floor 1..6)
 *   - Full redraw with Eco panel strip detection
 *   - RTC-anchored drift-free countdown (with tick fallback)
 *   - 4 Presets: POMO (25/5/15), DEEP (50/10), SPRINT (15/3), FLOW (count-up, earned break = t/5)
 *   - Live ECO TELEMETRY view: BL duty, IDMON state, completed focus mins & streak
 *
 * Controls:
 *   - Dial turn : adjust duration (idle) or switch Focus / ECO Stats view (running)
 *   - A         : start / pause
 *   - B         : cycle preset (idle) or skip phase / switch dim floor (running)
 *   - Dial click: toggle IDMON preview / reset session
 *   - C         : restore NORON (0x38) + backlight & exit cleanly to PROGRAMS
 */
#ifndef ECO_FOCUS_H
#define ECO_FOCUS_H

#include <stdint.h>

/* Pure MSB-safe ST7735S IDMON (0x39) colors — immune to 8-color truncation! */
#define F_COL_BG      0x0000u /* Black  */
#define F_COL_WHITE   0xFFFFu /* White  */
#define F_COL_GREEN   0x07E0u /* Focus  */
#define F_COL_CYAN    0x07FFu /* Break  */
#define F_COL_YELLOW  0xFFE0u /* Warn   */
#define F_COL_RED     0xF800u /* Done   */
#define F_COL_BLUE    0x001Fu /* Accent */

#define FOCUS_PHASE_FOCUS  0u
#define FOCUS_PHASE_SHORT  1u
#define FOCUS_PHASE_LONG   2u
#define FOCUS_PHASE_FLOW   3u

typedef struct {
    uint32_t total_sec;
    uint32_t rem_sec;
    uint32_t elapsed_sec;
    uint32_t last_epoch;
    uint32_t focus_done_sec;
    uint32_t spi_bytes_sent;
    uint32_t stock_spi_bytes_equiv;
    uint32_t dma_full_count;
    uint32_t dma_strip_count;
    uint16_t tick_sub;         /* sub-second frame counter (fallback @ 27 FPS) */
    uint16_t grace_ticks;      /* bright-glide timer after button/dial touch */
    uint8_t  preset;           /* 0=POMO, 1=DEEP, 2=SPRINT, 3=FLOW */
    uint8_t  phase;            /* FOCUS_PHASE_* */
    uint8_t  running;
    uint8_t  sessions_done;
    uint8_t  idmon_on;
    uint8_t  idmon_auto;       /* 1 = enable IDMON 0x39 during quiet focus */
    uint8_t  cur_bl;           /* current ramped backlight step (0..15) */
    uint8_t  saved_bl;         /* restored on exit */
    uint8_t  focus_bl_floor;   /* dim-usable floor while focusing (1..6, default 2) */
    uint8_t  active_bl_ceil;   /* gentle active step on touch/break (default 8) */
    uint8_t  dirty_full;       /* 1 = full frame repaint, 0 = strip-only or idle */
    uint8_t  dirty_strip;      /* 1 = push y=40..67 only */
    uint8_t  last_sec_drawn;
    uint8_t  pad[3];
} FocusState;

_Static_assert(sizeof(FocusState) <= PROG_ARENA_MAX, "FocusState must fit arena");

static uint32_t focus_preset_dur(uint8_t preset, uint8_t phase) {
    if (preset == 1u) return (phase == FOCUS_PHASE_FOCUS) ? (50u * 60u) : (10u * 60u);
    if (preset == 2u) return (phase == FOCUS_PHASE_FOCUS) ? (15u * 60u) : (3u * 60u);
    if (preset == 3u) return 0u; /* FLOW counts up */
    /* POMO default */
    if (phase == FOCUS_PHASE_LONG)  return 15u * 60u;
    if (phase == FOCUS_PHASE_SHORT) return 5u * 60u;
    return 25u * 60u;
}

static uint32_t focus_read_epoch(const EcoConfig *c) {
    if (c->fn_rtc_read && c->fn_rtc_to_epoch) {
        uint8_t rtc[16];
        ((rtc_read_fn)c->fn_rtc_read)(rtc);
        return ((rtc_to_epoch_fn)c->fn_rtc_to_epoch)(rtc);
    }
    return 0u;
}

static void focus_set_idmon(const EcoConfig *c, FocusState *fs, uint32_t on) {
    uint32_t want = on ? 1u : 0u;
    if (fs->idmon_on == want) return;
    if (v2_send_lcd_cmd(want ? 0x39u : 0x38u)) {
        fs->idmon_on = (uint8_t)want;
        fs->dirty_full = 1u;
    }
}

static void focus_apply_preset(FocusState *fs, uint8_t preset) {
    fs->preset = preset & 3u;
    fs->phase = (fs->preset == 3u) ? FOCUS_PHASE_FLOW : FOCUS_PHASE_FOCUS;
    fs->total_sec = focus_preset_dur(fs->preset, fs->phase);
    fs->rem_sec = fs->total_sec;
    fs->elapsed_sec = 0u;
    fs->tick_sub = 0u;
    fs->dirty_full = 1u;
}

static uint32_t focus_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(FocusState));
    if (!mem) return 0u;
    FocusState *fs = (FocusState *)(uintptr_t)mem;
    fs->saved_bl = (uint8_t)((*reg32(c->reg_save_cfg) >> V2_BL_SHIFT) & 0x0Fu);
    fs->cur_bl = fs->saved_bl;
    fs->focus_bl_floor = 2u;   /* ~2.2% duty: always glanceable, tiny mA! */
    fs->active_bl_ceil = 8u;   /* ~14% duty on interaction/break */
    fs->idmon_auto = 1u;
    fs->grace_ticks = 40u;
    fs->last_epoch = focus_read_epoch(c);
    focus_apply_preset(fs, 0u);
    ps->view = 0u;
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void focus_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    if (ps->arena_ptr) {
        FocusState *fs = (FocusState *)(uintptr_t)ps->arena_ptr;
        focus_set_idmon(c, fs, 0u);
        v2_bl_set(fs->saved_bl);
    }
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void focus_advance_phase(const EcoConfig *c, FocusState *fs) {
    prog_sfx(c, 1u);
    fs->grace_ticks = 135u; /* gentle 5s active-glow alert for break transition */
    focus_set_idmon(c, fs, 0u);
    if (fs->phase == FOCUS_PHASE_FOCUS) {
        fs->sessions_done++;
        fs->phase = ((fs->sessions_done & 3u) == 0u) ? FOCUS_PHASE_LONG : FOCUS_PHASE_SHORT;
    } else if (fs->phase == FOCUS_PHASE_FLOW) {
        uint32_t earned = fs->elapsed_sec / 5u;
        if (earned < 60u) earned = 60u;
        fs->phase = FOCUS_PHASE_SHORT;
        fs->total_sec = earned;
        fs->rem_sec = earned;
        fs->elapsed_sec = 0u;
        fs->dirty_full = 1u;
        return;
    } else {
        fs->phase = FOCUS_PHASE_FOCUS;
    }
    fs->total_sec = focus_preset_dur(fs->preset, fs->phase);
    fs->rem_sec = fs->total_sec;
    fs->elapsed_sec = 0u;
    fs->dirty_full = 1u;
}

static void focus_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    FocusState *fs = (FocusState *)(uintptr_t)ps->arena_ptr;
    if (!fs) { focus_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { focus_app_exit(c, obj); return; }

    uint32_t touched = (dial != 0) || (fell != 0u);
    if (touched) {
        fs->grace_ticks = 90u; /* ~3.3s soft readability bump */
        focus_set_idmon(c, fs, 0u);
    }

    if (dial != 0) {
        if (!fs->running && ps->view == 0u && fs->preset != 3u) {
            int32_t mins = (int32_t)(fs->rem_sec / 60u) + dial;
            if (mins < 1) mins = 1;
            if (mins > 90) mins = 90;
            fs->total_sec = (uint32_t)mins * 60u;
            fs->rem_sec = fs->total_sec;
            fs->dirty_full = 1u;
        } else {
            ps->view ^= 1u;
            fs->dirty_full = 1u;
        }
        prog_sfx(c, 0u);
    }

    if (fell & PIN_BIT_A) {
        fs->running ^= 1u;
        fs->last_epoch = focus_read_epoch(c);
        fs->tick_sub = 0u;
        fs->dirty_full = 1u;
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_B) {
        if (ps->view == 1u) {
            fs->focus_bl_floor++;
            if (fs->focus_bl_floor > 6u) fs->focus_bl_floor = 1u;
        } else if (fs->running) {
            focus_advance_phase(c, fs);
        } else {
            focus_apply_preset(fs, (uint8_t)(fs->preset + 1u));
        }
        fs->dirty_full = 1u;
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_DIAL_CLICK) {
        if (ps->view == 1u) {
            fs->idmon_auto ^= 1u;
        } else {
            fs->running = 0u;
            focus_apply_preset(fs, fs->preset);
        }
        fs->dirty_full = 1u;
        prog_sfx(c, 0u);
    }

    /* Stock full-frame blit equivalent = 27 FPS * 128*128*2 B = 1213 B/frame avg? Exact: 32768 B/frame */


    /* Tick countdown (RTC-anchored if available, otherwise 27-FPS frame fallback) */
    if (fs->running) {
        uint32_t dt_sec = 0u;
        uint32_t ep = focus_read_epoch(c);
        if (ep != 0u && fs->last_epoch != 0u) {
            if (ep > fs->last_epoch) {
                dt_sec = ep - fs->last_epoch;
                if (dt_sec > 5u) dt_sec = 5u;
                fs->last_epoch = ep;
            }
        } else {
            fs->tick_sub++;
            if (fs->tick_sub >= 27u) {
                fs->tick_sub = 0u;
                dt_sec = 1u;
            }
        }
        if (dt_sec > 0u) {
            if (fs->phase == FOCUS_PHASE_FLOW) {
                fs->elapsed_sec += dt_sec;
                fs->focus_done_sec += dt_sec;
            } else {
                if (fs->phase == FOCUS_PHASE_FOCUS) fs->focus_done_sec += dt_sec;
                if (dt_sec >= fs->rem_sec) {
                    focus_advance_phase(c, fs);
                } else {
                    fs->rem_sec -= dt_sec;
                }
            }
            if (!fs->dirty_full) fs->dirty_strip = 1u;
        }
    }

    /* Smooth adaptive backlight ramp + automatic IDMON 0x39 during quiet focus */
    uint8_t want_bl = fs->active_bl_ceil;
    uint32_t quiet_focus = fs->running && fs->grace_ticks == 0u &&
                           (fs->phase == FOCUS_PHASE_FOCUS || fs->phase == FOCUS_PHASE_FLOW);
    if (fs->grace_ticks > 0u) {
        fs->grace_ticks--;
    } else if (quiet_focus) {
        want_bl = fs->focus_bl_floor;
    } else if (!fs->running) {
        want_bl = fs->focus_bl_floor + 2u;
    }
    if (fs->cur_bl > want_bl) {
        if ((ps->frame_cnt & 3u) == 0u) { fs->cur_bl--; v2_bl_set(fs->cur_bl); }
    } else if (fs->cur_bl < want_bl) {
        fs->cur_bl++;
        v2_bl_set(fs->cur_bl);
    }
    if (quiet_focus && fs->idmon_auto && fs->cur_bl <= fs->focus_bl_floor) {
        focus_set_idmon(c, fs, 1u);
    } else if (!quiet_focus) {
        focus_set_idmon(c, fs, 0u);
    }
    ps->frame_cnt++;
}

static void focus_draw_timer_band(uint16_t *fb, const FocusState *fs, uint16_t accent) {
    eco_fb_rectfill(fb, 0, 40, 127, 67, F_COL_BG);
    uint32_t show = (fs->phase == FOCUS_PHASE_FLOW) ? fs->elapsed_sec : fs->rem_sec;
    uint32_t mm = show / 60u;
    uint32_t ss = show % 60u;
    char tbuf[8];
    char *p = prog_fmt_u32_pad(tbuf, mm, 2u, '0');
    *p++ = ':';
    prog_fmt_u32_pad(p, ss, 2u, '0');
    /* Centered scale-2 5x7 = 5*12-2 = 58 px wide -> x=35 */
    prog_text5x7_s2(fb, 35, 42, F_COL_WHITE, tbuf);
    /* Compact progress bar inside the dirty strip itself! */
    uint32_t pct = 0u;
    if (fs->phase == FOCUS_PHASE_FLOW) {
        pct = (fs->elapsed_sec % 60u) * 100u / 60u;
    } else if (fs->total_sec > 0u) {
        pct = (fs->total_sec - fs->rem_sec) * 100u / fs->total_sec;
    }
    eco_fb_rect(fb, 14, 60, 113, 66, F_COL_WHITE);
    eco_fb_rectfill(fb, 15, 61, 15 + (int32_t)((pct * 97u) / 100u), 65, accent);
}

static void focus_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    FocusState *fs = (FocusState *)(uintptr_t)ps->arena_ptr;
    if (!fs) { prog_fill_screen(fb, F_COL_BG); prog_text5x7_center(fb, 56, F_COL_RED, "NO RAM"); return; }

    static const char preset_names[4][7] = { "POMO", "DEEP", "SPRINT", "FLOW" };
    static const char phase_names[4][10]  = { "FOCUS", "SHORT BRK", "LONG BRK", "FLOWTIME" };
    uint16_t accent = (fs->phase == FOCUS_PHASE_FOCUS) ? F_COL_GREEN :
                      (fs->phase == FOCUS_PHASE_FLOW)  ? F_COL_YELLOW : F_COL_CYAN;

    /* Stock clears the framebuffer before draw. Repaint it and let
     * v2_dirty_sync_and_blit select the changed panel rows. */
    if (fs->dirty_full) fs->dma_full_count++;
    else if (fs->dirty_strip) fs->dma_strip_count++;
    fs->dirty_full = fs->dirty_strip = 0u;
    prog_fill_screen(fb, F_COL_BG);

    /* Pure IDMON-safe top bar */
    eco_fb_rectfill(fb, 0, 12, 127, 12, accent);
    prog_text5x7(fb, 3, 2, F_COL_WHITE, F_COL_BG, 0u, "PARAFOCUS");
    prog_text5x7(fb, 86, 2, accent, F_COL_BG, 0u, fs->idmon_on ? "IDMON" : (fs->running ? "1HZ" : "IDLE"));

    char buf[28];
    if (ps->view == 0u) {
        prog_text5x7_center(fb, 20, accent, phase_names[fs->phase]);
        eco_fb_text(fb, 4, 29, F_COL_WHITE, 1u, preset_names[fs->preset]);
        uint32_t sd = fs->sessions_done;
        for (uint32_t i = 0u; i < 4u; ++i) {
            int32_t dx = 92 + (int32_t)(i * 8u);
            if ((sd % 4u) > i || (sd > 0u && (sd % 4u) == 0u && fs->phase == FOCUS_PHASE_LONG)) {
                eco_fb_rectfill(fb, dx, 28, dx + 4, 32, F_COL_GREEN);
            } else {
                eco_fb_rect(fb, dx, 28, dx + 4, 32, F_COL_WHITE);
            }
        }
        focus_draw_timer_band(fb, fs, accent);

        buf[0] = 0;
        prog_fmt_str_cat(buf, sizeof(buf), "LIGHT: ");
        prog_fmt_u32(buf + 7, fs->cur_bl);
        prog_fmt_str_cat(buf, sizeof(buf), "/15");
        prog_text5x7_center(fb, 78, F_COL_YELLOW, buf);

        prog_text5x7_center(fb, 94, F_COL_WHITE, fs->running ? "A:PAUSE B:SKIP" : "A:START B:MODE");
        eco_fb_rectfill(fb, 0, 116, 127, 116, F_COL_WHITE);
        eco_fb_text(fb, 4, 120, F_COL_WHITE, 1u, fs->running ? "DIAL:ECO CLK:RST C:X" : "DIAL:MIN CLK:RST C:X");
    } else {
        /* View 1: ECO Telemetry & Settings */
        prog_text5x7(fb, 5, 18, F_COL_CYAN, 0u, 0u, "ECO POWER STATS");
        eco_fb_rect(fb, 4, 29, 123, 110, F_COL_WHITE);
        buf[0] = '\0'; prog_fmt_str_cat(buf, sizeof(buf), "IDMON: ");
        prog_fmt_str_cat(buf, sizeof(buf), fs->idmon_auto ? "AUTO ON" : "OFF");
        prog_text5x7(fb, 8, 35, fs->idmon_auto ? F_COL_GREEN : F_COL_YELLOW, 0u, 0u, buf);

        buf[0] = '\0'; prog_fmt_str_cat(buf, sizeof(buf), "DIM FLOOR: ");
        char *p = buf + 11; p = prog_fmt_u32(p, fs->focus_bl_floor);
        prog_fmt_str_cat(buf, sizeof(buf), "/15");
        prog_text5x7(fb, 8, 48, F_COL_WHITE, 0u, 0u, buf);

        buf[0] = '\0'; prog_fmt_str_cat(buf, sizeof(buf), "TIME TICK: ");
        p = buf + 11; prog_fmt_u32(p, fs->dma_strip_count);
        prog_text5x7(fb, 8, 61, F_COL_GREEN, 0u, 0u, buf);

        buf[0] = '\0'; prog_fmt_str_cat(buf, sizeof(buf), "REFRESHES: ");
        p = buf + 11; prog_fmt_u32(p, fs->dma_full_count);
        prog_text5x7(fb, 8, 74, F_COL_YELLOW, 0u, 0u, buf);

        buf[0] = '\0'; prog_fmt_str_cat(buf, sizeof(buf), "DONE: ");
        p = buf + 6; p = prog_fmt_u32(p, fs->focus_done_sec / 60u);
        prog_fmt_str_cat(buf, sizeof(buf), "M  S:");
        p = buf; while (*p) p++; prog_fmt_u32(p, fs->sessions_done);
        prog_text5x7(fb, 8, 87, F_COL_CYAN, 0u, 0u, buf);

        prog_text5x7(fb, 8, 99, F_COL_GREEN, 0u, 0u, fs->running ? "RUNNING" : "PAUSED");

        eco_fb_rectfill(fb, 0, 116, 127, 116, F_COL_WHITE);
        eco_fb_text(fb, 4, 120, F_COL_WHITE, 1u, "B:BL CLK:IDM C:EXIT");
    }
}

#endif /* ECO_FOCUS_H */
