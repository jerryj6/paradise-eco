use crate::arc2::{rd_u16, rd_u32};
use crate::rom::{
    is_mylab_rom, EcoError, Result, Wave, MYLAB_XIP_FILE_END, MYLAB_XIP_FILE_START, XIP_FILE_END,
    XIP_FILE_START, XIP_VA_BASE,
};

/// Paradise-only Quality-of-Life (QoL) symbols & hook sites (None on MyLab).
#[derive(Debug, Clone)]
pub struct QolSymbols {
    pub reg_sitter_state: u32,
    pub reg_care_miss: u32,
    pub reg_bio_fuel: u32,
    pub reg_rtc_last: u32,
    pub reg_rtc_now: u32,
    pub fn_batt_get: u32,
    pub fn_get_gp: u32,
    pub fn_spend_gp: u32,
    pub fn_rtc_read: u32,
    pub fn_rtc_to_epoch: u32,
    pub fn_event_done: u32,
    pub fn_event_clear: u32,
    pub fn_event_req: u32,
    pub fn_is_ev_requested: u32,
    pub fn_is_ev_pending: u32,
    pub fn_get_chara_info: u32,
    pub fn_care_tick: u32,
    pub fn_daily_rollover: u32,
    pub fn_add_happy: u32,
    pub fn_catchup: u32,
    pub fn_tod: u32,
    pub defer_wake_done_bl: u32,
    pub sitter_penalty_bl: u32,
    pub tick_bl_1: u32,
    pub tick_bl_2: u32,
    pub rollover_bl: u32,
    pub sitter_gp_chk_bl: u32,
    pub sitter_now_epoch_bl_1: u32,
    pub sitter_now_epoch_bl_2: u32,
    pub sitter_spend_bl: u32,
    pub alert_sfx_sites: [u32; 2],
}

/// Dynamically resolved ROM layout, hook targets, helper functions, and SRAM globals
/// discovered purely via ARMv7-M Thumb-2 structural signatures (works across Wave 1, 2, 3, and MyLab).
#[derive(Debug, Clone)]
pub struct ResolvedRomSymbols {
    pub wave: Wave,
    pub is_mylab: bool,
    pub xip_file_start: usize,
    pub xip_slack_end_va: u32,
    pub fb_height: u16,
    pub pram_main_mode: bool,
    pub xip_slack_va: u32,
    pub stock_bl_lut_va: u32,
    pub stock_bl_max_duty: u16,
    pub rom_font_bitmaps: u32,
    pub bg_obj_id: u32,
    pub stock_settings_rows: [[u16; 6]; 3],
    pub stock_mylab_settings_rows: [[u32; 2]; 4],

    // SRAM globals
    pub reg_save_cfg: u32,
    pub reg_stock_cfg_byte: u32,
    pub reg_audio_gain: u32,
    pub reg_idle_base: u32,
    pub reg_bl_state: u32,
    pub reg_snd_tempo_div: u32,
    pub reg_dial_prev: u32,
    pub reg_adc_ready_flag: u32,
    pub reg_snd_tick: u32,
    pub reg_fps_stat: u32,
    pub reg_tick_80hz: u32,
    pub reg_fb_ptr: u32,
    pub reg_spi_lcd_handle: u32,
    pub ptr_settings_obj: u32,
    pub ptr_sound_obj: u32,
    pub ptr_contrast_obj: u32,
    pub scratch_base: u32,

    // ROM helper functions (even VA; add | 1 for Thumb calls)
    pub fn_adc_update: u32,
    pub fn_lcd_dma_rect: u32,
    pub fn_lcd_set_window: u32,
    pub fn_timer_cfg_ptr: u32,
    pub fn_timer_apply: u32,
    pub fn_timer_stop: u32,
    pub fn_btn_trig: u32,
    pub fn_sfx_play: u32,
    pub fn_state_set: u32,
    pub fn_substate_set: u32,
    pub fn_scene_draw: u32,
    pub fn_spr_clear_all: u32,
    pub fn_spr_spawn: u32,
    pub fn_dma_busy: u32,
    pub fn_dma_busy_inner: u32,
    pub fn_dma_start: u32,
    pub fn_te_wait: u32,
    pub fn_audio_step: u32,
    pub fn_save_flash: u32,
    pub fn_spi_ready: u32,
    pub fn_spi_reconf: u32,
    pub fn_spi_tx: u32,
    pub fn_gpio_set: u32,
    pub fn_set_next_scene: u32,
    pub fn_menu_get_item: u32,
    pub fn_menu_create: u32,
    pub fn_menu_set_cursor: u32,
    pub fn_menu_poll: u32,
    pub fn_menu_is_ok: u32,
    pub fn_str_lookup: u32,
    pub str_lookup_inner_bl: u32,
    pub fn_str_lookup_lang: u32,
    pub fn_flash_read: u32,
    pub fn_flash_erase: u32,
    pub fn_flash_write: u32,
    pub reg_lz4_stage_buf: u32,
    pub fn_malloc: u32,
    pub fn_free: u32,
    pub render_page_str_bl: u32,
    pub fn_fb_zero_fill: u32,
    pub fn_fb_get_ptr: u32,

    // Patch sites
    pub main_sync_start: Option<u32>,
    pub main_sync_end: Option<u32>,
    pub main_adc_call: Option<u32>,
    pub dma_clear_entry: Option<u32>,
    pub dma_clear_orig_target: Option<u32>,
    pub te_wait_loop1_nop: u32,
    pub fb_clear_rgb: u32,
    pub fb_layer0: u32,
    pub fb_layer0_ret: u32,
    pub fb_layer1: u32,
    pub uart0_bx_lr_sites: Vec<(u32, &'static str)>,
    pub uart0_printf_sites: Vec<(u32, &'static str)>,
    pub boot_printf_va: u32,
    pub dial_systick_va: u32,
    pub audio_systick_va: u32,
    pub idle_epilogue_va: Option<u32>,
    pub idle_timeouts_va: Option<u32>,
    pub fn_bl_set: u32,
    pub fn_bl_on_ubfx: u32,
    pub boot_contrast_site: Option<(u32, u32)>,
    pub boot_contrast_sound_combined: bool,
    pub extra_boot_contrast_sites: Vec<(u32, u32, bool)>,
    pub setup_bl_mov3_sites: Vec<u32>,
    pub fn_audio_set: u32,
    pub boot_sound_site: Option<(u32, u32)>,
    pub extra_boot_sound_sites: Vec<(u32, u32)>,
    pub bl_ui_init_patch: (u32, u32),
    pub bl_ui_update_patch: (u32, u32),
    pub bl_ui_draw: u32,
    pub snd_ui_init_patch: (u32, u32),
    pub snd_ui_update_patch: (u32, u32),
    pub snd_ui_draw: u32,
    pub set_menu_tbl_va: u32,
    pub set_menu_cnt_va: u32,
    pub set_menu_tbl_ref2_va: Option<u32>,
    pub set_menu_cnt_ref2_va: Option<u32>,
    pub set_item_sel_patch: (u32, u32, u32), // (start, end, branch_target)
    pub set_switch_tail_patch: (u32, u32, u32),
    pub set_ui_draw: u32,
    pub lz4_call_plain_va: u32,
    pub lz4_call_xor_va: u32,
    pub fn_lz4_decompress: u32,
    pub qol: Option<QolSymbols>,
}

pub fn decode_t32_branch(xip: &[u8], va: u32) -> Option<u32> {
    let off = (va.checked_sub(XIP_VA_BASE)?) as usize;
    if off + 4 > xip.len() {
        return None;
    }
    let hw1 = rd_u16(xip, off);
    let hw2 = rd_u16(xip, off + 2);
    if (hw1 & 0xF800) != 0xF000 || (hw2 & 0x9000) != 0x9000 {
        return None;
    }
    let s = ((hw1 >> 10) & 1) as i32;
    let imm10 = (hw1 & 0x3FF) as i32;
    let j1 = ((hw2 >> 13) & 1) as i32;
    let j2 = ((hw2 >> 11) & 1) as i32;
    let imm11 = (hw2 & 0x7FF) as i32;
    let i1 = 1 - (j1 ^ s);
    let i2 = 1 - (j2 ^ s);
    let mut imm = (s << 24) | (i1 << 23) | (i2 << 22) | (imm10 << 12) | (imm11 << 1);
    if s != 0 {
        imm -= 1 << 25;
    }
    Some((va as i64 + 4 + imm as i64) as u32)
}

pub fn decode_t32_bl(xip: &[u8], va: u32) -> Option<u32> {
    let off = (va.checked_sub(XIP_VA_BASE)?) as usize;
    if off + 4 > xip.len() {
        return None;
    }
    let hw1 = rd_u16(xip, off);
    let hw2 = rd_u16(xip, off + 2);
    if (hw1 & 0xF800) != 0xF000 || (hw2 & 0xD000) != 0xD000 {
        return None;
    }
    decode_t32_branch(xip, va)
}

pub fn decode_movw_movt(xip: &[u8], va: u32) -> Option<u32> {
    let off = (va.checked_sub(XIP_VA_BASE)?) as usize;
    if off + 8 > xip.len() {
        return None;
    }
    let h1 = rd_u16(xip, off);
    let h2 = rd_u16(xip, off + 2);
    if (h1 & 0xFBF0) != 0xF240 || (h2 & 0x8000) != 0 {
        return None;
    }
    let rd = (h2 >> 8) & 0xF;
    let lo = (((h1 & 0xF) as u32) << 12)
        | ((((h1 >> 10) & 1) as u32) << 11)
        | ((((h2 >> 12) & 7) as u32) << 8)
        | ((h2 & 0xFF) as u32);
    for d in [4usize, 6, 8] {
        if off + d + 4 > xip.len() {
            break;
        }
        let t1 = rd_u16(xip, off + d);
        let t2 = rd_u16(xip, off + d + 2);
        if (t1 & 0xFBF0) == 0xF2C0 && (t2 & 0x8000) == 0 && ((t2 >> 8) & 0xF) == rd {
            let hi = (((t1 & 0xF) as u32) << 12)
                | ((((t1 >> 10) & 1) as u32) << 11)
                | ((((t2 >> 12) & 7) as u32) << 8)
                | ((t2 & 0xFF) as u32);
            return Some((hi << 16) | lo);
        }
    }
    None
}

fn find_movw_movt_sram(xip: &[u8], start_va: u32, len: usize) -> Vec<u32> {
    let mut out = Vec::new();
    let Some(base) = start_va.checked_sub(XIP_VA_BASE) else {
        return out;
    };
    let mut rel = 0usize;
    while rel + 8 <= len && (base as usize) + rel + 8 <= xip.len() {
        if let Some(v) = decode_movw_movt(xip, start_va + rel as u32) {
            if (0x1800_0000..0x1803_0000).contains(&v) {
                out.push(v);
            }
        }
        rel += 2;
    }
    out
}

fn find_bls_in_range(xip: &[u8], start_va: u32, len: usize) -> Vec<(u32, u32)> {
    let mut out = Vec::new();
    let Some(base) = start_va.checked_sub(XIP_VA_BASE) else {
        return out;
    };
    let mut rel = 0usize;
    while rel + 4 <= len && (base as usize) + rel + 4 <= xip.len() {
        let va = start_va + rel as u32;
        if let Some(tgt) = decode_t32_bl(xip, va) {
            if (XIP_VA_BASE..XIP_VA_BASE + 0x000F_0000).contains(&tgt) {
                out.push((va, tgt));
            }
        }
        rel += 2;
    }
    out
}

fn find_movw_movt_refs(xip: &[u8], target: u32) -> Vec<u32> {
    let mut out = Vec::new();
    let lo = target & 0xFFFF;
    let hi = (target >> 16) & 0xFFFF;
    let mut off = 0usize;
    while off + 8 <= xip.len() {
        let h1 = rd_u16(xip, off);
        let h2 = rd_u16(xip, off + 2);
        if (h1 & 0xFBF0) == 0xF240 && (h2 & 0x8000) == 0 {
            let imm_lo = (((h1 & 0xF) as u32) << 12)
                | ((((h1 >> 10) & 1) as u32) << 11)
                | ((((h2 >> 12) & 7) as u32) << 8)
                | ((h2 & 0xFF) as u32);
            if imm_lo == lo {
                let rd = (h2 >> 8) & 0xF;
                for d in [4usize, 6, 8] {
                    if off + d + 4 > xip.len() {
                        break;
                    }
                    let t1 = rd_u16(xip, off + d);
                    let t2 = rd_u16(xip, off + d + 2);
                    if (t1 & 0xFBF0) == 0xF2C0 && (t2 & 0x8000) == 0 && ((t2 >> 8) & 0xF) == rd {
                        let imm_hi = (((t1 & 0xF) as u32) << 12)
                            | ((((t1 >> 10) & 1) as u32) << 11)
                            | ((((t2 >> 12) & 7) as u32) << 8)
                            | ((t2 & 0xFF) as u32);
                        if imm_hi == hi {
                            out.push(XIP_VA_BASE + off as u32);
                            break;
                        }
                    }
                }
            }
        }
        off += 2;
    }
    out
}

fn find_sram_ldrb_target(xip: &[u8], start_va: u32, len: usize) -> Option<u32> {
    let base = start_va.checked_sub(XIP_VA_BASE)? as usize;
    let mut rel = 0usize;
    while rel + 12 <= len && base + rel + 12 <= xip.len() {
        let va = start_va + rel as u32;
        if let Some(sram) = decode_movw_movt(xip, va) {
            if (0x1800_0000..0x1803_0000).contains(&sram) {
                let rd = (rd_u16(xip, base + rel + 2) >> 8) & 0xF;
                for d in [8usize, 10, 12, 14] {
                    if base + rel + d + 4 > xip.len() {
                        break;
                    }
                    let lw1 = rd_u16(xip, base + rel + d);
                    let lw2 = rd_u16(xip, base + rel + d + 2);
                    if (lw1 & 0xFFF0) == (0xF890 | rd) {
                        return Some(sram + (lw2 & 0xFFF) as u32);
                    }
                }
            }
        }
        rel += 2;
    }
    None
}

fn resolve_qol_symbols(xip: &[u8], save_base: u32, fn_sfx_play: u32) -> Result<QolSymbols> {
    let bat_str_va = *find_exact(xip, b"Battery %3d.%02dV\r\n\0")
        .first()
        .ok_or_else(|| err_sig("fn_batt_get", "Battery string not found"))?;
    let bat_ref = *find_movw_movt_refs(xip, bat_str_va)
        .first()
        .ok_or_else(|| err_sig("fn_batt_get", "Battery string reference not found"))?;
    let fn_batt_get = find_bls_in_range(xip, bat_ref - 0x40, 0x40)
        .last()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_batt_get", "Battery voltage getter BL not found"))?;

    let fn_raw_sfx = find_bls_in_range(xip, fn_sfx_play, 0x34)
        .first()
        .map(|&(_, t)| t)
        .unwrap_or(fn_sfx_play);
    let mut alert_sfx_hits = Vec::new();
    for hit_va in find_exact(xip, &[0x03, 0x20, 0x64, 0x21]) {
        let tgt = decode_t32_bl(xip, hit_va + 4);
        if tgt == Some(fn_sfx_play) || tgt == Some(fn_raw_sfx) {
            alert_sfx_hits.push(hit_va + 4);
        }
    }
    if alert_sfx_hits.len() != 2 {
        return Err(err_sig(
            "alert_sfx_sites",
            format!("Expected 2 SFX(3,100) attention sites, got {}", alert_sfx_hits.len()),
        ));
    }
    let alert_sfx_sites = [alert_sfx_hits[0], alert_sfx_hits[1]];

    let wake_str_va = *find_exact(xip, b"EM_REQ_WAKE\0")
        .first()
        .ok_or_else(|| err_sig("fn_catchup", "EM_REQ_WAKE string not found"))?;
    let wake_refs = find_movw_movt_refs(xip, wake_str_va);
    if wake_refs.len() < 7 {
        return Err(err_sig("fn_catchup", "Expected >=7 EM_REQ_WAKE references"));
    }
    let w3 = wake_refs[3];
    let w4 = wake_refs[4];
    let w5 = wake_refs[5];

    let fn_catchup = (2..=0x220u32)
        .step_by(2)
        .find_map(|d| {
            let cand = w3 - d;
            let o = (cand - XIP_VA_BASE) as usize;
            let prev = o.checked_sub(2).map(|p| rd_u16(xip, p)).unwrap_or(0);
            if rd_u16(xip, o) == 0xB580
                && rd_u16(xip, o + 2) == 0xB08E
                && (prev == 0x4770 || prev == 0xBD80 || prev == 0x0000 || (prev & 0xFF00) == 0xBD00)
            {
                Some(cand)
            } else {
                None
            }
        })
        .ok_or_else(|| err_sig("fn_catchup", "RTC catch-up prologue not found"))?;

    let reg_rtc_now_base = *find_movw_movt_sram(xip, fn_catchup + 0x5C, 0x10)
        .first()
        .ok_or_else(|| err_sig("reg_rtc_now", "RTC now base not found in fn_catchup"))?;
    let reg_rtc_now = reg_rtc_now_base + 8;
    let reg_rtc_last = save_base + 0x18;
    let cu_head_bls = find_bls_in_range(xip, fn_catchup + 0x60, 0x28);
    if cu_head_bls.len() < 3 {
        return Err(err_sig("fn_rtc_read", "Expected >=3 BLs in fn_catchup RTC block"));
    }
    let fn_rtc_read = cu_head_bls[0].1;
    let fn_rtc_to_epoch = cu_head_bls[1].1;

    let fn_is_ev_requested = find_bls_in_range(xip, w3 - 0x18, 0x18)
        .last()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_is_ev_requested", "EM_REQ_WAKE requested-check BL not found"))?;
    let fn_is_ev_pending = find_bls_in_range(xip, w4 - 0x28, 0x28)
        .last()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_is_ev_pending", "EM_REQ_WAKE pending-check BL not found"))?;
    let fn_event_req = decode_t32_bl(xip, w3 + 0x0E)
        .ok_or_else(|| err_sig("fn_event_req", "EM_REQ_WAKE req BL not found"))?;
    let defer_wake_done_bl = w4 + 0x10;
    let fn_event_done = decode_t32_bl(xip, defer_wake_done_bl)
        .ok_or_else(|| err_sig("fn_event_done", "EM_REQ_WAKE done BL not found"))?;

    let w5_bls = find_bls_in_range(xip, w5, 0x78);
    if w5_bls.len() < 8 {
        return Err(err_sig("fn_get_sitter", "Expected >=8 BLs after wake_refs[5]"));
    }
    let fn_get_bucket = w5_bls[5].1;
    let fn_get_sitter = w5_bls[6].1;
    let sitter_penalty_bl = w5_bls[7].0;
    let fn_add_happy = w5_bls[7].1;

    let fn_tod = find_bls_in_range(xip, fn_get_bucket, 0x14)
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_tod", "Time-of-day classifier BL not found"))?;
    let reg_sitter_state = find_sram_ldrb_target(xip, fn_get_sitter, 0x10)
        .ok_or_else(|| err_sig("reg_sitter_state", "DAT_18000d08 not decoded in fn_get_sitter"))?;
    let fn_get_gp = fn_get_sitter + 0x10;

    let loop_cmp_va = find_exact(
        &xip[(w5 - XIP_VA_BASE) as usize..(w5 - XIP_VA_BASE) as usize + 0x260],
        &[0xB0, 0xF5, 0xB4, 0x6F], // cmp.w r0, #0x5a0
    )
    .first()
    .map(|&rel| w5 + (rel - XIP_VA_BASE))
    .ok_or_else(|| err_sig("fn_care_tick", "Catch-up 0x5a0 loop cmp not found"))?;
    let tail_bls = find_bls_in_range(xip, loop_cmp_va, 0x90);
    if tail_bls.len() < 4 || tail_bls[1].1 != tail_bls[2].1 {
        return Err(err_sig("fn_care_tick", "Expected matching care_tick BLs in catch-up tail"));
    }
    let tick_bl_1 = tail_bls[1].0;
    let tick_bl_2 = tail_bls[2].0;
    let fn_care_tick = tail_bls[1].1;
    let rollover_bl = tail_bls[3].0;
    let fn_daily_rollover = tail_bls[3].1;
    let fn_event_clear = find_bls_in_range(xip, wake_refs[6], 0x20)
        .get(1)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_event_clear", "EM_REQ_WAKE clear BL in rollover not found"))?;

    let sitter_gp_chk_bl = find_callers_of(xip, fn_get_gp)
        .into_iter()
        .find(|&va| {
            let o = (va - XIP_VA_BASE) as usize;
            o + 10 <= xip.len() && xip[o + 4..o + 8] == [0x80, 0x08, 0x4A, 0x28] // lsrs r0,r0,#2; cmp r0,#0x4a
        })
        .ok_or_else(|| err_sig("sitter_gp_chk_bl", "Sitter 300 GP check not found"))?;

    let sitter_now_epoch_bl_1 = sitter_gp_chk_bl - 0x100;
    let sitter_now_epoch_bl_2 = sitter_gp_chk_bl + 0x268;
    if decode_t32_bl(xip, sitter_now_epoch_bl_1) != Some(fn_rtc_to_epoch)
        || decode_t32_bl(xip, sitter_now_epoch_bl_2) != Some(fn_rtc_to_epoch)
    {
        return Err(err_sig("sitter_now_epoch_bl", "Sitter rtc_to_epoch BL offsets mismatch"));
    }
    let fn_get_chara_info = decode_t32_bl(xip, sitter_gp_chk_bl - 0xCE)
        .ok_or_else(|| err_sig("fn_get_chara_info", "Sitter chara_info BL not found"))?;

    let sitter_win_start = sitter_gp_chk_bl + 0x380;
    let sitter_win = &xip[(sitter_win_start - XIP_VA_BASE) as usize
        ..(sitter_gp_chk_bl - XIP_VA_BASE) as usize + 0x3B0];
    let sitter_spend_bl = if let Some(&rel) = find_exact(sitter_win, &[0x4F, 0xF4, 0x96, 0x70]).first() {
        sitter_win_start + (rel - XIP_VA_BASE) + 4
    } else if let Some(&rel) = find_exact(
        sitter_win,
        &[0x4F, 0xF6, 0xD4, 0x60, 0xCF, 0xF6, 0xFF, 0x70],
    )
    .first()
    {
        sitter_win_start + (rel - XIP_VA_BASE) + 8
    } else {
        return Err(err_sig("sitter_spend_bl", "Sitter 300 GP mov.w not found"));
    };
    let fn_spend_gp = decode_t32_bl(xip, sitter_spend_bl)
        .ok_or_else(|| err_sig("fn_spend_gp", "Sitter spend_gp BL invalid"))?;

    let om_va = *find_exact(xip, b"OSEWAMISS CHECK")
        .first()
        .ok_or_else(|| err_sig("reg_care_miss", "OSEWAMISS CHECK not found"))?;
    let om_ref = *find_movw_movt_refs(xip, om_va)
        .first()
        .ok_or_else(|| err_sig("reg_care_miss", "OSEWAMISS CHECK ref not found"))?;
    let reg_care_miss = find_sram_ldrb_target(xip, om_ref - 0x40, 0x60)
        .ok_or_else(|| err_sig("reg_care_miss", "DAT_18000d16 not found near OSEWAMISS CHECK"))?;

    let mut reg_bio_fuel = 0u32;
    let ct_bls = find_bls_in_range(xip, fn_care_tick, 0x700);
    for (bva, tgt) in ct_bls {
        let bo = (bva - XIP_VA_BASE) as usize;
        if bo >= 2
            && rd_u16(xip, bo - 2) == 0x2001 // movs r0, #1
            && tgt > XIP_VA_BASE
            && (tgt - XIP_VA_BASE) as usize + 0x50 <= xip.len()
        {
            let to = (tgt - XIP_VA_BASE) as usize;
            if !find_exact(&xip[to..to + 0x50], &[0x3C, 0x28]).is_empty()
                || !find_exact(&xip[to..to + 0x50], &[0x3C, 0x20]).is_empty()
            {
                if let Some(bf) = find_sram_ldrb_target(xip, tgt, 0x20) {
                    reg_bio_fuel = bf;
                    break;
                }
            }
        }
    }
    if reg_bio_fuel == 0 {
        return Err(err_sig("reg_bio_fuel", "Bio-Fuel SRAM byte not found in fn_care_tick"));
    }

    Ok(QolSymbols {
        reg_sitter_state,
        reg_care_miss,
        reg_bio_fuel,
        reg_rtc_last,
        reg_rtc_now,
        fn_batt_get,
        fn_get_gp,
        fn_spend_gp,
        fn_rtc_read,
        fn_rtc_to_epoch,
        fn_event_done,
        fn_event_clear,
        fn_event_req,
        fn_is_ev_requested,
        fn_is_ev_pending,
        fn_get_chara_info,
        fn_care_tick,
        fn_daily_rollover,
        fn_add_happy,
        fn_catchup,
        fn_tod,
        defer_wake_done_bl,
        sitter_penalty_bl,
        tick_bl_1,
        tick_bl_2,
        rollover_bl,
        sitter_gp_chk_bl,
        sitter_now_epoch_bl_1,
        sitter_now_epoch_bl_2,
        sitter_spend_bl,
        alert_sfx_sites,
    })
}

// Both sites are replaced together. Require a unique timeout sequence and
// verify the exact instructions the idle trampoline will replay.
fn idle_timeout_site(xip: &[u8]) -> Option<u32> {
    let hits = find_exact(xip, &[0xC8, 0x20, 0x08, 0x82, 0x4F, 0xF4, 0x16, 0x70, 0xC8, 0x81]);
    let &[va] = hits.as_slice() else { return None };
    let off = va.checked_sub(XIP_VA_BASE + 0x40)? as usize;
    (xip.get(off..off + 4)? == [0x06, 0xb0, 0x80, 0xbd]).then_some(va)
}

#[test]
fn idle_sites_must_be_unique_and_match_the_trampoline() {
    let mut xip = vec![0; 0x100];
    let timeout = [0xc8, 0x20, 0x08, 0x82, 0x4f, 0xf4, 0x16, 0x70, 0xc8, 0x81];
    xip[0x50..0x5a].copy_from_slice(&timeout);
    assert_eq!(idle_timeout_site(&xip), None);
    xip[0x10..0x14].copy_from_slice(&[6, 0xb0, 0x80, 0xbd]);
    assert_eq!(idle_timeout_site(&xip), Some(XIP_VA_BASE + 0x50));
    xip[0x90..0x9a].copy_from_slice(&timeout);
    assert_eq!(idle_timeout_site(&xip), None);
}

fn find_exact(xip: &[u8], pat: &[u8]) -> Vec<u32> {
    let mut out = Vec::new();
    if pat.is_empty() || pat.len() > xip.len() {
        return out;
    }
    let mut i = 0usize;
    while i + pat.len() <= xip.len() {
        if &xip[i..i + pat.len()] == pat {
            out.push(XIP_VA_BASE + i as u32);
            i += 2;
        } else {
            i += 1;
        }
    }
    out
}

fn find_masked(xip: &[u8], pat: &[u8], mask: &[u8]) -> Vec<u32> {
    let mut out = Vec::new();
    let n = pat.len();
    if n == 0 || n != mask.len() || n > xip.len() {
        return out;
    }
    let mut i = 0usize;
    while i + n <= xip.len() {
        let mut ok = true;
        for j in 0..n {
            if (xip[i + j] & mask[j]) != (pat[j] & mask[j]) {
                ok = false;
                break;
            }
        }
        if ok {
            out.push(XIP_VA_BASE + i as u32);
        }
        i += 2;
    }
    out
}

fn find_callers_of(xip: &[u8], target_va: u32) -> Vec<u32> {
    let mut out = Vec::new();
    let mut off = 0usize;
    while off + 4 <= xip.len() {
        let va = XIP_VA_BASE + off as u32;
        if decode_t32_bl(xip, va) == Some(target_va) {
            out.push(va);
        }
        off += 2;
    }
    out
}

fn err_sig(symbol: &'static str, msg: impl Into<String>) -> EcoError {
    EcoError::SignatureNotFound {
        symbol,
        reason: msg.into(),
    }
}

/// Resolve every required XIP hook site, helper function, and SRAM global dynamically.
pub fn resolve_symbols(rom: &[u8]) -> Result<ResolvedRomSymbols> {
    if is_mylab_rom(rom) {
        return resolve_mylab_symbols(rom);
    }
    let xip = &rom[XIP_FILE_START..XIP_FILE_END];

    // 1. Slack base (64-byte aligned past end of stock XIP)
    let mut xip_end = xip.len();
    while xip_end > 0 && xip[xip_end - 1] == 0xFF {
        xip_end -= 1;
    }
    let xip_slack_va = XIP_VA_BASE + (((xip_end + 63) & !63) as u32);

    // 2. Stock Backlight LUT (15, 30, 45, 55, 65, 80, 95, max_duty)
    let bl_lut_prefix: [u8; 14] = [
        15, 0, 30, 0, 45, 0, 55, 0, 65, 0, 80, 0, 95, 0,
    ];
    let bl_hits = find_exact(xip, &bl_lut_prefix);
    let stock_bl_lut_va = *bl_hits
        .first()
        .ok_or_else(|| err_sig("stock_bl_lut", "15..95 backlight LUT not found"))?;
    let stock_bl_max_duty = rd_u16(xip, (stock_bl_lut_va - XIP_VA_BASE) as usize + 14);

    // 3. Built-in 8x8 2bpp ASCII font bitmap table (exact 48B match for ' ', '!', '"' across W1/W2/W3)
    let font8x8_sig: [u8; 48] = [
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x80, 0x02, 0x40, 0x02, 0x40, 0x02,
        0x80, 0x02, 0x54, 0x09, 0xA0, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00,
    ];
    let rom_font_bitmaps = *find_exact(xip, &font8x8_sig)
        .first()
        .ok_or_else(|| err_sig("rom_font_bitmaps", "8x8 ASCII font bitmap not found"))?;

    // 4. DMA / TE LCD primitives (`dma_start`: mov ip,r0; movs r0,#0; movs r1,#0; movs r2,#0x7f; movs r3,#0x7f; str.w ip,[sp])
    let dma_start_sig: [u8; 18] = [
        0x80, 0xB5, 0x82, 0xB0, 0x84, 0x46, 0x00, 0x20, 0x00, 0x21, 0x7F, 0x22, 0x7F, 0x23, 0xCD,
        0xF8, 0x00, 0xC0,
    ];
    let fn_dma_start = *find_exact(xip, &dma_start_sig)
        .first()
        .ok_or_else(|| err_sig("fn_dma_start", "128x128 LCD DMA start wrapper not found"))?;
    let fn_lcd_dma_rect = decode_t32_bl(xip, fn_dma_start + 18)
        .ok_or_else(|| err_sig("fn_lcd_dma_rect", "BL inside fn_dma_start invalid"))?;

    // `fn_dma_busy` is right at `fn_dma_start - 0x14` (`push {r7,lr}; bl inner; pop {r7,pc}`)
    let fn_dma_busy = fn_dma_start - 0x14;
    let fn_dma_busy_inner = decode_t32_bl(xip, fn_dma_busy + 2)
        .ok_or_else(|| err_sig("fn_dma_busy_inner", "BL inside fn_dma_busy invalid"))?;

    // `fn_te_wait` is right after `fn_dma_start` (`push {r7,lr}; nop; movs r0,#0x1a; bl ...`)
    let te_sig: [u8; 6] = [0x80, 0xB5, 0x00, 0xBF, 0x1A, 0x20];
    let fn_te_wait = find_exact(&xip[(fn_dma_start - XIP_VA_BASE) as usize..(fn_dma_start - XIP_VA_BASE) as usize + 0x40], &te_sig)
        .first()
        .map(|&rel| fn_dma_start + (rel - XIP_VA_BASE))
        .ok_or_else(|| err_sig("fn_te_wait", "TE sync helper not found"))?;
    let te_wait_loop1_nop = fn_te_wait + 0x0C; // `00 bf` before `f9 e7`

    // Check `dma_clear_entry` (right before `fn_dma_busy`: `b.w FN_SLOW_LCD_CLR`)
    let dma_clear_entry = if let Some(tgt) = decode_t32_branch(xip, fn_dma_busy - 4) {
        if tgt >= XIP_VA_BASE && tgt < XIP_VA_BASE + 0x000B_0000 {
            Some((fn_dma_busy - 4, tgt))
        } else {
            None
        }
    } else {
        None
    };

    // `lcd_write_cmd` is called right at the start of `fn_lcd_dma_rect` (`+0x74`), holding the SPI helpers;
    // `fn_lcd_set_window` (ST7735S CASET 0x2A / RASET 0x2B / RAMWR 0x2C) immediately follows (`push.w {r4-r8, lr}; sub sp, #8`)!
    let lcd_rect_bls = find_bls_in_range(xip, fn_lcd_dma_rect, 0x40);
    let fn_lcd_write_cmd = lcd_rect_bls
        .iter()
        .map(|&(_, t)| t)
        .find(|&t| t > fn_lcd_dma_rect && t < fn_lcd_dma_rect + 0x100)
        .ok_or_else(|| err_sig("fn_lcd_write_cmd", "ST7735S cmd helper not found"))?;
    let set_win_sig: [u8; 6] = [0x2D, 0xE9, 0xF0, 0x41, 0x82, 0xB0];
    let fn_lcd_set_window = find_exact(
        &xip[(fn_lcd_write_cmd - XIP_VA_BASE) as usize..(fn_lcd_write_cmd - XIP_VA_BASE) as usize + 0x120],
        &set_win_sig,
    )
    .first()
    .map(|&rel| fn_lcd_write_cmd + (rel - XIP_VA_BASE))
    .ok_or_else(|| err_sig("fn_lcd_set_window", "ST7735S CASET/RASET window setter not found"))?;

    let win_sram = find_movw_movt_sram(xip, fn_lcd_write_cmd, 0x80);
    let reg_spi_lcd_handle = *win_sram
        .first()
        .ok_or_else(|| err_sig("reg_spi_lcd_handle", "SPI handle not found in lcd_write_cmd"))?;
    let win_bls = find_bls_in_range(xip, fn_lcd_write_cmd, 0x80);
    if win_bls.len() < 6 {
        return Err(err_sig("spi_helpers", "Expected >=6 BLs in fn_lcd_write_cmd"));
    }
    let fn_spi_ready = win_bls[0].1;
    let fn_spi_reconf = win_bls[2].1;
    let fn_gpio_set = win_bls[4].1;
    let fn_spi_tx = win_bls[5].1;

    // 5. Framebuffer clear functions (`fb_clear_rgb` exact 16B signature across W1/W2/W3!)
    let (fb_clear_rgb, fb_layer0, fb_layer0_ret, fb_layer1, reg_fb_ptr, fn_fb_zero_fill, fn_fb_get_ptr) = {
        let fb_clr_sig: [u8; 16] = [
            0x04, 0x39, 0x4F, 0xF4, 0x00, 0x52, 0x00, 0xBF, 0x01, 0x3A, 0x41, 0xF8, 0x04, 0x0F,
            0xFB, 0xD1,
        ];
        let clr_va = *find_exact(xip, &fb_clr_sig)
            .first()
            .ok_or_else(|| err_sig("fb_clear_rgb", "32 KB framebuffer clear loop not found"))?;
        let fb_sram = find_movw_movt_sram(xip, clr_va - 0x40, 0x40);
        let fb_ptr = *fb_sram
            .first()
            .ok_or_else(|| err_sig("reg_fb_ptr", "REG_FB_PTR not found before fb_clear_rgb"))?;
        let zero_fill = clr_va - 0x3C;
        let get_ptr = (0..xip.len().saturating_sub(12))
            .step_by(2)
            .find_map(|o| {
                let va = XIP_VA_BASE + o as u32;
                if decode_movw_movt(xip, va) == Some(fb_ptr)
                    && rd_u16(xip, o + 8) == 0x6800
                    && rd_u16(xip, o + 10) == 0x4770
                {
                    Some(va)
                } else {
                    None
                }
            })
            .unwrap_or(0);
        (clr_va, clr_va + 0x3A, clr_va + 0x4A, clr_va + 0x62, fb_ptr, zero_fill, get_ptr)
    };

    // 6. Backlight & Audio hardware drivers (`fn_bl_set`, `fn_bl_on_ubfx`, `fn_audio_set`)
    let bl_set_pre: [u8; 8] = [0x80, 0xB5, 0x86, 0xB0, 0x8D, 0xF8, 0x17, 0x00];
    let bl_set_post: [u8; 8] = [0x00, 0x78, 0xC0, 0x07, 0x50, 0xB1, 0xFF, 0xE7];
    let fn_bl_set = find_exact(xip, &bl_set_pre)
        .into_iter()
        .find(|&va| {
            let o = (va - XIP_VA_BASE) as usize;
            o + 24 <= xip.len() && xip[o + 16..o + 24] == bl_set_post
        })
        .ok_or_else(|| err_sig("fn_bl_set", "Backlight setter signature not found"))?;
    let ubfx_sig: [u8; 4] = [0xC0, 0xF3, 0x42, 0x00]; // `ubfx r0, r0, #1, #3`
    let fn_bl_on_ubfx = find_exact(
        &xip[(fn_bl_set - XIP_VA_BASE) as usize..(fn_bl_set - XIP_VA_BASE) as usize + 0x200],
        &ubfx_sig,
    )
    .first()
    .map(|&rel| fn_bl_set + (rel - XIP_VA_BASE))
    .ok_or_else(|| err_sig("fn_bl_on_ubfx", "ubfx r0,r0,#1,#3 not found near fn_bl_set"))?;

    let bl_set_sram = find_movw_movt_sram(xip, fn_bl_set, 0x60);
    let reg_bl_state = *bl_set_sram
        .first()
        .ok_or_else(|| err_sig("reg_bl_state", "REG_BL_STATE not found in fn_bl_set"))?;
    let bl_set_bls = find_bls_in_range(xip, fn_bl_set, 0x90);
    if bl_set_bls.len() < 2 {
        return Err(err_sig("fn_timer_cfg_ptr", "Expected >=2 BLs in fn_bl_set"));
    }
    let fn_timer_cfg_ptr = bl_set_bls[0].1;
    let fn_timer_apply = bl_set_bls[1].1;
    let fn_timer_stop = fn_timer_apply + 0x54;

    // `fn_audio_set` exact signature (`sub sp,#0x14; str r0,[sp,#0x10]; movs r0,#0x64; strh.w r0,[sp,#0xe]`)
    let aud_set_sig: [u8; 16] = [
        0x85, 0xB0, 0x04, 0x90, 0x64, 0x20, 0xAD, 0xF8, 0x0E, 0x00, 0x04, 0x98, 0x02, 0x90, 0x03,
        0x28,
    ];
    let fn_audio_set = *find_exact(xip, &aud_set_sig)
        .first()
        .ok_or_else(|| err_sig("fn_audio_set", "Audio gain setter signature not found"))?;
    let reg_audio_gain = *find_movw_movt_sram(xip, fn_audio_set + 0x68, 0x30)
        .first()
        .ok_or_else(|| err_sig("reg_audio_gain", "REG_AUDIO_GAIN not found at tail of fn_audio_set"))?;

    // 7. `fn_save_flash` via exact 12-byte caller sequence (`0079 4008 c007 58b1 ffe7 0120 BL`)
    let save_caller_sig: [u8; 12] = [
        0x00, 0x79, 0x40, 0x08, 0xC0, 0x07, 0x58, 0xB1, 0xFF, 0xE7, 0x01, 0x20,
    ];
    let save_caller = *find_exact(xip, &save_caller_sig)
        .first()
        .ok_or_else(|| err_sig("fn_save_flash", "Save-flash caller pattern not found"))?;
    let fn_save_flash = decode_t32_bl(xip, save_caller + 12)
        .ok_or_else(|| err_sig("fn_save_flash", "BL to fn_save_flash invalid"))?;

    // 8. 1 kHz SysTick callbacks (`dial_systick`, `audio_systick`) + `fn_adc_update`
    // Exact signature of `dial_systick`: `push {r7,lr}; sub sp,#8; movs r0,#0x20; bl ...; str r0,[sp]; movs r0,#0x21`
    let dial_pre: [u8; 6] = [0x80, 0xB5, 0x82, 0xB0, 0x20, 0x20];
    let dial_post: [u8; 4] = [0x00, 0x90, 0x21, 0x20];
    let dial_systick_va = find_exact(xip, &dial_pre)
        .into_iter()
        .find(|&va| {
            let o = (va - XIP_VA_BASE) as usize;
            o + 14 <= xip.len() && xip[o + 10..o + 14] == dial_post
        })
        .ok_or_else(|| err_sig("dial_systick", "1 kHz P2.0/P2.1 dial callback not found"))?;
    let dial_sram = find_movw_movt_sram(xip, dial_systick_va, 0x70);
    if dial_sram.len() < 3 {
        return Err(err_sig("reg_dial_prev", "Dial SRAM globals not found"));
    }
    // `dial_sram`: [anchor, prev, detent] -> reg_dial_prev = min(anchor, prev)
    let reg_dial_prev = dial_sram[0].min(dial_sram[1]);

    // `audio_systick`: `push {r7,lr}; movw/movt r0, snd_init; ldrb r0,[r0]; cbz ...`
    // Exact sequence inside `audio_systick`: `ldrh r1, [r1, #6]` (`c9 88`) + `cmp r0, r1` (`88 42`)
    let aud_st_inner: [u8; 6] = [0xC9, 0x88, 0x88, 0x42, 0x00, 0xDB];
    let aud_st_inner_msk: [u8; 6] = [0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xFF];
    let aud_st_hit = find_masked(xip, &aud_st_inner, &aud_st_inner_msk)
        .into_iter()
        .find(|&va| {
            // Confirm preceded within 0x50 bytes by `push {r7, lr}` (`80 b5`) and followed by a BL (`fn_audio_step`)
            !find_bls_in_range(xip, va, 0x18).is_empty()
        })
        .ok_or_else(|| err_sig("audio_systick", "1 kHz audio SysTick callback not found"))?;
    let audio_systick_va = (2..=0x50u32)
        .step_by(2)
        .find_map(|d| {
            let cand = aud_st_hit - d;
            let o = (cand - XIP_VA_BASE) as usize;
            if rd_u16(xip, o) == 0xB580 && (o < 2 || rd_u16(xip, o - 2) == 0x0000 || rd_u16(xip, o - 2) == 0xBD80 || rd_u16(xip, o - 2) == 0x4770) {
                Some(cand)
            } else {
                None
            }
        })
        .ok_or_else(|| err_sig("audio_systick_entry", "Prologue of audio_systick not found"))?;
    let aud_st_sram = find_movw_movt_sram(xip, audio_systick_va, 0x60);
    let reg_snd_tick = *aud_st_sram
        .first()
        .ok_or_else(|| err_sig("reg_snd_tick", "REG_SND_TICK not found"))?;
    let reg_snd_tempo_div = aud_st_sram
        .get(1)
        .map(|&v| v + 6)
        .ok_or_else(|| err_sig("reg_snd_tempo_div", "REG_SND_TEMPO_DIV not found"))?;
    let fn_audio_step = find_bls_in_range(xip, aud_st_hit, 0x18)
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_audio_step", "fn_audio_step BL not found"))?;

    // `reg_adc_ready_flag` is right at `reg_snd_tick - 0x20` (`+0=ready, +1=active, +2=snd_init, +4=snd_playing`)
    // Verify by locating `fn_adc_update` (loads `reg_adc_ready_flag + 1` and `reg_adc_ready_flag`)!
    let reg_adc_ready_flag = reg_snd_tick - 0x20;
    let fn_adc_update = (0..xip.len().saturating_sub(0x30))
        .step_by(2)
        .find_map(|o| {
            let va = XIP_VA_BASE + o as u32;
            if rd_u16(xip, o) == 0xB580 {
                let srams = find_movw_movt_sram(xip, va, 0x34);
                if srams.len() >= 2
                    && srams[0] == reg_adc_ready_flag + 1
                    && srams[1] == reg_adc_ready_flag
                {
                    return Some(va);
                }
            }
            None
        })
        .ok_or_else(|| err_sig("fn_adc_update", "SAR ADC update routine not found"))?;

    // 9. SETTINGS / BRIGHTNESS / SOUND Scene Table + Hooks
    // Match `set_switch_tail`: `ldr r0,[sp,#0x3c]; movw r1,#0x7ff0; cmp r0,r1` followed at +0x124 by `str r1,[r2,#4]; movs r1,#3; str r1,[r2]`
    let sw_tail_sig: [u8; 8] = [0x0F, 0x98, 0x47, 0xF6, 0xF0, 0x71, 0x88, 0x42];
    let tbl_cnt_sig: [u8; 6] = [0x51, 0x60, 0x03, 0x21, 0x11, 0x60];
    let set_switch_tail_va = find_exact(xip, &sw_tail_sig)
        .into_iter()
        .find(|&va| {
            let o = (va - XIP_VA_BASE) as usize;
            o + 0x12A <= xip.len() && xip[o + 0x124..o + 0x12A] == tbl_cnt_sig
        })
        .ok_or_else(|| err_sig("set_switch_tail", "SETTINGS 0x7ff0 state switch tail not found"))?;
    let set_menu_tbl_va = set_switch_tail_va + 0x11C;
    let set_menu_cnt_va = set_menu_tbl_va + 0x0A;
    let set_item_sel_va = set_menu_tbl_va + 0xC6;

    // Decode `b <exit>` at `set_switch_tail_va + 0x0A` (16-bit unconditional B: `0xE000..0xE7FF`)
    let decode_t16_b = |va: u32| -> u32 {
        let hw = rd_u16(xip, (va - XIP_VA_BASE) as usize);
        let mut imm = ((hw & 0x7FF) as i32) << 1;
        if (imm & 0x800) != 0 {
            imm -= 0x1000;
        }
        (va as i64 + 4 + imm as i64) as u32
    };
    let set_switch_exit = decode_t16_b(set_switch_tail_va + 0x0A);

    // Extract stock 3-row SETTINGS menu table verbatim (automatically gets exact Wave 1/2/3 scene IDs!)
    let stock_menu_tbl_va = decode_movw_movt(xip, set_menu_tbl_va)
        .ok_or_else(|| err_sig("stock_menu_tbl", "MOVW/MOVT for SETTINGS menu table invalid"))?;
    let mut stock_settings_rows = [[0u16; 6]; 3];
    for r in 0..3 {
        let base = (stock_menu_tbl_va - XIP_VA_BASE) as usize + r * 12;
        for c in 0..6 {
            stock_settings_rows[r][c] = rd_u16(xip, base + c * 2);
        }
    }
    let snd_scene_id = stock_settings_rows[0][2] as u32;
    let bl_scene_id = stock_settings_rows[1][2] as u32;

    let ptr_settings_obj = *find_movw_movt_sram(xip, set_switch_tail_va + 0x10, 0x20)
        .first()
        .ok_or_else(|| err_sig("ptr_settings_obj", "PTR_SETTINGS_OBJ not found"))?;
    let sel_bls = find_bls_in_range(xip, set_item_sel_va, 0x40);
    if sel_bls.len() < 3 {
        return Err(err_sig("settings_helpers", "Expected >=3 BLs at set_item_sel"));
    }
    let fn_menu_get_item = sel_bls[0].1;
    let fn_set_next_scene = sel_bls[1].1;
    let fn_state_set = sel_bls[2].1;
    let fn_substate_set = fn_state_set + 0x30;
    let set_item_sel_end = set_item_sel_va + 0x26;
    let set_item_sel_branch = set_item_sel_va + 0x58;

    // Resolve Bandai OEM Menu Widget Engine + Dynamic String Table Hook (`state == 1000`)
    let set_bls = find_bls_in_range(xip, set_menu_tbl_va, 0xC6);
    if set_bls.len() < 6 {
        return Err(err_sig("oem_menu", "Expected >=6 BLs in SETTINGS state 1000"));
    }
    let fn_menu_create = set_bls[0].1;
    let fn_menu_set_cursor = set_bls[1].1;
    let fn_menu_poll = set_bls[4].1;
    let fn_menu_is_ok = set_bls[5].1;

    let cursor_bls = find_bls_in_range(xip, fn_menu_set_cursor, 0x90);
    let fn_render_page = cursor_bls
        .get(2)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_render_page", "fn_render_page BL not found in fn_menu_set_cursor"))?;
    let rp_bls = find_bls_in_range(xip, fn_render_page, 0x120);
    if rp_bls.len() < 5 {
        return Err(err_sig("fn_render_page_bls", "Expected >=5 BLs in fn_render_page"));
    }
    let render_page_str_bl = rp_bls[3].0;
    let fn_str_lookup = rp_bls[3].1;
    let fn_set_text_ptr = rp_bls[4].1;

    let mc_impl = find_bls_in_range(xip, fn_menu_create, 0x50)
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("menu_create_impl", "menu_create_impl BL not found"))?;
    let fn_malloc = find_bls_in_range(xip, mc_impl, 0x80)
        .get(2)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_malloc", "fn_malloc BL not found in menu_create_impl"))?;
    let txt_fmt_bls = find_bls_in_range(xip, fn_set_text_ptr - 0x78, 0x78);
    let fn_free = txt_fmt_bls
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_free", "fn_free BL not found in txt_fmt"))?;
    if txt_fmt_bls.get(2).map(|&(_, t)| t) != Some(fn_malloc) {
        return Err(err_sig("fn_free", "fn_malloc cross-check failed in txt_fmt"));
    }

    // Locate scene table entries for SOUND (`snd_scene_id`), BRIGHTNESS (`bl_scene_id`), and SETTINGS!
    let psid_snd_str = find_exact(xip, b"PSID_SETTING_SETSOUNDLEVEL\x00")
        .into_iter()
        .next()
        .ok_or_else(|| err_sig("scene_table", "PSID_SETTING_SETSOUNDLEVEL string not found"))?;
    let psid_snd_ref = find_exact(xip, &psid_snd_str.to_le_bytes())
        .into_iter()
        .find(|&va| {
            let o = (va - XIP_VA_BASE) as usize;
            o + 24 <= xip.len() && rd_u32(xip, o + 4) == snd_scene_id
        })
        .or_else(|| find_exact(xip, &psid_snd_str.to_le_bytes()).into_iter().next())
        .ok_or_else(|| err_sig("scene_table_ptr", "Pointer to PSID_SETTING_SETSOUNDLEVEL not found"))?;
    let scan_start = ((psid_snd_ref - XIP_VA_BASE) as usize).saturating_sub(28 * 35);
    let scan_end = ((psid_snd_ref - XIP_VA_BASE) as usize + 28 * 10).min(xip.len() - 28);

    let find_scene = |sid: u32| -> Option<(u32, u32, u32)> {
        let mut o = scan_start;
        while o + 24 <= scan_end {
            if rd_u32(xip, o + 4) == sid {
                let init = rd_u32(xip, o + 8) & !1;
                let upd = rd_u32(xip, o + 12) & !1;
                let draw = rd_u32(xip, o + 16) & !1;
                if (XIP_VA_BASE..XIP_VA_BASE + 0x000B_0000).contains(&init)
                    && (XIP_VA_BASE..XIP_VA_BASE + 0x000B_0000).contains(&draw)
                {
                    return Some((init, upd, draw));
                }
            }
            o += 4;
        }
        None
    };

    let (snd_scene_init, snd_scene_upd, snd_ui_draw) =
        find_scene(snd_scene_id).ok_or_else(|| err_sig("snd_scene", "SOUND scene descriptor not found"))?;
    let (bl_scene_init, bl_scene_upd, bl_ui_draw) =
        find_scene(bl_scene_id).ok_or_else(|| err_sig("bl_scene", "BRIGHTNESS scene descriptor not found"))?;

    // Find `set_ui_draw` (calls `fn_scene_draw` with `ptr_settings_obj`!)
    let fn_scene_draw = find_bls_in_range(xip, bl_ui_draw, 0x18)
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_scene_draw", "BL inside bl_ui_draw not found"))?;
    let fn_spr_clear_all = fn_scene_draw - 0x1A4;

    let set_ui_draw = (0..xip.len().saturating_sub(0x18))
        .step_by(2)
        .find_map(|o| {
            let va = XIP_VA_BASE + o as u32;
            if rd_u16(xip, o) == 0xB580
                && decode_movw_movt(xip, va + 2) == Some(ptr_settings_obj)
                && decode_t32_bl(xip, va + 0x0E) == Some(fn_scene_draw)
            {
                Some(va)
            } else {
                None
            }
        })
        .ok_or_else(|| err_sig("set_ui_draw", "SETTINGS scene draw callback not found"))?;

    // Extract SRAM globals & helper pointers from `bl_scene_init` and `snd_scene_init`
    let bl_init_sram = find_movw_movt_sram(xip, bl_scene_init, 0xF0);
    if bl_init_sram.len() < 3 {
        return Err(err_sig("bl_init_sram", "SRAM globals missing in bl_scene_init"));
    }
    let ptr_contrast_obj = bl_init_sram[0];
    let reg_idle_base = bl_init_sram[1];
    let save_base = bl_init_sram[2];
    let reg_save_cfg = save_base + 4;

    let snd_init_sram = find_movw_movt_sram(xip, snd_scene_init, 0x80);
    let ptr_sound_obj = *snd_init_sram
        .first()
        .ok_or_else(|| err_sig("ptr_sound_obj", "PTR_SOUND_OBJ not found"))?;

    let bl_init_bls = find_bls_in_range(xip, bl_scene_init, 0xE0);
    let fn_spr_spawn = bl_init_bls
        .get(5)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_spr_spawn", "fn_spr_spawn not found in bl_scene_init"))?;

    // Pink gingham background object ID = immediate loaded into r2 right before the FIRST `bl fn_spr_spawn`!
    // Supports both `movw r2, #imm16` (W1=0x275, W3=0x2BA) AND Thumb-2 modified-immediate `mov.w r2, #imm` (W2=0x288)!
    let first_spawn_call = bl_init_bls[5].0;
    let mut bg_obj_id = 0x2BAu32;
    for back in (4..=20u32).step_by(2) {
        let o = (first_spawn_call - back - XIP_VA_BASE) as usize;
        let h1 = rd_u16(xip, o);
        let h2 = rd_u16(xip, o + 2);
        if (h1 & 0xFBF0) == 0xF240 && (h2 & 0x8000) == 0 && ((h2 >> 8) & 0xF) == 2 {
            bg_obj_id = (((h1 & 0xF) as u32) << 12)
                | ((((h1 >> 10) & 1) as u32) << 11)
                | ((((h2 >> 12) & 7) as u32) << 8)
                | ((h2 & 0xFF) as u32);
            break;
        }
        if (h1 & 0xFBEF) == 0xF04F && (h2 & 0x8000) == 0 && ((h2 >> 8) & 0xF) == 2 {
            let i = ((h1 >> 10) & 1) as u32;
            let imm3 = ((h2 >> 12) & 7) as u32;
            let imm8 = (h2 & 0xFF) as u32;
            let imm12 = (i << 11) | (imm3 << 8) | imm8;
            bg_obj_id = if (imm12 >> 10) == 0 {
                match (imm12 >> 8) & 3 {
                    0 => imm8,
                    1 => (imm8 << 16) | imm8,
                    2 => (imm8 << 24) | (imm8 << 8),
                    _ => (imm8 << 24) | (imm8 << 16) | (imm8 << 8) | imm8,
                }
            } else {
                let rot = (imm12 >> 7) & 0x1F;
                (0x80u32 | (imm8 & 0x7F)).rotate_right(rot)
            };
            break;
        }
    }

    // Locate `bl_ui_init_patch` & `snd_ui_init_patch` (exact `00 68 41 63 08 46` tail across W1/W2/W3!)
    let find_init_save_patch = |init_va: u32| -> Option<(u32, u32)> {
        let base = (init_va - XIP_VA_BASE) as usize;
        let tail_sig: [u8; 6] = [0x00, 0x68, 0x41, 0x63, 0x08, 0x46];
        for rel in (0x60..0x140).step_by(2) {
            let va = init_va + rel as u32;
            if decode_movw_movt(xip, va) == Some(save_base) {
                let s = base + rel;
                for end_rel in (0x20..=0x44).step_by(2) {
                    if s + end_rel + 6 <= xip.len() && xip[s + end_rel..s + end_rel + 6] == tail_sig {
                        return Some((va, va + (end_rel + 6) as u32));
                    }
                }
            }
        }
        None
    };
    let bl_ui_init_patch = find_init_save_patch(bl_scene_init)
        .ok_or_else(|| err_sig("bl_ui_init_patch", "Save-load site in bl_scene_init not found"))?;
    let snd_ui_init_patch = find_init_save_patch(snd_scene_init)
        .ok_or_else(|| err_sig("snd_ui_init_patch", "Save-load site in snd_scene_init not found"))?;

    // Locate `bl_ui_update` & `snd_ui_update` bodies via `bl_scene_upd` / `snd_scene_upd`!
    let bl_upd_inner = find_bls_in_range(xip, bl_scene_upd, 0x48)
        .get(1)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("bl_upd_inner", "Inner update function not found in bl_scene_upd"))?;
    let snd_upd_inner = find_bls_in_range(xip, snd_scene_upd, 0x48)
        .get(1)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("snd_upd_inner", "Inner update function not found in snd_scene_upd"))?;

    // Find `movs r0, #1; bl fn_btn_trig` inside `bl_upd_inner` & `snd_upd_inner`, plus epilogue `add sp, #0x28; pop {r7, pc}`
    let find_upd_hook = |fn_va: u32| -> Option<(u32, u32, u32, u32)> {
        let base = (fn_va - XIP_VA_BASE) as usize;
        let mut hook_start = None;
        let mut btn_trig = 0u32;
        let mut sfx_play = 0u32;
        let mut epi = None;
        for rel in (0x60..0x240).step_by(2) {
            let va = fn_va + rel as u32;
            let o = base + rel;
            if hook_start.is_none() && rd_u16(xip, o) == 0x2001 {
                if let Some(t) = decode_t32_bl(xip, va + 2) {
                    hook_start = Some(va);
                    btn_trig = t;
                }
            }
            if hook_start.is_some() && sfx_play == 0 && rd_u16(xip, o) == 0x2164 {
                if let Some(t) = decode_t32_bl(xip, va + 2) {
                    sfx_play = t;
                }
            }
            if rd_u16(xip, o) == 0xB00A && rd_u16(xip, o + 2) == 0xBD80 {
                epi = Some(va);
                break;
            }
        }
        Some((hook_start?, epi?, btn_trig, sfx_play))
    };
    let (bl_upd_start, bl_upd_epi, fn_btn_trig, fn_sfx_play) =
        find_upd_hook(bl_upd_inner).ok_or_else(|| err_sig("bl_ui_update", "Update hook site not found"))?;
    let (snd_upd_start, snd_upd_epi, _, _) =
        find_upd_hook(snd_upd_inner).ok_or_else(|| err_sig("snd_ui_update", "Sound update hook site not found"))?;

    // 10. UART0 shutdown sites & reclaimed 256 B scratch RAM (`boot_printf_va`)
    let scratch_base = reg_fb_ptr + 0x0C;
    let boot_pf_sig: [u8; 14] = [
        0x83, 0xB0, 0x80, 0xB5, 0x85, 0xB0, 0x09, 0x93, 0x08, 0x92, 0x07, 0x91, 0x03, 0x90,
    ];
    let boot_printf_va = *find_exact(xip, &boot_pf_sig)
        .first()
        .ok_or_else(|| err_sig("boot_printf", "Boot printf routine not found"))?;

    // `uart0_hw_init`: loads `0x4000A000` (UART0 MMIO!) — `movw r1, #0xa000; movt r1, #0x4000; str r1, [r2]`
    let u0_mmio_sig: [u8; 10] = [0x4A, 0xF2, 0x00, 0x01, 0xC4, 0xF2, 0x00, 0x01, 0x11, 0x60];
    let uart0_hw_init = find_exact(xip, &u0_mmio_sig)
        .first()
        .map(|&va| va - 16)
        .ok_or_else(|| err_sig("uart0_hw_init", "Debug UART0 module (0x4000A000) not found"))?;

    // Scan the UART0 module (`uart0_hw_init .. +0x560`) to collect all 5 `80 b5` stubs + 2 `83 b0 80 b5` printfs cleanly
    let mut uart0_bx_lr_sites: Vec<(u32, &'static str)> = vec![(uart0_hw_init, "UART0 hw/IRQ0x24 init off")];
    let mut uart0_printf_sites: Vec<(u32, &'static str)> = Vec::new();
    {
        let u0_off = (uart0_hw_init - XIP_VA_BASE) as usize;
        // Find the 2 `83 b0 80 b5` printf functions in this module
        let mut pfs = Vec::new();
        for rel in (0x300..0x560).step_by(2) {
            if u0_off + rel + 4 <= xip.len() && &xip[u0_off + rel..u0_off + rel + 4] == [0x83, 0xB0, 0x80, 0xB5] {
                pfs.push(uart0_hw_init + rel as u32);
            }
        }
        if pfs.len() >= 2 {
            uart0_printf_sites.push((pfs[0], "UART0 printf_1 off"));
            uart0_printf_sites.push((pfs[1], "UART0 printf_2 off"));
            // `uart0_rx_en` is the `80 b5` right before `printf_1` (`pfs[0] - 0x38`)
            if rd_u16(xip, (pfs[0] - 0x38 - XIP_VA_BASE) as usize) == 0xB580 {
                uart0_bx_lr_sites.push((pfs[0] - 0x38, "UART0 loop RX enable off"));
            }
        }
        // `uart0_banner`, `uart0_heap`, `uart0_poll` follow `uart0_hw_init` at fixed offsets (`+0x6c/+0x7c`, `+0xd8/+0xe8`, `+0xf0/+0x100`)
        let candidates = [
            (0x7Cu32, 0x6Cu32, "UART0 monitor banner/init off"),
            (0xE8u32, 0xD8u32, "UART0 432B heap alloc off"),
            (0x100u32, 0xF0u32, "UART0 per-frame poll off"),
        ];
        for (off_w23, off_w1, label) in candidates {
            let va_a = uart0_hw_init + off_w23;
            let va_b = uart0_hw_init + off_w1;
            if rd_u16(xip, (va_a - XIP_VA_BASE) as usize) == 0xB580 {
                uart0_bx_lr_sites.push((va_a, label));
            } else if rd_u16(xip, (va_b - XIP_VA_BASE) as usize) == 0xB580 {
                uart0_bx_lr_sites.push((va_b, label));
            }
        }
    }

    // 11. Detect Wave 2/3 XIP `main()` vs Wave 1 PRAM `main()`!
    let te_callers = find_callers_of(xip, fn_te_wait);
    let pram_main_mode = te_callers.is_empty();

    let (main_sync_start, main_sync_end, main_adc_call, reg_tick_80hz, reg_fps_stat, idle_epilogue_va, idle_timeouts_va) =
        if !pram_main_mode {
            let sync_va = te_callers[0];
            // Extract `reg_tick_80hz` right after `bl te_wait` (`sync_va + 6`)
            let tick_80hz = *find_movw_movt_sram(xip, sync_va + 4, 0x20)
                .first()
                .ok_or_else(|| err_sig("reg_tick_80hz", "REG_TICK_80HZ not found in main loop"))?;
            let fps_stat = tick_80hz - 0x14;
            // End of sync+blit block = right after `dma_busy` spin (`sync_va + 0x6C`)
            let sync_end = sync_va + 0x6C;
            // `main_adc_call` is the `bl fn_adc_update` inside `main()` right before `sync_va`
            let adc_call = find_callers_of(xip, fn_adc_update)
                .into_iter()
                .find(|&c| c < sync_va && sync_va - c < 0x140)
                .ok_or_else(|| err_sig("main_adc_call", "Main-loop BL to fn_adc_update not found"))?;
            // Idle timeouts (`movs r0,#0xc8; strh r0,[r1,#0x10]; mov.w r0,#0x258; strh r0,[r1,#0xe]`)
            let idle_to = idle_timeout_site(xip);
            let idle_epi = idle_to.map(|va| va - 0x40);
            (Some(sync_va), Some(sync_end), Some(adc_call), tick_80hz, fps_stat, idle_epi, idle_to)
        } else {
            // Wave 1: main() lives in encrypted PRAM; we hook XIP entry points cleanly!
            (None, None, None, 0, 0, None, None)
        };

    // 12. Boot contrast, boot sound, and setup brightness callers
    let bl_callers = find_callers_of(xip, fn_bl_set);
    // Setup/factory screens that pass `movs r0, #3` (`03 20`) right before `bl fn_bl_set`
    let mut setup_bl_mov3_sites = Vec::new();
    let mut boot_contrast_site = None;
    for &c in &bl_callers {
        let co = (c - XIP_VA_BASE) as usize;
        // Only patch `movs r0, #3` IMMEDIATELY preceding `bl fn_bl_set` — never walk back
        // past `str r0, [sp, #N]` (e.g. PSID_TESTMODE @ 0x1006318c reuses r0=3 for SPI flash read!).
        if rd_u16(xip, co - 2) == 0x2003 {
            setup_bl_mov3_sites.push(c - 2);
        }
        // `boot_contrast_site`: preceded by `movw/movt r0, save_base` within 0x12 bytes!
        if c >= XIP_VA_BASE + 0x14 && find_movw_movt_sram(xip, c - 0x12, 0x12).contains(&save_base) {
            // Find exact start of `movw r0, save_base`
            for back in (8..=0x14u32).step_by(2) {
                if decode_movw_movt(xip, c - back) == Some(save_base) {
                    boot_contrast_site = Some((c - back, c + 4));
                    break;
                }
            }
        }
    }

    let aud_callers = find_callers_of(xip, fn_audio_set);
    let mut boot_sound_site = None;
    for &c in &aud_callers {
        if c >= XIP_VA_BASE + 0x14 && find_movw_movt_sram(xip, c - 0x12, 0x12).contains(&save_base) {
            for back in (8..=0x14u32).step_by(2) {
                if decode_movw_movt(xip, c - back) == Some(save_base) {
                    boot_sound_site = Some((c - back, c + 4));
                    break;
                }
            }
        }
    }

    // 13. Paradise QoL dynamic symbols (universal across Wave 1, 2, and 3)
    let qol = Some(resolve_qol_symbols(xip, save_base, fn_sfx_play)?);

    // 13b. Wave-3 LZ4_decompress_safe XIP veneer & callers (`mov.w r3, #0x4000; ... b.w <veneer>`)
    //      where `<veneer>` is `movw r12, #imm16; movt r12, #0; bx r12` (PRAM target 0x0000xxxx).
    let (lz4_call_plain_va, lz4_call_xor_va, fn_lz4_decompress) = {
        let mut calls: Vec<(u32, u32)> = Vec::new();
        let mut o = 0usize;
        while o + 16 <= xip.len() {
            if rd_u16(xip, o) == 0xF44F && rd_u16(xip, o + 2) == 0x4380 {
                for delta in (4..=14usize).step_by(2) {
                    let b_va = XIP_VA_BASE + (o + delta) as u32;
                    if let Some(veneer) = decode_t32_branch(xip, b_va) {
                        if let Some(voff) = veneer.checked_sub(XIP_VA_BASE).map(|x| x as usize) {
                            if voff + 10 <= xip.len() && rd_u16(xip, voff + 8) == 0x4760 {
                                if let Some(target) = decode_movw_movt(xip, veneer) {
                                    if target < 0x10000 && (target & 1) == 1 {
                                        calls.push((b_va, target));
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            o += 2;
        }
        if calls.len() >= 2 && calls[0].1 == calls[1].1 && (calls[0].1 & 1) == 1 {
            (calls[0].0, calls[1].0, calls[0].1)
        } else {
            (0, 0, 0)
        }
    };

    // 13c. Global fn_str_lookup inner BL (for Sitter 0 GP & PROGRAMS title), PRAM SPI flash veneers, & LZ4 staging RAM
    let (str_lookup_inner_bl, fn_str_lookup_lang) = if fn_str_lookup != 0 {
        let mut found = (0u32, 0u32);
        for d in (0..32u32).step_by(2) {
            let va = fn_str_lookup + d;
            if let Some(tgt) = decode_t32_bl(xip, va) {
                if tgt > fn_str_lookup && tgt < fn_str_lookup + 0x100 {
                    found = (va, tgt);
                    break;
                }
            }
        }
        found
    } else {
        (0, 0)
    };

    let reg_lz4_stage_buf = if lz4_call_plain_va != 0 {
        let mut found = 0u32;
        let scan_start = lz4_call_plain_va.saturating_sub(0x60);
        let mut va = scan_start;
        while va + 8 <= lz4_call_plain_va {
            if let Some(addr) = decode_movw_movt(xip, va) {
                if (0x1800_0800..0x1801_0000).contains(&addr) {
                    found = addr;
                    break;
                }
            }
            va += 2;
        }
        found
    } else {
        0
    };

    // Wave-3 PRAM SPI Flash veneers (`fn_flash_read` -> 0x3B7D, `fn_flash_erase` -> 0x3919, `fn_flash_write` -> 0x3D91)
    let (fn_flash_read, fn_flash_erase, fn_flash_write) = {
        let mut fr = 0u32;
        let mut fe = 0u32;
        let mut fw = 0u32;
        if let Some(sf_off) = fn_save_flash.checked_sub(XIP_VA_BASE).map(|x| x as usize) {
            if sf_off + 10 <= xip.len() && rd_u16(xip, sf_off + 8) == 0x4760 {
                if let Some(sf_pram) = decode_movw_movt(xip, fn_save_flash) {
                    if sf_pram == 0x8FCD {
                        let scan_lo = sf_off.saturating_sub(0x200);
                        let scan_hi = (sf_off + 0x400).min(xip.len().saturating_sub(10));
                        let mut o = scan_lo;
                        while o <= scan_hi {
                            if rd_u16(xip, o + 8) == 0x4760 {
                                let vva = XIP_VA_BASE + o as u32;
                                if let Some(tgt) = decode_movw_movt(xip, vva) {
                                    if tgt == 0x3B7D { fr = vva; }
                                    else if tgt == 0x3919 { fe = vva; }
                                    else if tgt == 0x3D91 { fw = vva; }
                                }
                            }
                            o += 2;
                        }
                    }
                }
            }
        }
        (fr, fe, fw)
    };

    // 14. Determine Wave cleanly
    let wave = if pram_main_mode {
        Wave::Wave1
    } else if stock_bl_max_duty >= 310 {
        Wave::Wave3
    } else {
        Wave::Wave2
    };

    Ok(ResolvedRomSymbols {
        wave,
        is_mylab: false,
        xip_file_start: XIP_FILE_START,
        xip_slack_end_va: XIP_VA_BASE + (XIP_FILE_END - XIP_FILE_START) as u32,
        fb_height: 128,
        pram_main_mode,
        xip_slack_va,
        stock_bl_lut_va,
        stock_bl_max_duty,
        rom_font_bitmaps,
        bg_obj_id,
        stock_settings_rows,
        stock_mylab_settings_rows: [[0u32; 2]; 4],
        reg_save_cfg,
        reg_stock_cfg_byte: 0,
        reg_audio_gain,
        reg_idle_base,
        reg_bl_state,
        reg_snd_tempo_div,
        reg_dial_prev,
        reg_adc_ready_flag,
        reg_snd_tick,
        reg_fps_stat,
        reg_tick_80hz,
        reg_fb_ptr,
        reg_spi_lcd_handle,
        ptr_settings_obj,
        ptr_sound_obj,
        ptr_contrast_obj,
        scratch_base,
        fn_adc_update,
        fn_lcd_dma_rect,
        fn_lcd_set_window,
        fn_timer_cfg_ptr,
        fn_timer_apply,
        fn_timer_stop,
        fn_btn_trig,
        fn_sfx_play,
        fn_state_set,
        fn_substate_set,
        fn_scene_draw,
        fn_spr_clear_all,
        fn_spr_spawn,
        fn_dma_busy,
        fn_dma_busy_inner,
        fn_dma_start,
        fn_te_wait,
        fn_audio_step,
        fn_save_flash,
        fn_spi_ready,
        fn_spi_reconf,
        fn_spi_tx,
        fn_gpio_set,
        fn_set_next_scene,
        fn_menu_get_item,
        fn_menu_create,
        fn_menu_set_cursor,
        fn_menu_poll,
        fn_menu_is_ok,
        fn_str_lookup,
        str_lookup_inner_bl,
        fn_str_lookup_lang,
        fn_flash_read,
        fn_flash_erase,
        fn_flash_write,
        reg_lz4_stage_buf,
        fn_malloc,
        fn_free,
        render_page_str_bl,
        fn_fb_zero_fill,
        fn_fb_get_ptr,
        main_sync_start,
        main_sync_end,
        main_adc_call,
        dma_clear_entry: dma_clear_entry.map(|x| x.0),
        dma_clear_orig_target: dma_clear_entry.map(|x| x.1),
        te_wait_loop1_nop,
        fb_clear_rgb,
        fb_layer0,
        fb_layer0_ret,
        fb_layer1,
        uart0_bx_lr_sites,
        uart0_printf_sites,
        boot_printf_va,
        dial_systick_va,
        audio_systick_va,
        idle_epilogue_va,
        idle_timeouts_va,
        fn_bl_set,
        fn_bl_on_ubfx,
        boot_contrast_site,
        boot_contrast_sound_combined: false,
        extra_boot_contrast_sites: Vec::new(),
        setup_bl_mov3_sites,
        fn_audio_set,
        boot_sound_site,
        extra_boot_sound_sites: Vec::new(),
        bl_ui_init_patch,
        bl_ui_update_patch: (bl_upd_start, bl_upd_epi),
        bl_ui_draw,
        snd_ui_init_patch,
        snd_ui_update_patch: (snd_upd_start, snd_upd_epi),
        snd_ui_draw,
        set_menu_tbl_va,
        set_menu_cnt_va,
        set_menu_tbl_ref2_va: None,
        set_menu_cnt_ref2_va: None,
        set_item_sel_patch: (set_item_sel_va, set_item_sel_end, set_item_sel_branch),
        set_switch_tail_patch: (set_switch_tail_va, set_switch_tail_va + 12, set_switch_exit),
        set_ui_draw,
        lz4_call_plain_va,
        lz4_call_xor_va,
        fn_lz4_decompress,
        qol,
    })
}

/// Dynamically resolve all Tamagotchi MyLab (`128x160`) Main XIP (`0x111000..0x211000`) symbols.
fn resolve_mylab_symbols(rom: &[u8]) -> Result<ResolvedRomSymbols> {
    let xip = &rom[MYLAB_XIP_FILE_START..MYLAB_XIP_FILE_END];

    // 1. Safe erased slack window before secondary 4 KB block at VA 0x10087000 (file 0x198000)
    //    Leaves 0x198000..0x199000 AND SD Loader 0x1AE000..0x1BD000 100% untouched!
    let slack_limit = 0x87000usize;
    let mut xip_end = slack_limit;
    while xip_end > 0 && xip[xip_end - 1] == 0xFF {
        xip_end -= 1;
    }
    let xip_slack_va = XIP_VA_BASE + (((xip_end + 63) & !63) as u32);
    let xip_slack_end_va = XIP_VA_BASE + slack_limit as u32;

    // 2. Stock Backlight LUT (15, 30, 45, 55, 65, 80, 95, 160; Timer2 PWM clamps to 100)
    let bl_lut_prefix: [u8; 14] = [15, 0, 30, 0, 45, 0, 55, 0, 65, 0, 80, 0, 95, 0];
    let stock_bl_lut_va = *find_exact(xip, &bl_lut_prefix)
        .first()
        .ok_or_else(|| err_sig("stock_bl_lut", "MyLab 15..95 backlight LUT not found"))?;
    let stock_bl_max_duty = rd_u16(xip, (stock_bl_lut_va - XIP_VA_BASE) as usize + 14);

    // 3. Built-in 8x8 2bpp ASCII font bitmap table
    let font8x8_sig: [u8; 48] = [
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x80, 0x02, 0x40, 0x02, 0x40, 0x02,
        0x80, 0x02, 0x54, 0x09, 0xA0, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00,
    ];
    let rom_font_bitmaps = *find_exact(xip, &font8x8_sig)
        .first()
        .ok_or_else(|| err_sig("rom_font_bitmaps", "MyLab 8x8 ASCII font bitmap not found"))?;

    // 4. 128x160 DMA / TE LCD primitives (`movs r2,#0x7f; movs r3,#0x9f`)
    let dma_start_sig: [u8; 18] = [
        0x80, 0xB5, 0x82, 0xB0, 0x84, 0x46, 0x00, 0x20, 0x00, 0x21, 0x7F, 0x22, 0x9F, 0x23, 0xCD,
        0xF8, 0x00, 0xC0,
    ];
    let fn_dma_start = *find_exact(xip, &dma_start_sig)
        .first()
        .ok_or_else(|| err_sig("fn_dma_start", "MyLab 128x160 LCD DMA start wrapper not found"))?;
    let fn_lcd_dma_rect = decode_t32_bl(xip, fn_dma_start + 18)
        .ok_or_else(|| err_sig("fn_lcd_dma_rect", "BL inside MyLab fn_dma_start invalid"))?;
    let fn_dma_busy = fn_dma_start - 0x14;
    let fn_dma_busy_inner = decode_t32_bl(xip, fn_dma_busy + 2)
        .ok_or_else(|| err_sig("fn_dma_busy_inner", "BL inside MyLab fn_dma_busy invalid"))?;

    let te_sig: [u8; 6] = [0x80, 0xB5, 0x00, 0xBF, 0x1C, 0x20]; // MyLab TE GPIO 0x1C
    let fn_te_wait = find_exact(
        &xip[(fn_dma_start - XIP_VA_BASE) as usize..(fn_dma_start - XIP_VA_BASE) as usize + 0x40],
        &te_sig,
    )
    .first()
    .map(|&rel| fn_dma_start + (rel - XIP_VA_BASE))
    .ok_or_else(|| err_sig("fn_te_wait", "MyLab TE sync helper not found"))?;
    let te_wait_loop1_nop = fn_te_wait + 0x0C;

    let dma_clear_entry = decode_t32_branch(xip, fn_dma_busy - 4)
        .filter(|&t| (XIP_VA_BASE..XIP_VA_BASE + 0x0008_4000).contains(&t))
        .map(|t| (fn_dma_busy - 4, t));

    let lcd_rect_bls = find_bls_in_range(xip, fn_lcd_dma_rect, 0x40);
    let fn_lcd_write_cmd = lcd_rect_bls
        .iter()
        .map(|&(_, t)| t)
        .find(|&t| t > fn_lcd_dma_rect && t < fn_lcd_dma_rect + 0x100)
        .ok_or_else(|| err_sig("fn_lcd_write_cmd", "MyLab LCD cmd helper not found"))?;
    let set_win_sig: [u8; 6] = [0x2D, 0xE9, 0xF0, 0x41, 0x82, 0xB0];
    let fn_lcd_set_window = find_exact(
        &xip[(fn_lcd_write_cmd - XIP_VA_BASE) as usize
            ..(fn_lcd_write_cmd - XIP_VA_BASE) as usize + 0x120],
        &set_win_sig,
    )
    .first()
    .map(|&rel| fn_lcd_write_cmd + (rel - XIP_VA_BASE))
    .ok_or_else(|| err_sig("fn_lcd_set_window", "MyLab CASET/RASET window setter not found"))?;

    let reg_spi_lcd_handle = *find_movw_movt_sram(xip, fn_lcd_write_cmd, 0x80)
        .first()
        .ok_or_else(|| err_sig("reg_spi_lcd_handle", "MyLab SPI handle not found"))?;
    let win_bls = find_bls_in_range(xip, fn_lcd_write_cmd, 0x80);
    if win_bls.len() < 6 {
        return Err(err_sig("spi_helpers", "Expected >=6 BLs in MyLab fn_lcd_write_cmd"));
    }
    let fn_spi_ready = win_bls[0].1;
    let fn_spi_reconf = win_bls[2].1;
    let fn_gpio_set = win_bls[4].1;
    let fn_spi_tx = win_bls[5].1;

    // 5. 40 KB (128x160 RGB565 = 0x2800 words) framebuffer clear functions
    let fb_clr_sig: [u8; 16] = [
        0x04, 0x39, 0x4F, 0xF4, 0x20, 0x52, 0x00, 0xBF, 0x01, 0x3A, 0x41, 0xF8, 0x04, 0x0F, 0xFB,
        0xD1,
    ];
    let fb_clear_rgb = *find_exact(xip, &fb_clr_sig)
        .first()
        .ok_or_else(|| err_sig("fb_clear_rgb", "MyLab 40 KB framebuffer clear loop not found"))?;
    let fb_layer0 = fb_clear_rgb + 0x3A;
    let fb_layer0_ret = fb_clear_rgb + 0x4A;
    let fb_layer1 = fb_clear_rgb + 0x62;
    let reg_fb_ptr = *find_movw_movt_sram(xip, fb_clear_rgb - 0x40, 0x40)
        .first()
        .ok_or_else(|| err_sig("reg_fb_ptr", "MyLab REG_FB_PTR not found"))?;
    let fn_fb_zero_fill = fb_clear_rgb - 0x3C;
    let fn_fb_get_ptr = (0..xip.len().saturating_sub(12))
        .step_by(2)
        .find_map(|o| {
            let va = XIP_VA_BASE + o as u32;
            if decode_movw_movt(xip, va) == Some(reg_fb_ptr)
                && rd_u16(xip, o + 8) == 0x6800
                && rd_u16(xip, o + 10) == 0x4770
            {
                Some(va)
            } else {
                None
            }
        })
        .unwrap_or(0);

    // 6. Backlight & Audio hardware drivers (anchor fn_bl_set on stock_bl_lut_va reference!)
    let bl_lut_ref = (0..slack_limit.saturating_sub(8))
        .step_by(2)
        .find_map(|o| {
            let va = XIP_VA_BASE + o as u32;
            (decode_movw_movt(xip, va) == Some(stock_bl_lut_va)).then_some(va)
        })
        .ok_or_else(|| err_sig("fn_bl_set", "MyLab reference to stock_bl_lut_va not found"))?;
    let fn_bl_set = (2..=0x80u32)
        .step_by(2)
        .find_map(|d| {
            let cand = bl_lut_ref - d;
            let o = (cand - XIP_VA_BASE) as usize;
            if rd_u16(xip, o) == 0xB580 && (rd_u16(xip, o + 2) & 0xFF80) == 0xB080 {
                Some(cand)
            } else {
                None
            }
        })
        .ok_or_else(|| err_sig("fn_bl_set", "MyLab fn_bl_set prologue not found"))?;
    let fn_bl_on_ubfx = find_exact(
        &xip[(fn_bl_set - XIP_VA_BASE) as usize..(fn_bl_set - XIP_VA_BASE) as usize + 0x240],
        &[0xC0, 0xF3, 0x42, 0x00],
    )
    .first()
    .map(|&rel| fn_bl_set + (rel - XIP_VA_BASE))
    .ok_or_else(|| err_sig("fn_bl_on_ubfx", "MyLab ubfx r0,r0,#1,#3 not found"))?;
    let reg_bl_state = *find_movw_movt_sram(xip, fn_bl_set, 0x60)
        .first()
        .ok_or_else(|| err_sig("reg_bl_state", "MyLab REG_BL_STATE not found"))?;
    // Last two BLs before fn_bl_set epilogue (`0x1000383C`, `0x10003848`) are timer_cfg_ptr & timer_apply!
    let bl_set_bls = find_bls_in_range(xip, fn_bl_set, (fn_bl_on_ubfx - fn_bl_set - 0x20) as usize);
    if bl_set_bls.len() < 2 {
        return Err(err_sig("fn_timer_cfg_ptr", "Expected >=2 BLs in MyLab fn_bl_set"));
    }
    let fn_timer_cfg_ptr = bl_set_bls[bl_set_bls.len() - 2].1;
    let fn_timer_apply = bl_set_bls[bl_set_bls.len() - 1].1;
    let fn_timer_stop = fn_timer_apply + 0x54;

    let aud_set_sig: [u8; 16] = [
        0x85, 0xB0, 0x04, 0x90, 0x64, 0x20, 0xAD, 0xF8, 0x0E, 0x00, 0x04, 0x98, 0x02, 0x90, 0x03,
        0x28,
    ];
    let fn_audio_set = *find_exact(xip, &aud_set_sig)
        .first()
        .ok_or_else(|| err_sig("fn_audio_set", "MyLab fn_audio_set not found"))?;
    let reg_audio_gain = *find_movw_movt_sram(xip, fn_audio_set + 0x68, 0x30)
        .first()
        .ok_or_else(|| err_sig("reg_audio_gain", "MyLab REG_AUDIO_GAIN not found"))?;

    // 7. fn_save_flash
    let save_caller_sig: [u8; 12] = [
        0x00, 0x79, 0x40, 0x08, 0xC0, 0x07, 0x58, 0xB1, 0xFF, 0xE7, 0x01, 0x20,
    ];
    let save_caller = *find_exact(xip, &save_caller_sig)
        .first()
        .ok_or_else(|| err_sig("fn_save_flash", "MyLab save-flash caller pattern not found"))?;
    let fn_save_flash = decode_t32_bl(xip, save_caller + 12)
        .ok_or_else(|| err_sig("fn_save_flash", "MyLab BL to fn_save_flash invalid"))?;

    // 8. 1 kHz audio SysTick + SAR ADC update (MyLab has no rotary dial -> dial_systick_va = 0)
    let aud_st_inner: [u8; 6] = [0xC9, 0x88, 0x88, 0x42, 0x00, 0xDB];
    let aud_st_inner_msk: [u8; 6] = [0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xFF];
    let aud_st_hit = find_masked(xip, &aud_st_inner, &aud_st_inner_msk)
        .into_iter()
        .find(|&va| !find_bls_in_range(xip, va, 0x18).is_empty())
        .ok_or_else(|| err_sig("audio_systick", "MyLab audio SysTick callback not found"))?;
    let audio_systick_va = (2..=0x50u32)
        .step_by(2)
        .find_map(|d| {
            let cand = aud_st_hit - d;
            let o = (cand - XIP_VA_BASE) as usize;
            if rd_u16(xip, o) == 0xB580
                && (o < 2
                    || rd_u16(xip, o - 2) == 0x0000
                    || rd_u16(xip, o - 2) == 0xBD80
                    || rd_u16(xip, o - 2) == 0x4770)
            {
                Some(cand)
            } else {
                None
            }
        })
        .ok_or_else(|| err_sig("audio_systick_entry", "MyLab audio_systick prologue not found"))?;
    let aud_st_sram = find_movw_movt_sram(xip, audio_systick_va, 0x60);
    let reg_snd_tick = *aud_st_sram
        .first()
        .ok_or_else(|| err_sig("reg_snd_tick", "MyLab REG_SND_TICK not found"))?;
    let reg_snd_tempo_div = aud_st_sram
        .get(1)
        .map(|&v| v + 6)
        .ok_or_else(|| err_sig("reg_snd_tempo_div", "MyLab REG_SND_TEMPO_DIV not found"))?;
    let fn_audio_step = find_bls_in_range(xip, aud_st_hit, 0x18)
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_audio_step", "MyLab fn_audio_step BL not found"))?;

    // MyLab snd_init is loaded first in fn_audio_step (`reg_adc_ready_flag + 2`)
    let snd_init_va = *find_movw_movt_sram(xip, fn_audio_step, 0x20)
        .first()
        .ok_or_else(|| err_sig("reg_adc_ready_flag", "MyLab snd_init not found in fn_audio_step"))?;
    let reg_adc_ready_flag = snd_init_va - 2;
    let fn_adc_update = (0..slack_limit.saturating_sub(0x30))
        .step_by(2)
        .find_map(|o| {
            let va = XIP_VA_BASE + o as u32;
            if rd_u16(xip, o) == 0xB580 {
                let srams = find_movw_movt_sram(xip, va, 0x34);
                if srams.len() >= 2
                    && srams[0] == reg_adc_ready_flag + 1
                    && srams[1] == reg_adc_ready_flag
                {
                    return Some(va);
                }
            }
            None
        })
        .ok_or_else(|| err_sig("fn_adc_update", "MyLab SAR ADC update routine not found"))?;

    // 9. MyLab SETTINGS (4-item 8B stride -> 5-item), BRIGHTNESS & SOUND Scene Hooks
    let sw_tail_sig: [u8; 8] = [0x06, 0x98, 0x47, 0xF6, 0xF0, 0x71, 0x88, 0x42];
    let tbl_cnt_sig: [u8; 6] = [0x51, 0x60, 0x04, 0x21, 0x11, 0x60];
    let set_switch_tail_va = find_exact(xip, &sw_tail_sig)
        .into_iter()
        .find(|&va| {
            let o = (va - XIP_VA_BASE) as usize;
            o + 0x3A <= xip.len() && xip[o + 0x34..o + 0x3A] == tbl_cnt_sig
        })
        .ok_or_else(|| err_sig("set_switch_tail", "MyLab SETTINGS 0x7ff0 switch tail not found"))?;
    let set_menu_tbl_va = set_switch_tail_va + 0x2C;
    let set_menu_cnt_va = set_menu_tbl_va + 0x0A;
    let set_menu_cnt_ref2_va = set_switch_tail_va + 0xD6;
    let set_menu_tbl_ref2_va = set_switch_tail_va + 0xE2;
    let set_item_sel_va = set_switch_tail_va + 0x1A4;
    let set_item_sel_end = set_item_sel_va + 0x22;
    let set_item_sel_skip = set_item_sel_va + 0x64;

    let decode_t16_b = |va: u32| -> u32 {
        let hw = rd_u16(xip, (va - XIP_VA_BASE) as usize);
        let mut imm = ((hw & 0x7FF) as i32) << 1;
        if (imm & 0x800) != 0 {
            imm -= 0x1000;
        }
        (va as i64 + 4 + imm as i64) as u32
    };
    let set_switch_exit = decode_t16_b(set_switch_tail_va + 12);

    let stock_menu_tbl_va = decode_movw_movt(xip, set_menu_tbl_va)
        .ok_or_else(|| err_sig("stock_menu_tbl", "MyLab SETTINGS menu table MOVW/MOVT invalid"))?;
    let mut stock_mylab_settings_rows = [[0u32; 2]; 4];
    for r in 0..4 {
        let base = (stock_menu_tbl_va - XIP_VA_BASE) as usize + r * 8;
        stock_mylab_settings_rows[r][0] = rd_u32(xip, base);
        stock_mylab_settings_rows[r][1] = rd_u32(xip, base + 4);
    }
    let snd_scene_id = stock_mylab_settings_rows[0][1];
    let bl_scene_id = stock_mylab_settings_rows[1][1];

    let ptr_settings_obj = *find_movw_movt_sram(xip, set_switch_tail_va + 0x0E, 0x20)
        .first()
        .ok_or_else(|| err_sig("ptr_settings_obj", "MyLab PTR_SETTINGS_OBJ not found"))?;
    let sel_bls = find_bls_in_range(xip, set_item_sel_va, 0x44);
    if sel_bls.len() < 3 {
        return Err(err_sig("settings_helpers", "Expected >=3 BLs at MyLab set_item_sel"));
    }
    let fn_set_next_scene = sel_bls[0].1;
    let fn_state_set = sel_bls[2].1;
    let fn_substate_set = fn_state_set + 0x30;

    // Scene table lookup via PSID_SETTING_SETSOUNDLEVEL
    let psid_snd_str = find_exact(xip, b"PSID_SETTING_SETSOUNDLEVEL\x00")
        .into_iter()
        .next()
        .ok_or_else(|| err_sig("scene_table", "MyLab PSID_SETTING_SETSOUNDLEVEL not found"))?;
    let psid_snd_ref = find_exact(xip, &psid_snd_str.to_le_bytes())
        .into_iter()
        .next()
        .ok_or_else(|| err_sig("scene_table_ptr", "MyLab scene table pointer not found"))?;
    let scan_start = ((psid_snd_ref - XIP_VA_BASE) as usize).saturating_sub(28 * 35);
    let scan_end = ((psid_snd_ref - XIP_VA_BASE) as usize + 28 * 10).min(slack_limit - 28);

    let find_scene = |sid: u32| -> Option<(u32, u32, u32)> {
        let mut o = scan_start;
        while o + 24 <= scan_end {
            if rd_u32(xip, o + 4) == sid {
                let init = rd_u32(xip, o + 8) & !1;
                let upd = rd_u32(xip, o + 12) & !1;
                let draw = rd_u32(xip, o + 16) & !1;
                if (XIP_VA_BASE..XIP_VA_BASE + 0x0008_4000).contains(&init)
                    && (XIP_VA_BASE..XIP_VA_BASE + 0x0008_4000).contains(&draw)
                {
                    return Some((init, upd, draw));
                }
            }
            o += 4;
        }
        None
    };
    let (snd_scene_init, snd_scene_upd, snd_ui_draw) =
        find_scene(snd_scene_id).ok_or_else(|| err_sig("snd_scene", "MyLab SOUND scene not found"))?;
    let (bl_scene_init, bl_scene_upd, bl_ui_draw) =
        find_scene(bl_scene_id).ok_or_else(|| err_sig("bl_scene", "MyLab BRIGHTNESS scene not found"))?;

    let fn_scene_draw = find_bls_in_range(xip, bl_ui_draw, 0x18)
        .first()
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_scene_draw", "MyLab fn_scene_draw not found"))?;
    let fn_spr_clear_all = fn_scene_draw - 0x1A4;

    let set_ui_draw = (0..slack_limit.saturating_sub(0x18))
        .step_by(2)
        .find_map(|o| {
            let va = XIP_VA_BASE + o as u32;
            if rd_u16(xip, o) == 0xB580
                && decode_movw_movt(xip, va + 2) == Some(ptr_settings_obj)
                && decode_t32_bl(xip, va + 0x0E) == Some(fn_scene_draw)
            {
                Some(va)
            } else {
                None
            }
        })
        .ok_or_else(|| err_sig("set_ui_draw", "MyLab SETTINGS draw callback not found"))?;

    let bl_init_sram = find_movw_movt_sram(xip, bl_scene_init, 0xF0);
    if bl_init_sram.len() < 3 {
        return Err(err_sig("bl_init_sram", "MyLab SRAM globals missing in bl_scene_init"));
    }
    let ptr_contrast_obj = bl_init_sram[0];
    let reg_idle_base = bl_init_sram[1];
    let save_base = bl_init_sram[2];
    // Collision-free v2 eco word at save_base + 0x34 (0x180006A8: 0 refs in MyLab XIP, inside 4KB flash save struct);
    // Stock BL/Vol bits [2:0] & [4:3] live at save_base + 0x0C (0x18000680) without touching bits [6:5]!
    let reg_stock_cfg_byte = save_base + 0x0C;
    let reg_save_cfg = save_base + 0x34;

    let ptr_sound_obj = *find_movw_movt_sram(xip, snd_scene_init, 0x80)
        .first()
        .ok_or_else(|| err_sig("ptr_sound_obj", "MyLab PTR_SOUND_OBJ not found"))?;

    let bl_init_bls = find_bls_in_range(xip, bl_scene_init, 0xE0);
    let fn_spr_spawn = bl_init_bls
        .get(5)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("fn_spr_spawn", "MyLab fn_spr_spawn not found"))?;

    let first_spawn_call = bl_init_bls[5].0;
    let mut bg_obj_id = 0x151u32;
    for back in (4..=20u32).step_by(2) {
        let o = (first_spawn_call - back - XIP_VA_BASE) as usize;
        let h1 = rd_u16(xip, o);
        let h2 = rd_u16(xip, o + 2);
        if (h1 & 0xFBF0) == 0xF240 && (h2 & 0x8000) == 0 && ((h2 >> 8) & 0xF) == 2 {
            bg_obj_id = (((h1 & 0xF) as u32) << 12)
                | ((((h1 >> 10) & 1) as u32) << 11)
                | ((((h2 >> 12) & 7) as u32) << 8)
                | ((h2 & 0xFF) as u32);
            break;
        }
    }

    let find_init_save_patch = |init_va: u32| -> Option<(u32, u32)> {
        let base = (init_va - XIP_VA_BASE) as usize;
        let tail_sig: [u8; 6] = [0x00, 0x68, 0x41, 0x63, 0x08, 0x46];
        for rel in (0x60..0x140).step_by(2) {
            let va = init_va + rel as u32;
            if decode_movw_movt(xip, va) == Some(save_base) {
                let s = base + rel;
                for end_rel in (0x20..=0x44).step_by(2) {
                    if s + end_rel + 6 <= xip.len() && xip[s + end_rel..s + end_rel + 6] == tail_sig {
                        return Some((va, va + (end_rel + 6) as u32));
                    }
                }
            }
        }
        None
    };
    let bl_ui_init_patch = find_init_save_patch(bl_scene_init)
        .ok_or_else(|| err_sig("bl_ui_init_patch", "MyLab bl_ui_init save site not found"))?;
    let snd_ui_init_patch = find_init_save_patch(snd_scene_init)
        .ok_or_else(|| err_sig("snd_ui_init_patch", "MyLab snd_ui_init save site not found"))?;

    let bl_upd_inner = find_bls_in_range(xip, bl_scene_upd, 0x48)
        .get(1)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("bl_upd_inner", "MyLab bl_upd_inner not found"))?;
    let snd_upd_inner = find_bls_in_range(xip, snd_scene_upd, 0x48)
        .get(1)
        .map(|&(_, t)| t)
        .ok_or_else(|| err_sig("snd_upd_inner", "MyLab snd_upd_inner not found"))?;

    let find_upd_hook = |fn_va: u32| -> Option<(u32, u32, u32, u32)> {
        let base = (fn_va - XIP_VA_BASE) as usize;
        let mut hook_start = None;
        let mut btn_trig = 0u32;
        let mut sfx_play = 0u32;
        let mut epi = None;
        for rel in (0x60..0x240).step_by(2) {
            let va = fn_va + rel as u32;
            let o = base + rel;
            if hook_start.is_none() && rd_u16(xip, o) == 0x2001 {
                if let Some(t) = decode_t32_bl(xip, va + 2) {
                    hook_start = Some(va);
                    btn_trig = t;
                }
            }
            if hook_start.is_some() && sfx_play == 0 && rd_u16(xip, o) == 0x2164 {
                if let Some(t) = decode_t32_bl(xip, va + 2) {
                    sfx_play = t;
                }
            }
            if rd_u16(xip, o) == 0xB00A && rd_u16(xip, o + 2) == 0xBD80 {
                epi = Some(va);
                break;
            }
        }
        Some((hook_start?, epi?, btn_trig, sfx_play))
    };
    let (bl_upd_start, bl_upd_epi, fn_btn_trig, fn_sfx_play) =
        find_upd_hook(bl_upd_inner).ok_or_else(|| err_sig("bl_ui_update", "MyLab bl_ui_update not found"))?;
    let (snd_upd_start, snd_upd_epi, _, _) =
        find_upd_hook(snd_upd_inner).ok_or_else(|| err_sig("snd_ui_update", "MyLab snd_ui_update not found"))?;

    // 10. UART0 shutdown & reclaimed 256 B scratch RAM
    let scratch_base = reg_fb_ptr + 0x0C;
    let boot_pf_sig: [u8; 14] = [
        0x83, 0xB0, 0x80, 0xB5, 0x85, 0xB0, 0x09, 0x93, 0x08, 0x92, 0x07, 0x91, 0x03, 0x90,
    ];
    let boot_printf_va = *find_exact(xip, &boot_pf_sig)
        .first()
        .ok_or_else(|| err_sig("boot_printf", "MyLab boot printf not found"))?;
    let u0_mmio_sig: [u8; 10] = [0x4A, 0xF2, 0x00, 0x01, 0xC4, 0xF2, 0x00, 0x01, 0x11, 0x60];
    let uart0_hw_init = find_exact(xip, &u0_mmio_sig)
        .first()
        .map(|&va| va - 16)
        .ok_or_else(|| err_sig("uart0_hw_init", "MyLab UART0 init not found"))?;
    let mut uart0_bx_lr_sites: Vec<(u32, &'static str)> = vec![(uart0_hw_init, "UART0 hw/IRQ0x24 init off")];
    let mut uart0_printf_sites: Vec<(u32, &'static str)> = Vec::new();
    {
        let u0_off = (uart0_hw_init - XIP_VA_BASE) as usize;
        let mut pfs = Vec::new();
        for rel in (0x300..0x560).step_by(2) {
            if u0_off + rel + 4 <= xip.len()
                && &xip[u0_off + rel..u0_off + rel + 4] == [0x83, 0xB0, 0x80, 0xB5]
            {
                pfs.push(uart0_hw_init + rel as u32);
            }
        }
        if pfs.len() >= 2 {
            uart0_printf_sites.push((pfs[0], "UART0 printf_1 off"));
            uart0_printf_sites.push((pfs[1], "UART0 printf_2 off"));
            if rd_u16(xip, (pfs[0] - 0x38 - XIP_VA_BASE) as usize) == 0xB580 {
                uart0_bx_lr_sites.push((pfs[0] - 0x38, "UART0 loop RX enable off"));
            }
        }
        for (off_a, off_b, label) in [
            (0x7Cu32, 0x6Cu32, "UART0 monitor banner/init off"),
            (0xE8u32, 0xD8u32, "UART0 432B heap alloc off"),
            (0x100u32, 0xF0u32, "UART0 per-frame poll off"),
        ] {
            if rd_u16(xip, (uart0_hw_init + off_a - XIP_VA_BASE) as usize) == 0xB580 {
                uart0_bx_lr_sites.push((uart0_hw_init + off_a, label));
            } else if rd_u16(xip, (uart0_hw_init + off_b - XIP_VA_BASE) as usize) == 0xB580 {
                uart0_bx_lr_sites.push((uart0_hw_init + off_b, label));
            }
        }
    }

    // 11. Main loop sync + ADC + idle timeouts/epilogue
    let te_callers = find_callers_of(xip, fn_te_wait);
    let main_sync_start = *te_callers
        .first()
        .ok_or_else(|| err_sig("main_sync_start", "MyLab main loop TE caller not found"))?;
    let reg_tick_80hz = *find_movw_movt_sram(xip, main_sync_start + 4, 0x20)
        .first()
        .ok_or_else(|| err_sig("reg_tick_80hz", "MyLab REG_TICK_60HZ not found"))?;
    let reg_fps_stat = reg_tick_80hz - 0x14;
    let main_sync_end = main_sync_start + 0x6C;
    let main_adc_call = find_callers_of(xip, fn_adc_update)
        .into_iter()
        .find(|&c| c < main_sync_start && main_sync_start - c < 0x140)
        .ok_or_else(|| err_sig("main_adc_call", "MyLab main-loop ADC call not found"))?;
    let idle_timeouts_va = idle_timeout_site(xip);
    let idle_epilogue_va = idle_timeouts_va.map(|va| va - 0x40);

    // 12. Boot/wake contrast + sound restore sites & safe setup movs r0, #3 sites (ONLY immediate co-2 == 0x2003!)
    let mut setup_bl_mov3_sites = Vec::new();
    let mut all_boot_contrast: Vec<(u32, u32, bool)> = Vec::new();
    for &c in &find_callers_of(xip, fn_bl_set) {
        let co = (c - XIP_VA_BASE) as usize;
        // CRITICAL: Only patch `movs r0, #3` immediately preceding `bl fn_bl_set`!
        // Never patch `movs r0, #3; str r0, [sp, #0xc]; bl fn_bl_set` where [sp,#0xc] is reused by SPI flash read!
        if rd_u16(xip, co - 2) == 0x2003 {
            setup_bl_mov3_sites.push(c - 2);
        }
        if c >= XIP_VA_BASE + 0x14 && find_movw_movt_sram(xip, c - 0x12, 0x12).contains(&save_base) {
            for back in (8..=0x14u32).step_by(2) {
                if decode_movw_movt(xip, c - back) == Some(save_base) {
                    if decode_t32_bl(xip, c + 14) == Some(fn_audio_set) {
                        all_boot_contrast.push((c - back, c + 18, true));
                    } else {
                        all_boot_contrast.push((c - back, c + 4, false));
                    }
                    break;
                }
            }
        }
    }
    let (boot_contrast_site, boot_contrast_sound_combined, extra_boot_contrast_sites) =
        if let Some(&(s, e, comb)) = all_boot_contrast.first() {
            (Some((s, e)), comb, all_boot_contrast[1..].to_vec())
        } else {
            (None, false, Vec::new())
        };

    let mut all_boot_sound: Vec<(u32, u32)> = Vec::new();
    for &c in &find_callers_of(xip, fn_audio_set) {
        if c >= XIP_VA_BASE + 0x14 && find_movw_movt_sram(xip, c - 0x12, 0x12).contains(&save_base) {
            for back in (8..=0x14u32).step_by(2) {
                if decode_movw_movt(xip, c - back) == Some(save_base) {
                    all_boot_sound.push((c - back, c + 4));
                    break;
                }
            }
        }
    }
    let (boot_sound_site, extra_boot_sound_sites) = if let Some(&first) = all_boot_sound.first() {
        (Some(first), all_boot_sound[1..].to_vec())
    } else {
        (None, Vec::new())
    };

    Ok(ResolvedRomSymbols {
        wave: Wave::MyLab,
        is_mylab: true,
        xip_file_start: MYLAB_XIP_FILE_START,
        xip_slack_end_va,
        fb_height: 160,
        pram_main_mode: false,
        xip_slack_va,
        stock_bl_lut_va,
        stock_bl_max_duty,
        rom_font_bitmaps,
        bg_obj_id,
        stock_settings_rows: [[0u16; 6]; 3],
        stock_mylab_settings_rows,
        reg_save_cfg,
        reg_stock_cfg_byte,
        reg_audio_gain,
        reg_idle_base,
        reg_bl_state,
        reg_snd_tempo_div,
        reg_dial_prev: 0,
        reg_adc_ready_flag,
        reg_snd_tick,
        reg_fps_stat,
        reg_tick_80hz,
        reg_fb_ptr,
        reg_spi_lcd_handle,
        ptr_settings_obj,
        ptr_sound_obj,
        ptr_contrast_obj,
        scratch_base,
        fn_adc_update,
        fn_lcd_dma_rect,
        fn_lcd_set_window,
        fn_timer_cfg_ptr,
        fn_timer_apply,
        fn_timer_stop,
        fn_btn_trig,
        fn_sfx_play,
        fn_state_set,
        fn_substate_set,
        fn_scene_draw,
        fn_spr_clear_all,
        fn_spr_spawn,
        fn_dma_busy,
        fn_dma_busy_inner,
        fn_dma_start,
        fn_te_wait,
        fn_audio_step,
        fn_save_flash,
        fn_spi_ready,
        fn_spi_reconf,
        fn_spi_tx,
        fn_gpio_set,
        fn_set_next_scene,
        fn_menu_get_item: 0,
        fn_menu_create: 0,
        fn_menu_set_cursor: 0,
        fn_menu_poll: 0,
        fn_menu_is_ok: 0,
        fn_str_lookup: 0,
        str_lookup_inner_bl: 0,
        fn_str_lookup_lang: 0,
        fn_flash_read: 0,
        fn_flash_erase: 0,
        fn_flash_write: 0,
        reg_lz4_stage_buf: 0,
        fn_malloc: 0,
        fn_free: 0,
        render_page_str_bl: 0,
        fn_fb_zero_fill,
        fn_fb_get_ptr,
        main_sync_start: Some(main_sync_start),
        main_sync_end: Some(main_sync_end),
        main_adc_call: Some(main_adc_call),
        dma_clear_entry: dma_clear_entry.map(|x| x.0),
        dma_clear_orig_target: dma_clear_entry.map(|x| x.1),
        te_wait_loop1_nop,
        fb_clear_rgb,
        fb_layer0,
        fb_layer0_ret,
        fb_layer1,
        uart0_bx_lr_sites,
        uart0_printf_sites,
        boot_printf_va,
        dial_systick_va: 0,
        audio_systick_va,
        idle_epilogue_va,
        idle_timeouts_va,
        fn_bl_set,
        fn_bl_on_ubfx,
        boot_contrast_site,
        boot_contrast_sound_combined,
        extra_boot_contrast_sites,
        setup_bl_mov3_sites,
        fn_audio_set,
        boot_sound_site,
        extra_boot_sound_sites,
        bl_ui_init_patch,
        bl_ui_update_patch: (bl_upd_start, bl_upd_epi),
        bl_ui_draw,
        snd_ui_init_patch,
        snd_ui_update_patch: (snd_upd_start, snd_upd_epi),
        snd_ui_draw,
        set_menu_tbl_va,
        set_menu_cnt_va,
        set_menu_tbl_ref2_va: Some(set_menu_tbl_ref2_va),
        set_menu_cnt_ref2_va: Some(set_menu_cnt_ref2_va),
        set_item_sel_patch: (set_item_sel_va, set_item_sel_end, set_item_sel_skip),
        set_switch_tail_patch: (set_switch_tail_va, set_switch_tail_va + 14, set_switch_exit),
        set_ui_draw,
        lz4_call_plain_va: 0,
        lz4_call_xor_va: 0,
        fn_lz4_decompress: 0,
        qol: None,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;

    #[test]
    fn verify_w3_neon_exact_symbols_if_present() {
        let Ok(path_str) = std::env::var("PARADISE_TEST_W3_ROM") else {
            return;
        };
        let p = Path::new(&path_str);
        if !p.exists() {
            return;
        }
        let rom = std::fs::read(p).unwrap();
        let s = resolve_symbols(&rom).expect("W3 symbols");
        assert_eq!(s.wave, Wave::Wave3);
        assert!(!s.pram_main_mode);
        assert_eq!(s.stock_bl_lut_va, 0x10094520);
        assert_eq!(s.stock_bl_max_duty, 316);
        assert_eq!(s.rom_font_bitmaps, 0x1009FD00);
        assert_eq!(s.bg_obj_id, 0x2BA);
        assert_eq!(s.reg_save_cfg, 0x18000298);
        assert_eq!(s.reg_audio_gain, 0x18000078);
        assert_eq!(s.reg_idle_base, 0x1800136C);
        assert_eq!(s.reg_bl_state, 0x180053D4);
        assert_eq!(s.reg_snd_tempo_div, 0x1800E4B6);
        assert_eq!(s.reg_dial_prev, 0x1800E6D9);
        assert_eq!(s.reg_adc_ready_flag, 0x18013A84);
        assert_eq!(s.reg_snd_tick, 0x18013AA4);
        assert_eq!(s.reg_fps_stat, 0x1801BAB0);
        assert_eq!(s.reg_tick_80hz, 0x1801BAC4);
        assert_eq!(s.reg_fb_ptr, 0x1801BF18);
        assert_eq!(s.reg_spi_lcd_handle, 0x1801C1C4);
        assert_eq!(s.ptr_settings_obj, 0x180138BC);
        assert_eq!(s.ptr_sound_obj, 0x180138FC);
        assert_eq!(s.ptr_contrast_obj, 0x18013900);
        assert_eq!(s.scratch_base, 0x1801BF24);
        assert_eq!(s.fn_adc_update, 0x10004D6C);
        assert_eq!(s.fn_lcd_dma_rect, 0x1002066C);
        assert_eq!(s.fn_lcd_set_window, 0x10020758);
        assert_eq!(s.fn_timer_cfg_ptr, 0x10028FF4);
        assert_eq!(s.fn_timer_apply, 0x10029054);
        assert_eq!(s.fn_timer_stop, 0x100290A8);
        assert_eq!(s.fn_btn_trig, 0x10006328);
        assert_eq!(s.fn_sfx_play, 0x10024BB0);
        assert_eq!(s.fn_state_set, 0x1006847C);
        assert_eq!(s.fn_substate_set, 0x100684AC);
        assert_eq!(s.fn_scene_draw, 0x1000A5A4);
        assert_eq!(s.fn_spr_clear_all, 0x1000A400);
        assert_eq!(s.fn_spr_spawn, 0x1007ECA0);
        assert_eq!(s.fn_dma_busy, 0x1007B1EC);
        assert_eq!(s.fn_dma_start, 0x1007B200);
        assert_eq!(s.fn_te_wait, 0x1007B21C);
        assert_eq!(s.fn_audio_step, 0x10093454);
        assert_eq!(s.fn_save_flash, 0x10093770);
        assert_eq!(s.fn_spi_ready, 0x100937C0);
        assert_eq!(s.fn_spi_reconf, 0x100937DE);
        assert_eq!(s.fn_spi_tx, 0x100937CA);
        assert_eq!(s.fn_gpio_set, 0x10093676);
        assert_eq!(s.fn_set_next_scene, 0x10002A5C);
        assert_eq!(s.fn_menu_get_item, 0x1002DC1C);
        assert_eq!(s.main_sync_start, Some(0x1006A562));
        assert_eq!(s.main_sync_end, Some(0x1006A5CE));
        assert_eq!(s.main_adc_call, Some(0x1006A4C2));
        assert_eq!(s.dma_clear_entry, Some(0x1007B1E8));
        assert_eq!(s.te_wait_loop1_nop, 0x1007B228);
        assert_eq!(s.fb_clear_rgb, 0x1007B798);
        assert_eq!(s.fb_layer0, 0x1007B7D2);
        assert_eq!(s.fb_layer1, 0x1007B7FA);
        assert_eq!(s.boot_printf_va, 0x10081348);
        assert_eq!(s.dial_systick_va, 0x10092850);
        assert_eq!(s.audio_systick_va, 0x100935D4);
        assert_eq!(s.idle_epilogue_va, Some(0x1002691E));
        assert_eq!(s.idle_timeouts_va, Some(0x1002695E));
        assert_eq!(s.fn_bl_set, 0x10003F14);
        assert_eq!(s.fn_bl_on_ubfx, 0x10004006);
        assert_eq!(s.boot_contrast_site, Some((0x10037F76, 0x10037F88)));
        assert_eq!(s.fn_audio_set, 0x100314AC);
        assert_eq!(s.boot_sound_site, Some((0x1006A356, 0x1006A368)));
        assert_eq!(s.bl_ui_init_patch, (0x10031856, 0x10031884));
        assert_eq!(s.bl_ui_update_patch, (0x100506AA, 0x100507FE));
        assert_eq!(s.bl_ui_draw, 0x1003174C);
        assert_eq!(s.snd_ui_init_patch, (0x10031A3A, 0x10031A68));
        assert_eq!(s.snd_ui_update_patch, (0x100504BA, 0x10050612));
        assert_eq!(s.snd_ui_draw, 0x1003190C);
        assert_eq!(s.set_menu_tbl_va, 0x100479A4);
        assert_eq!(s.set_menu_cnt_va, 0x100479AE);
        assert_eq!(s.set_item_sel_patch, (0x10047A6A, 0x10047A90, 0x10047AC2));
        assert_eq!(s.set_switch_tail_patch, (0x10047888, 0x10047894, 0x10047BDA));
        assert_eq!(s.set_ui_draw, 0x10021330);
        assert_eq!(s.fn_menu_create, 0x1002DBD4);
        assert_eq!(s.fn_menu_set_cursor, 0x1002DCFC);
        assert_eq!(s.fn_menu_poll, 0x1002DC64);
        assert_eq!(s.fn_menu_is_ok, 0x1002DC50);
        assert_eq!(s.fn_str_lookup, 0x10064EB8);
        assert_eq!(s.render_page_str_bl, 0x1002DE84);
        assert_eq!(s.fn_malloc, 0x1001A0CC);
        assert_eq!(s.fn_free, 0x10019FDC);
    }

    #[test]
    fn verify_w1_and_w2_symbols_if_present() {
        for (env_key, exp_wave, exp_bl, exp_bg, exp_pram) in [
            ("PARADISE_TEST_W1_ROM", Wave::Wave1, 281u16, 0x275u32, true),
            ("PARADISE_TEST_W2_ROM", Wave::Wave2, 290u16, 0x288u32, false),
        ] {
            let Ok(path) = std::env::var(env_key) else {
                continue;
            };
            let p = Path::new(&path);
            if !p.exists() {
                continue;
            }
            let rom = std::fs::read(p).unwrap();
            let s = resolve_symbols(&rom).expect("symbols");
            assert_eq!(s.wave, exp_wave, "{path}");
            assert_eq!(s.stock_bl_max_duty, exp_bl, "{path}");
            assert_eq!(s.bg_obj_id, exp_bg, "{path}");
            assert_eq!(s.pram_main_mode, exp_pram, "{path}");
            assert!(s.uart0_bx_lr_sites.len() >= 4, "{path} uart0 sites: {:?}", s.uart0_bx_lr_sites);
            assert_eq!(s.uart0_printf_sites.len(), 2, "{path}");
            // Verify W1 fn_adc_update prologue is two clean 16-bit instructions (`push {r7,lr}; sub sp, #N`)
            if exp_pram {
                let off = crate::rom::va_to_file(s.fn_adc_update);
                assert_eq!(rd_u16(&rom, off), 0xB580, "W1 fn_adc_update push {{r7,lr}}");
                assert_eq!(rd_u16(&rom, off + 2) & 0xFF80, 0xB080, "W1 fn_adc_update sub sp,#N");
                assert_eq!(s.fn_menu_create, 0x10027170);
                assert_eq!(s.fn_menu_set_cursor, 0x10027298);
                assert_eq!(s.fn_menu_poll, 0x10027200);
                assert_eq!(s.fn_menu_is_ok, 0x100271EC);
                assert_eq!(s.fn_str_lookup, 0x1005929C);
                assert_eq!(s.render_page_str_bl, 0x10027420);
                assert_eq!(s.fn_malloc, 0x10016358);
                assert_eq!(s.fn_free, 0x10016268);
            } else {
                assert_eq!(s.fn_menu_create, 0x1002D5C4);
                assert_eq!(s.fn_menu_set_cursor, 0x1002D6EC);
                assert_eq!(s.fn_menu_poll, 0x1002D654);
                assert_eq!(s.fn_menu_is_ok, 0x1002D640);
                assert_eq!(s.fn_str_lookup, 0x10065E80);
                assert_eq!(s.render_page_str_bl, 0x1002D874);
                assert_eq!(s.fn_malloc, 0x10018F28);
                assert_eq!(s.fn_free, 0x10018E38);
            }
        }
    }

    #[test]
    fn verify_mylab_symbols_if_present() {
        let Ok(path_str) = std::env::var("PARADISE_TEST_MYLAB_ROM") else {
            return;
        };
        let p = Path::new(&path_str);
        if !p.exists() {
            return;
        }
        let rom = std::fs::read(p).unwrap();
        let s = resolve_symbols(&rom).expect("MyLab symbols");
        assert_eq!(s.wave, Wave::MyLab);
        assert!(s.is_mylab);
        assert_eq!(s.fb_height, 160);
        assert_eq!(s.xip_file_start, MYLAB_XIP_FILE_START);
        assert_eq!(s.xip_slack_va, 0x10084000);
        assert_eq!(s.xip_slack_end_va, 0x10087000);
        assert_eq!(s.stock_bl_lut_va, 0x100697B0);
        assert_eq!(s.rom_font_bitmaps, 0x10073054);
        assert_eq!(s.bg_obj_id, 0x151);
        assert_eq!(s.reg_stock_cfg_byte, 0x18000680);
        assert_eq!(s.reg_save_cfg, 0x180006A8);
        assert_eq!(s.reg_audio_gain, 0x18000298);
        assert_eq!(s.reg_idle_base, 0x18001708);
        assert_eq!(s.reg_bl_state, 0x18005770);
        assert_eq!(s.reg_snd_tempo_div, 0x1800E65A);
        assert_eq!(s.reg_adc_ready_flag, 0x18011BAC);
        assert_eq!(s.reg_snd_tick, 0x18011BB4);
        assert_eq!(s.reg_fps_stat, 0x1801BDFC);
        assert_eq!(s.reg_tick_80hz, 0x1801BE10);
        assert_eq!(s.reg_fb_ptr, 0x1801C664);
        assert_eq!(s.scratch_base, 0x1801C670);
        assert_eq!(s.reg_spi_lcd_handle, 0x1801C920);
        assert_eq!(s.ptr_settings_obj, 0x18011A4C);
        assert_eq!(s.ptr_sound_obj, 0x180119B8);
        assert_eq!(s.ptr_contrast_obj, 0x180119B4);
        assert_eq!(s.fn_adc_update, 0x1000453C);
        assert_eq!(s.fn_dma_start, 0x100537A4);
        assert_eq!(s.fn_dma_busy, 0x10053790);
        assert_eq!(s.fn_te_wait, 0x100537C0);
        assert_eq!(s.te_wait_loop1_nop, 0x100537CC);
        assert_eq!(s.fn_bl_set, 0x100036D8);
        assert_eq!(s.fn_bl_on_ubfx, 0x10003886);
        assert_eq!(s.fn_audio_set, 0x100208B4);
        assert_eq!(s.fn_save_flash, 0x10068B1A);
        assert_eq!(s.audio_systick_va, 0x10068A00);
        assert_eq!(s.dial_systick_va, 0);
        assert_eq!(s.main_sync_start, Some(0x1004501A));
        assert_eq!(s.main_sync_end, Some(0x10045086));
        assert_eq!(s.main_adc_call, Some(0x10044F76));
        assert_eq!(s.idle_epilogue_va, Some(0x10018B9A));
        assert_eq!(s.idle_timeouts_va, Some(0x10018BDA));
        assert_eq!(s.boot_contrast_site, Some((0x10009FB8, 0x10009FDA)));
        assert!(s.boot_contrast_sound_combined);
        assert_eq!(s.extra_boot_contrast_sites, vec![(0x10029000, 0x10029012, false)]);
        assert_eq!(s.boot_sound_site, Some((0x10031B0E, 0x10031B22)));
        assert_eq!(s.extra_boot_sound_sites, vec![(0x10044EA2, 0x10044EB6)]);
        assert_eq!(s.setup_bl_mov3_sites, vec![0x1000A0B0, 0x1003E5E2]);
        assert_eq!(s.set_menu_tbl_va, 0x10037B44);
        assert_eq!(s.set_menu_cnt_va, 0x10037B4E);
        assert_eq!(s.set_item_sel_patch, (0x10037CBC, 0x10037CDE, 0x10037D20));
        assert_eq!(s.set_switch_tail_patch, (0x10037B18, 0x10037B26, 0x10037D24));
        assert_eq!(s.set_ui_draw, 0x10017E1C);
    }
}
