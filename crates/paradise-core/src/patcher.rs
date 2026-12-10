use serde::{Deserialize, Serialize};

use crate::arc2::{
    build_arc2, compact_sec1, parse_arc2, parse_sec0_subtables, strip_dead_sec0_tables, wr_u16,
    wr_u32,
};
use crate::locale::{build_pruned_locale, parse_font_tables, ALL_LANG_CODES};
use crate::rom::{
    detect_edition, is_mylab_rom, sha256_hex, va_to_file_at, validate_sonix_rom,
    verify_zero_brick_invariants, xip_used_end, EcoError, Result, RomInspection, SafetyAudit, Wave,
    ARC2_MAIN_OFFSET, MYLAB_MAIN_ARC2_OFFSET, MYLAB_SAVE_AREA_START, MYLAB_XIP_FILE_START,
    SAVE_AREA_START, XIP_FILE_END, XIP_FILE_START,
};
use crate::signatures::{resolve_symbols, ResolvedRomSymbols};

/// Precompiled 100% position-independent clean-room Thumb-2 payload (zero relocations!).
pub const ECO_PAYLOAD_BIN: &[u8] = include_bytes!("../../../firmware/eco_payload.bin");

// Export offsets verified by firmware/build_payload.sh (eco_payload_meta.json)
const OFF_SETTINGS_MENU_TABLE: u32 = 0x10C;
const OFF_STR_FPS_VAL: usize = 0x1AE;
const OFF_FB_HEIGHT: usize = 0x1FA;
const OFF_REG_STOCK_CFG_BYTE: usize = 0x1FC;
const OFF_SETTINGS_MENU_TABLE_MYLAB: u32 = 0x200;
const OFF_FN_STOCK_BL_SET: usize = 0x228;
const OFF_QOL_FLAGS: usize = 0x22C;
const OFF_QOL_RESERVED: usize = 0x230;
const OFF_REG_SITTER_STATE: usize = 0x234;
const OFF_REG_CARE_MISS: usize = 0x238;
const OFF_REG_BIO_FUEL: usize = 0x23C;
const OFF_REG_RTC_LAST: usize = 0x240;
const OFF_REG_RTC_NOW: usize = 0x244;
const OFF_FN_BATT_GET: usize = 0x248;
const OFF_FN_GET_GP: usize = 0x24C;
const OFF_FN_SPEND_GP: usize = 0x250;
const OFF_FN_RTC_READ: usize = 0x254;
const OFF_FN_RTC_TO_EPOCH: usize = 0x258;
const OFF_FN_EVENT_DONE: usize = 0x25C;
const OFF_FN_EVENT_CLEAR: usize = 0x260;
const OFF_FN_EVENT_REQ: usize = 0x264;
const OFF_FN_GET_CHARA_INFO: usize = 0x268;
const OFF_FN_CARE_TICK: usize = 0x26C;
const OFF_FN_DAILY_ROLLOVER: usize = 0x270;
const OFF_FN_CATCHUP_ORIG: usize = 0x274;
const OFF_FN_ADD_HAPPY: usize = 0x278;
const OFF_FN_MENU_CREATE: usize = 0x31C;
const OFF_FN_MENU_SET_CURSOR: usize = 0x320;
const OFF_FN_MENU_POLL: usize = 0x324;
const OFF_FN_MENU_IS_OK: usize = 0x328;
const OFF_FN_STR_LOOKUP: usize = 0x32C;
const OFF_FN_MALLOC: usize = 0x330;
const OFF_FN_FREE: usize = 0x334;

const OFF_V2_DMA_START_GUARD: u32 = 1060;
const OFF_V2_DIRTY_SYNC_AND_BLIT: u32 = 1140;
const OFF_V2_W1_DMA_BUSY_WFI: u32 = 1686;
const OFF_V2_W1_DMA_START_DIRTY: u32 = 1704;
const OFF_V2_IDLE_DIM_HOOK: u32 = 1824;
const OFF_V2_ADC_POWER_GATE_HOOK: u32 = 2222;
const OFF_V2_DIAL_SYSTICK_HOOK: u32 = 2986;
const OFF_V2_AUDIO_SYSTICK_HOOK: u32 = 3074;
const OFF_V2_BL_SET: u32 = 3228;
const OFF_V2_BOOT_APPLY_CONTRAST: u32 = 3298;
const OFF_V2_AUDIO_SET: u32 = 3316;
const OFF_V2_BOOT_APPLY_SOUND: u32 = 3372;
const OFF_V2_APPLY_IDLE_TIMEOUTS: u32 = 3492;
const OFF_V2_BRIGHTNESS_INIT_HOOK: u32 = 3642;
const OFF_V2_BRIGHTNESS_UPDATE_HOOK: u32 = 3684;
const OFF_V2_BRIGHTNESS_DRAW_HOOK: u32 = 3916;
const OFF_V2_SOUND_INIT_HOOK: u32 = 4380;
const OFF_V2_SOUND_UPDATE_HOOK: u32 = 4444;
const OFF_V2_SOUND_DRAW_HOOK: u32 = 4720;
const OFF_V2_QOL_TIME_BUCKET_HOOK: u32 = 5070;
const OFF_V2_QOL_SITTER_NOW_EPOCH_HOOK: u32 = 5198;
const OFF_V2_QOL_SITTER_GP_CHECK_HOOK: u32 = 5238;
const OFF_V2_QOL_SITTER_SPEND_HOOK: u32 = 5356;
const OFF_V2_QOL_ALERT_SFX_HOOK: u32 = 5452;
const OFF_V2_QOL_DEFER_WAKE_DONE_HOOK: u32 = 5504;
const OFF_V2_QOL_TICK_HOOK: u32 = 5562;
const OFF_V2_QOL_CATCHUP_ENTRY_HOOK: u32 = 5946;
const OFF_V2_OEM_MENU_STR_HOOK: u32 = 6332;
const OFF_V2_SETTINGS_SELECT_HOOK: u32 = 7382;
const OFF_V2_SETTINGS_SWITCH_TAIL: u32 = 7572;
const OFF_V2_SETTINGS_DRAW_HOOK: u32 = 8092;

const QOL_F_WAKE_FIX: u32 = 1 << 0;
const QOL_F_AUTO_SITTER: u32 = 1 << 1;
const QOL_F_DAY_PASS: u32 = 1 << 2;
const QOL_F_WAKE_SHIFT: u32 = 1 << 3;
const QOL_F_NO_PENALTY: u32 = 1 << 4;
const QOL_F_ALERT_VOL: u32 = 1 << 5;
const QOL_F_TELEMETRY_HUD: u32 = 1 << 6;
const QOL_F_TRAVEL_FREEZE: u32 = 1 << 7;

const FEAT_POWER_CORE: u32 = 1 << 0;
const FEAT_STOCK_VISUALS: u32 = 1 << 1;
const FEAT_FINE_UI_ECO: u32 = 1 << 2;
const FEAT_WAVE1_PRAM: u32 = 1 << 3;
const FEAT_MYLAB: u32 = 1 << 4;

const MYLAB_FINE_BL_LUT: [u16; 16] = [4, 7, 10, 14, 18, 23, 29, 35, 42, 50, 58, 67, 76, 85, 93, 100];

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum PatchProfile {
    SafeMaxV3,
    StockVisuals,
    SpaceCompactor,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PatchOptions {
    pub profile: PatchProfile,
    pub power_core: bool,
    pub fine_ui_eco: bool,
    pub compact_arc2: bool,
    #[serde(default)]
    pub wave3_lz4_all_sprites: bool,
    pub prune_dead_glyphs: bool,
    pub keep_languages: Vec<String>,
    #[serde(default)]
    pub qol_wake_catchup_fix: bool,
    #[serde(default)]
    pub qol_auto_sitter: bool,
    #[serde(default)]
    pub qol_sitter_day_pass: bool,
    #[serde(default)]
    pub qol_wake_shift: bool,
    #[serde(default)]
    pub qol_no_sitter_penalty: bool,
    #[serde(default)]
    pub qol_alert_volume: bool,
    #[serde(default)]
    pub qol_telemetry_hud: bool,
    #[serde(default)]
    pub qol_travel_freeze: bool,
}

impl PatchOptions {
    pub fn any_qol_enabled(&self) -> bool {
        self.qol_wake_catchup_fix
            || self.qol_auto_sitter
            || self.qol_sitter_day_pass
            || self.qol_wake_shift
            || self.qol_no_sitter_penalty
            || self.qol_alert_volume
            || self.qol_telemetry_hud
            || self.qol_travel_freeze
    }

    pub fn needs_eco_menu_qol(&self) -> bool {
        self.qol_auto_sitter
            || self.qol_wake_shift
            || self.qol_alert_volume
            || self.qol_telemetry_hud
            || self.qol_travel_freeze
    }

    pub fn needs_catchup_hook(&self) -> bool {
        self.qol_wake_catchup_fix
            || self.qol_auto_sitter
            || self.qol_sitter_day_pass
            || self.qol_travel_freeze
    }

    fn qol_flags_mask(&self) -> u32 {
        let mut f = 0u32;
        if self.qol_wake_catchup_fix { f |= QOL_F_WAKE_FIX; }
        if self.qol_auto_sitter { f |= QOL_F_AUTO_SITTER; }
        if self.qol_sitter_day_pass { f |= QOL_F_DAY_PASS; }
        if self.qol_wake_shift { f |= QOL_F_WAKE_SHIFT; }
        if self.qol_no_sitter_penalty { f |= QOL_F_NO_PENALTY; }
        if self.qol_alert_volume { f |= QOL_F_ALERT_VOL; }
        if self.qol_telemetry_hud { f |= QOL_F_TELEMETRY_HUD; }
        if self.qol_travel_freeze { f |= QOL_F_TRAVEL_FREEZE; }
        f
    }
}

impl Default for PatchOptions {
    fn default() -> Self {
        Self {
            profile: PatchProfile::SpaceCompactor,
            power_core: false,
            fine_ui_eco: false,
            compact_arc2: true,
            wave3_lz4_all_sprites: false,
            prune_dead_glyphs: false,
            keep_languages: ALL_LANG_CODES.iter().map(|s| s.to_string()).collect(),
            qol_wake_catchup_fix: false,
            qol_auto_sitter: false,
            qol_sitter_day_pass: false,
            qol_wake_shift: false,
            qol_no_sitter_penalty: false,
            qol_alert_volume: false,
            qol_telemetry_hud: false,
            qol_travel_freeze: false,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PatchReport {
    pub edition: String,
    pub wave: Wave,
    pub wave_label: String,
    pub input_sha256: String,
    pub output_sha256: String,
    pub profile: PatchProfile,
    pub xip_slack_added_bytes: usize,
    pub orig_arc2_bytes: usize,
    pub new_arc2_bytes: usize,
    pub sec0_bytes_saved: usize,
    pub sec1_rle_bytes_saved: usize,
    pub sec1_lz4_bytes_saved: usize,
    pub sec1_dedup_bytes_saved: usize,
    pub sec1_font_bytes_saved: usize,
    pub sec2_lang_bytes_saved: usize,
    pub total_space_saved_bytes: isize,
    pub free_flash_before_saves: usize,
    pub kept_languages: Vec<String>,
    pub dropped_languages: Vec<String>,
    pub primary_fallback_lang: String,
    pub hooks_applied: Vec<String>,
    pub safety_audit: SafetyAudit,
}

/* ---- Thumb-2 Instruction Encoders ---- */

fn t16_nop() -> [u8; 2] {
    [0x00, 0xBF]
}

fn t16_wfi() -> [u8; 2] {
    [0x30, 0xBF]
}

fn t16_bx_lr() -> [u8; 2] {
    [0x70, 0x47]
}

fn t16_movs_imm(reg: u8, imm8: u8) -> [u8; 2] {
    let hw: u16 = 0x2000 | ((reg as u16) << 8) | (imm8 as u16);
    hw.to_le_bytes()
}

fn t16_b(from_va: u32, to_va: u32) -> [u8; 2] {
    let delta = (to_va as i64) - (from_va as i64 + 4);
    assert!(delta % 2 == 0 && (-2048..=2046).contains(&delta), "t16_b out of range");
    let hw: u16 = 0xE000 | (((delta >> 1) as u16) & 0x07FF);
    hw.to_le_bytes()
}

fn t32_branch(from_va: u32, to_va: u32, is_bl: bool) -> [u8; 4] {
    let delta = (to_va as i64) - (from_va as i64 + 4);
    assert!(delta % 2 == 0 && (-16_777_216..=16_777_214).contains(&delta), "t32 branch out of range");
    let d = delta as u32;
    let s = (d >> 24) & 1;
    let i1 = (d >> 23) & 1;
    let i2 = (d >> 22) & 1;
    let j1 = (1 - i1) ^ s;
    let j2 = (1 - i2) ^ s;
    let imm10 = (d >> 12) & 0x3FF;
    let imm11 = (d >> 1) & 0x7FF;
    let hw1: u16 = (0xF000 | (s << 10) | imm10) as u16;
    let base2: u32 = if is_bl { 0xD000 } else { 0x9000 };
    let hw2: u16 = (base2 | (j1 << 13) | (j2 << 11) | imm11) as u16;
    let mut out = [0u8; 4];
    out[0..2].copy_from_slice(&hw1.to_le_bytes());
    out[2..4].copy_from_slice(&hw2.to_le_bytes());
    out
}

fn t32_bl(from_va: u32, to_va: u32) -> [u8; 4] {
    t32_branch(from_va, to_va, true)
}

fn t32_b_w(from_va: u32, to_va: u32) -> [u8; 4] {
    t32_branch(from_va, to_va, false)
}

fn t32_movw(rd: u8, imm16: u16) -> [u8; 4] {
    let imm4 = (imm16 >> 12) & 0xF;
    let i = (imm16 >> 11) & 1;
    let imm3 = (imm16 >> 8) & 7;
    let imm8 = imm16 & 0xFF;
    let hw1 = 0xF240 | (i << 10) | imm4;
    let hw2 = (imm3 << 12) | ((rd as u16) << 8) | imm8;
    let mut out = [0u8; 4];
    out[0..2].copy_from_slice(&hw1.to_le_bytes());
    out[2..4].copy_from_slice(&hw2.to_le_bytes());
    out
}

fn t32_movt(rd: u8, imm16: u16) -> [u8; 4] {
    let imm4 = (imm16 >> 12) & 0xF;
    let i = (imm16 >> 11) & 1;
    let imm3 = (imm16 >> 8) & 7;
    let imm8 = imm16 & 0xFF;
    let hw1 = 0xF2C0 | (i << 10) | imm4;
    let hw2 = (imm3 << 12) | ((rd as u16) << 8) | imm8;
    let mut out = [0u8; 4];
    out[0..2].copy_from_slice(&hw1.to_le_bytes());
    out[2..4].copy_from_slice(&hw2.to_le_bytes());
    out
}

/* ---- Minimal Thumb-2 Helper Emitters ---- */

/// 8-word (32 B/iter) `stmia.w` framebuffer fill helper (`r0 = pixel32, r1 = fb_ptr`).
/// `bursts = 0x400` for 32 KB (128x128 Paradise) or `0x500` for 40 KB (128x160 MyLab).
fn build_fill_fb_helper(bursts: u16) -> Vec<u8> {
    let mut c = Vec::new();
    c.extend_from_slice(&[0x2D, 0xE9, 0xF0, 0x47]); // push.w {r4-r10, lr}
    c.extend_from_slice(&[0x02, 0x46]); // mov r2, r0
    c.extend_from_slice(&[0x03, 0x46]); // mov r3, r0
    c.extend_from_slice(&[0x04, 0x46]); // mov r4, r0
    c.extend_from_slice(&[0x05, 0x46]); // mov r5, r0
    c.extend_from_slice(&[0x06, 0x46]); // mov r6, r0
    c.extend_from_slice(&[0x07, 0x46]); // mov r7, r0
    c.extend_from_slice(&[0x80, 0x46]); // mov r8, r0
    c.extend_from_slice(&[0x81, 0x46]); // mov r9, r0
    c.extend_from_slice(&t32_movw(10, bursts)); // movw r10, #bursts
    // loop:
    c.extend_from_slice(&[0xA1, 0xE8, 0xFC, 0x03]); // stmia.w r1!, {r2-r9}
    c.extend_from_slice(&[0xBA, 0xF1, 0x01, 0x0A]); // subs.w r10, r10, #1
    c.extend_from_slice(&[0xFA, 0xD1]); // bne loop (-8 bytes)
    c.extend_from_slice(&[0xBD, 0xE8, 0xF0, 0x87]); // pop.w {r4-r10, pc}
    c
}

fn build_layer0_trampoline(tramp_va: u32, fill_va: u32, ret_va: u32) -> Vec<u8> {
    // On entry: r0 = layer_cfg (live!), ip = reg_fb_ptr (live!), r2 = pixel32, r3 = fb_ptr.
    // push {r0, lr}; mov r0, r2; mov r1, r3; bl fill_fb; pop {r0, lr}; b.w ret_va
    let mut c = Vec::new();
    c.extend_from_slice(&[0x01, 0xB5]); // push {r0, lr}
    c.extend_from_slice(&[0x10, 0x46]); // mov r0, r2
    c.extend_from_slice(&[0x19, 0x46]); // mov r1, r3
    c.extend_from_slice(&t32_bl(tramp_va + c.len() as u32, fill_va));
    c.extend_from_slice(&[0x5D, 0xF8, 0x04, 0x0B]); // ldr r0, [sp], #4
    c.extend_from_slice(&[0x5D, 0xF8, 0x04, 0xEB]); // ldr lr, [sp], #4
    c.extend_from_slice(&t32_b_w(tramp_va + c.len() as u32, ret_va));
    c
}

fn build_dma_lcd_clear_helper(
    va: u32,
    fn_fb_zero_fill: u32,
    fn_fb_get_ptr: u32,
    fn_dma_start: u32,
    fn_dma_busy: u32,
) -> Vec<u8> {
    let mut c = Vec::new();
    c.extend_from_slice(&[0x80, 0xB5]); // push {r7, lr}
    c.extend_from_slice(&t32_bl(va + c.len() as u32, fn_fb_zero_fill));
    c.extend_from_slice(&t32_bl(va + c.len() as u32, fn_fb_get_ptr));
    c.extend_from_slice(&t32_bl(va + c.len() as u32, fn_dma_start));
    let wait_va = va + c.len() as u32;
    c.extend_from_slice(&t32_bl(wait_va, fn_dma_busy));
    c.extend_from_slice(&[0x08, 0xB1]); // cbz r0, +2 (skips 2B wfi + 2B b -> pop {r7, pc})
    c.extend_from_slice(&t16_wfi());
    c.extend_from_slice(&t16_b(va + c.len() as u32, wait_va));
    c.extend_from_slice(&[0x80, 0xBD]); // pop {r7, pc}
    c
}

fn build_idle_dim_trampoline(va: u32, hook_va: u32) -> Vec<u8> {
    let mut c = Vec::new();
    c.extend_from_slice(&t32_bl(va, hook_va));
    c.extend_from_slice(&[0x06, 0xB0]); // add sp, #0x18
    c.extend_from_slice(&[0x80, 0xBD]); // pop {r7, pc}
    c
}

fn populate_eco_config(
    payload: &mut [u8],
    syms: &ResolvedRomSymbols,
    opts: &PatchOptions,
    w1_adc_tramp_va: Option<u32>,
    catchup_tramp_va: Option<u32>,
) -> Result<()> {
    let mut feat = 0u32;
    if opts.power_core {
        feat |= FEAT_POWER_CORE;
    }
    if opts.profile == PatchProfile::StockVisuals {
        feat |= FEAT_STOCK_VISUALS;
    }
    if opts.fine_ui_eco {
        feat |= FEAT_FINE_UI_ECO;
    }
    if syms.pram_main_mode {
        feat |= FEAT_WAVE1_PRAM;
    }
    if syms.is_mylab {
        feat |= FEAT_MYLAB;
    }

    wr_u32(payload, 0x008, feat);
    wr_u32(payload, 0x00C, syms.bg_obj_id);

    wr_u32(payload, 0x010, syms.reg_save_cfg);
    wr_u32(payload, 0x014, syms.reg_audio_gain);
    wr_u32(payload, 0x018, syms.reg_idle_base);
    wr_u32(payload, 0x01C, syms.reg_bl_state);
    wr_u32(payload, 0x020, syms.reg_snd_tempo_div);
    wr_u32(payload, 0x024, syms.reg_dial_prev);
    wr_u32(payload, 0x028, syms.reg_adc_ready_flag);
    wr_u32(payload, 0x02C, syms.reg_snd_tick);
    wr_u32(payload, 0x030, syms.reg_fps_stat);
    wr_u32(payload, 0x034, syms.reg_tick_80hz);
    wr_u32(payload, 0x038, syms.reg_fb_ptr);
    wr_u32(payload, 0x03C, syms.reg_spi_lcd_handle);
    wr_u32(payload, 0x040, syms.ptr_settings_obj);
    wr_u32(payload, 0x044, syms.ptr_sound_obj);
    wr_u32(payload, 0x048, syms.ptr_contrast_obj);
    wr_u32(payload, 0x04C, syms.rom_font_bitmaps);
    wr_u32(payload, 0x050, syms.scratch_base);

    let thumb = |va: u32| if va == 0 { 0 } else { va | 1 };
    let adc_target = w1_adc_tramp_va.unwrap_or(syms.fn_adc_update);
    wr_u32(payload, 0x054, thumb(adc_target));
    wr_u32(payload, 0x058, thumb(syms.fn_lcd_dma_rect));
    wr_u32(payload, 0x05C, thumb(syms.fn_lcd_set_window));
    wr_u32(payload, 0x060, thumb(syms.fn_timer_cfg_ptr));
    wr_u32(payload, 0x064, thumb(syms.fn_timer_apply));
    wr_u32(payload, 0x068, thumb(syms.fn_timer_stop));
    wr_u32(payload, 0x06C, thumb(syms.fn_btn_trig));
    wr_u32(payload, 0x070, thumb(syms.fn_sfx_play));
    wr_u32(payload, 0x074, thumb(syms.fn_state_set));
    wr_u32(payload, 0x078, thumb(syms.fn_substate_set));
    wr_u32(payload, 0x07C, thumb(syms.fn_scene_draw));
    wr_u32(payload, 0x080, thumb(syms.fn_spr_clear_all));
    wr_u32(payload, 0x084, thumb(syms.fn_spr_spawn));
    wr_u32(payload, 0x088, thumb(syms.fn_dma_busy));
    wr_u32(payload, 0x08C, thumb(syms.fn_dma_busy_inner));
    wr_u32(payload, 0x090, thumb(syms.fn_te_wait));
    wr_u32(payload, 0x094, thumb(syms.fn_audio_step));
    wr_u32(payload, 0x098, thumb(syms.fn_save_flash));
    wr_u32(payload, 0x09C, thumb(syms.fn_spi_ready));
    wr_u32(payload, 0x0A0, thumb(syms.fn_spi_reconf));
    wr_u32(payload, 0x0A4, thumb(syms.fn_spi_tx));
    wr_u32(payload, 0x0A8, thumb(syms.fn_gpio_set));
    wr_u32(payload, 0x0AC, thumb(syms.fn_set_next_scene));
    wr_u32(payload, 0x0B0, thumb(syms.fn_menu_get_item));
    wr_u32(payload, 0x0B4, 0);

    wr_u16(payload, OFF_FB_HEIGHT, syms.fb_height);
    wr_u32(payload, OFF_REG_STOCK_CFG_BYTE, syms.reg_stock_cfg_byte);
    if !opts.fine_ui_eco {
        wr_u32(payload, OFF_FN_STOCK_BL_SET, thumb(syms.fn_bl_set));
    }

    if syms.is_mylab {
        // MyLab Timer2 PWM clamps duty to 0..100 -> smooth 16-step curve 4..100
        for (i, &d) in MYLAB_FINE_BL_LUT.iter().enumerate() {
            wr_u16(payload, 0x0B8 + i * 2, d);
        }
        // MyLab active FPS labels (60 Hz tick: 60/3=20, 60/4=15, 60/5=12)
        let mylab_fps: [[u8; 4]; 3] = [*b"20\0\0", *b"15\0\0", *b"12\0\0"];
        for (i, s) in mylab_fps.iter().enumerate() {
            payload[OFF_STR_FPS_VAL + i * 4..OFF_STR_FPS_VAL + (i + 1) * 4].copy_from_slice(s);
        }
        // Copy stock 4-row MyLab SETTINGS table verbatim + append 5th ECO row (str_id 9 = "DISPLAY" in all 9 langs)
        for r in 0..4 {
            wr_u32(
                payload,
                OFF_SETTINGS_MENU_TABLE_MYLAB as usize + r * 8,
                syms.stock_mylab_settings_rows[r][0],
            );
            wr_u32(
                payload,
                OFF_SETTINGS_MENU_TABLE_MYLAB as usize + r * 8 + 4,
                syms.stock_mylab_settings_rows[r][1],
            );
        }
        wr_u32(payload, OFF_SETTINGS_MENU_TABLE_MYLAB as usize + 4 * 8, 9);
        wr_u32(payload, OFF_SETTINGS_MENU_TABLE_MYLAB as usize + 4 * 8 + 4, 0);
    } else {
        // Customize max duty entry [15] of fine_bl_lut to match exact wave hardware max (281 / 290 / 316)
        wr_u16(payload, 0x0B8 + 15 * 2, syms.stock_bl_max_duty);

        // Copy stock 3-row SETTINGS menu table verbatim + append 4th ECO row (string ID 49)
        for r in 0..3 {
            for c in 0..6 {
                wr_u16(
                    payload,
                    OFF_SETTINGS_MENU_TABLE as usize + (r * 6 + c) * 2,
                    syms.stock_settings_rows[r][c],
                );
            }
        }
        let eco_row: [u16; 6] = [49, 0, 0, 0, 0, 0];
        for c in 0..6 {
            wr_u16(
                payload,
                OFF_SETTINGS_MENU_TABLE as usize + (3 * 6 + c) * 2,
                eco_row[c],
            );
        }
    }

    if !syms.is_mylab && opts.any_qol_enabled() {
        let q = syms.qol.as_ref().ok_or_else(|| {
            EcoError::SignatureNotFound {
                symbol: "qol",
                reason: "Paradise QoL symbols unavailable".into(),
            }
        })?;
        wr_u32(payload, OFF_QOL_FLAGS, opts.qol_flags_mask());
        wr_u32(payload, OFF_QOL_RESERVED, 0);
        wr_u32(payload, OFF_REG_SITTER_STATE, q.reg_sitter_state);
        wr_u32(payload, OFF_REG_CARE_MISS, q.reg_care_miss);
        wr_u32(payload, OFF_REG_BIO_FUEL, q.reg_bio_fuel);
        wr_u32(payload, OFF_REG_RTC_LAST, q.reg_rtc_last);
        wr_u32(payload, OFF_REG_RTC_NOW, q.reg_rtc_now);
        wr_u32(payload, OFF_FN_BATT_GET, thumb(q.fn_batt_get));
        wr_u32(payload, OFF_FN_GET_GP, thumb(q.fn_get_gp));
        wr_u32(payload, OFF_FN_SPEND_GP, thumb(q.fn_spend_gp));
        wr_u32(payload, OFF_FN_RTC_READ, thumb(q.fn_rtc_read));
        wr_u32(payload, OFF_FN_RTC_TO_EPOCH, thumb(q.fn_rtc_to_epoch));
        wr_u32(payload, OFF_FN_EVENT_DONE, thumb(q.fn_event_done));
        wr_u32(payload, OFF_FN_EVENT_CLEAR, thumb(q.fn_event_clear));
        wr_u32(payload, OFF_FN_EVENT_REQ, thumb(q.fn_event_req));
        wr_u32(payload, OFF_FN_GET_CHARA_INFO, thumb(q.fn_get_chara_info));
        wr_u32(payload, OFF_FN_CARE_TICK, thumb(q.fn_care_tick));
        wr_u32(payload, OFF_FN_DAILY_ROLLOVER, thumb(q.fn_daily_rollover));
        wr_u32(payload, OFF_FN_CATCHUP_ORIG, thumb(catchup_tramp_va.unwrap_or(0)));
        wr_u32(payload, OFF_FN_ADD_HAPPY, thumb(q.fn_add_happy));
    }
    if !syms.is_mylab && opts.fine_ui_eco {
        wr_u32(payload, OFF_FN_MENU_CREATE, thumb(syms.fn_menu_create));
        wr_u32(payload, OFF_FN_MENU_SET_CURSOR, thumb(syms.fn_menu_set_cursor));
        wr_u32(payload, OFF_FN_MENU_POLL, thumb(syms.fn_menu_poll));
        wr_u32(payload, OFF_FN_MENU_IS_OK, thumb(syms.fn_menu_is_ok));
        wr_u32(payload, OFF_FN_STR_LOOKUP, thumb(syms.fn_str_lookup));
        wr_u32(payload, OFF_FN_MALLOC, thumb(syms.fn_malloc));
        wr_u32(payload, OFF_FN_FREE, thumb(syms.fn_free));
    }
    Ok(())
}

fn write_patch_pad_nops(
    opt: &mut [u8],
    xip_file_start: usize,
    va: u32,
    end_va: u32,
    code: &[u8],
) -> Result<()> {
    let span = (end_va.saturating_sub(va)) as usize;
    if code.len() > span || (span - code.len()) % 2 != 0 {
        return Err(EcoError::PatchMismatch {
            va,
            desc: format!("code len {} does not fit span {}", code.len(), span),
        });
    }
    let off = va_to_file_at(va, xip_file_start);
    opt[off..off + code.len()].copy_from_slice(code);
    let mut p = off + code.len();
    while p < off + span {
        opt[p..p + 2].copy_from_slice(&t16_nop());
        p += 2;
    }
    Ok(())
}

/// Inspect any 16 MiB Tamagotchi Paradise (Wave 1, 2, or 3) or MyLab ROM without modifying it.
pub fn inspect_rom(rom: &[u8]) -> Result<RomInspection> {
    validate_sonix_rom(rom)?;
    let mylab = is_mylab_rom(rom);
    let arc_off = if mylab { MYLAB_MAIN_ARC2_OFFSET } else { ARC2_MAIN_OFFSET };
    let save_start = if mylab { MYLAB_SAVE_AREA_START } else { SAVE_AREA_START };
    let arc = parse_arc2(&rom[..save_start], arc_off)?;
    if !arc.checksum_ok() || arc.sections.len() < 3 {
        return Err(EcoError::InvalidArc2 {
            offset: arc_off,
            reason: "Invalid resource archive checksum or section count".into(),
        });
    }
    let sec0 = &arc.sections[0].data;
    let sec1 = &arc.sections[1].data;
    let sec2 = &arc.sections[2].data;
    let tbls = parse_sec0_subtables(sec0)?;
    let sec2_arc = parse_arc2(sec2, 0)?;
    let fonts = parse_font_tables(sec0)?;

    let sprite_offsets = crate::arc2::sprite_offsets(sec1)?;
    let sprite_count = sprite_offsets.len();
    let mut font_total_bytes = 0usize;
    let mut offs = sprite_offsets.clone();
    offs.sort_unstable();
    offs.dedup();
    let mut has_lz4_sprites = false;
    for (idx, &o) in offs.iter().enumerate() {
        let nxt = offs.get(idx + 1).copied().unwrap_or(sec1.len());
        let b = &sec1[o..nxt];
        if b.len() >= 5 && (b[4] & 0x08) != 0 {
            has_lz4_sprites = true;
            break;
        }
    }
    for ft in &fonts {
        let Some(&o) = sprite_offsets.get(ft.spr_id) else {
            continue;
        };
        if let Ok(pos) = offs.binary_search(&o) {
            let nxt = offs.get(pos + 1).copied().unwrap_or(sec1.len());
            font_total_bytes += nxt.saturating_sub(o);
        }
    }

    let (xip_used, xip_slack) = if mylab {
        let mx = &rom[MYLAB_XIP_FILE_START..MYLAB_XIP_FILE_START + 0x87000];
        let mut end = mx.len();
        while end > 0 && mx[end - 1] == 0xFF {
            end -= 1;
        }
        (end, mx.len().saturating_sub(end))
    } else {
        let u = xip_used_end(rom);
        (u, (XIP_FILE_END - XIP_FILE_START).saturating_sub(u))
    };
    let already_patched = if mylab {
        rom[MYLAB_XIP_FILE_START..MYLAB_XIP_FILE_START + 0x87000]
            .windows(4)
            .any(|w| w == b"PECO")
    } else {
        rom[XIP_FILE_START..XIP_FILE_END]
            .windows(4)
            .any(|w| w == b"PECO")
    };

    let (wave, stock_bl_max_duty, pram_main_mode) = match resolve_symbols(rom) {
        Ok(s) => (s.wave, s.stock_bl_max_duty, s.pram_main_mode),
        Err(_) => {
            if mylab {
                (Wave::MyLab, 160, false)
            } else {
                let w = if sprite_count >= 2500 {
                    Wave::Wave3
                } else if sprite_count >= 1900 {
                    Wave::Wave2
                } else {
                    Wave::Wave1
                };
                (w, 316, w == Wave::Wave1)
            }
        }
    };

    let language_sizes: Vec<(String, usize)> = sec2_arc
        .sections
        .iter()
        .enumerate()
        .map(|(i, s)| {
            let name = ALL_LANG_CODES.get(i).copied().unwrap_or("?").to_string();
            (name, s.raw_sz)
        })
        .collect();

    let has_active_tbl12 = tbls
        .get(12)
        .map(|t| t.iter().any(|&b| b != 0))
        .unwrap_or(false);

    let arc_end = arc_off + arc.total_size();
    let free_flash_before_saves = save_start.saturating_sub(arc_end);

    Ok(RomInspection {
        edition: if mylab {
            "Tamagotchi MyLab (128x160 Companion)".to_string()
        } else {
            detect_edition(rom, sprite_count, wave)
        },
        wave,
        wave_label: wave.label().to_string(),
        sha256: sha256_hex(rom),
        xip_used_bytes: xip_used,
        xip_slack_bytes: xip_slack,
        arc2_offset: arc_off,
        save_area_start: save_start,
        flash_budget_bytes: save_start.saturating_sub(arc_off),
        arc2_total_bytes: arc.total_size(),
        arc2_checksum_ok: arc.checksum_ok(),
        sprite_count,
        has_lz4_sprites,
        language_count: sec2_arc.sections.len(),
        language_sizes,
        font_total_bytes,
        free_flash_before_saves,
        has_active_tbl12,
        stock_bl_max_duty,
        pram_main_mode,
        already_patched,
    })
}

/// Apply Paradise Eco patches cleanly to a stock 16 MiB Tamagotchi Paradise or MyLab ROM.
pub fn patch_rom(orig_rom: &[u8], opts: &PatchOptions) -> Result<(Vec<u8>, PatchReport)> {
    validate_sonix_rom(orig_rom)?;
    let mylab = is_mylab_rom(orig_rom);
    let arc_off = if mylab { MYLAB_MAIN_ARC2_OFFSET } else { ARC2_MAIN_OFFSET };
    let save_start = if mylab { MYLAB_SAVE_AREA_START } else { SAVE_AREA_START };
    let input_sha256 = sha256_hex(orig_rom);
    let mut opt = orig_rom.to_vec();
    let mut hooks_applied = Vec::new();

    if opts.fine_ui_eco && (!opts.power_core || opts.profile != PatchProfile::SafeMaxV3) {
        return Err(EcoError::BrickSafetyViolation("Fine UI requires the Safe-Max Power Engine.".into()));
    }
    if opts.needs_eco_menu_qol() && !opts.fine_ui_eco {
        return Err(EcoError::BrickSafetyViolation(
            "On-device QoL menus (Auto Sitter / Sleep-In Schedule / Alert Volume / Telemetry HUD / Travel Freeze) require Fine Controls & Native ECO Menu.".into(),
        ));
    }
    if mylab && opts.any_qol_enabled() {
        return Err(EcoError::BrickSafetyViolation(
            "Paradise QoL options apply only to Tamagotchi Paradise (Wave 1/2/3), not MyLab.".into(),
        ));
    }
    let want_xip = (opts.profile != PatchProfile::SpaceCompactor && opts.power_core)
        || (!mylab && opts.any_qol_enabled());

    let syms_opt = if want_xip {
        Some(resolve_symbols(orig_rom)?)
    } else {
        resolve_symbols(orig_rom).ok()
    };

    let mut xip_slack_added_bytes = 0usize;

    if want_xip {
        let syms = syms_opt.as_ref().expect("resolved above");
        let xip_base = syms.xip_file_start;
        let va2f = |va: u32| va_to_file_at(va, xip_base);

        let mut cur_va = syms.xip_slack_va;
        let slack_file_start = va2f(cur_va);
        let slack_file_end = va2f(syms.xip_slack_end_va);
        if orig_rom[slack_file_start..slack_file_end]
            .iter()
            .any(|&b| b != 0xFF)
        {
            return Err(EcoError::BrickSafetyViolation(
                "XIP slack region is not erased (0xFF); ROM may already be patched".into(),
            ));
        }

        let mut slack = Vec::with_capacity(6144);

        // 1. Minimal ASM helpers
        let fill_va = cur_va;
        let fill_bursts: u16 = if syms.fb_height >= 160 { 0x500 } else { 0x400 };
        let fill_code = build_fill_fb_helper(fill_bursts);
        slack.extend_from_slice(&fill_code);
        cur_va += fill_code.len() as u32;

        let tramp_l0_va = cur_va;
        let tramp_l0_code = build_layer0_trampoline(tramp_l0_va, fill_va, syms.fb_layer0_ret);
        slack.extend_from_slice(&tramp_l0_code);
        cur_va += tramp_l0_code.len() as u32;

        let dma_clr_va = if syms.dma_clear_entry.is_some() && syms.fn_fb_get_ptr != 0 {
            let v = cur_va;
            let code = build_dma_lcd_clear_helper(
                v,
                syms.fn_fb_zero_fill,
                syms.fn_fb_get_ptr,
                syms.fn_dma_start,
                syms.fn_dma_busy,
            );
            slack.extend_from_slice(&code);
            cur_va += code.len() as u32;
            Some(v)
        } else {
            None
        };

        // Optional Wave-1 non-recursive ADC trampoline (copies first 4 bytes of fn_adc_update + B.W +4)
        let w1_adc_tramp_va = if syms.pram_main_mode {
            let v = cur_va;
            let off = va2f(syms.fn_adc_update);
            // Copy 4-byte prologue (`push {r7, lr}; sub sp, #N` = two 16-bit instructions) + `b.w fn_adc_update+4`
            slack.extend_from_slice(&orig_rom[off..off + 4]);
            slack.extend_from_slice(&t32_b_w(v + 4, syms.fn_adc_update + 4));
            cur_va += 8;
            Some(v)
        } else {
            None
        };

        let idle_dim_tramp_va = cur_va;
        // Reserve 8 bytes for idle_dim_trampoline (filled once payload base VA is known)
        let idle_tramp_idx = slack.len();
        slack.extend_from_slice(&[0u8; 8]);
        cur_va += 8;

        let catchup_tramp_va = if !syms.is_mylab && opts.needs_catchup_hook() {
            let q = syms.qol.as_ref().expect("Paradise QoL symbols");
            let v = cur_va;
            let off = va2f(q.fn_catchup);
            slack.extend_from_slice(&orig_rom[off..off + 4]);
            slack.extend_from_slice(&t32_b_w(v + 4, q.fn_catchup + 4));
            cur_va += 8;
            Some(v)
        } else {
            None
        };

        // 4-byte align `eco_payload.bin`
        while (cur_va & 3) != 0 {
            slack.push(0xFF);
            cur_va += 1;
        }
        let payload_va = cur_va;

        let mut payload = ECO_PAYLOAD_BIN.to_vec();
        populate_eco_config(&mut payload, syms, opts, w1_adc_tramp_va, catchup_tramp_va)?;
        slack.extend_from_slice(&payload);

        // Fill idle_dim_trampoline now that `payload_va` is known
        let idle_tramp = build_idle_dim_trampoline(idle_dim_tramp_va, payload_va + OFF_V2_IDLE_DIM_HOOK);
        slack[idle_tramp_idx..idle_tramp_idx + 8].copy_from_slice(&idle_tramp);

        if slack_file_start + slack.len() > slack_file_end {
            return Err(EcoError::BrickSafetyViolation(format!(
                "Payload ({} B) exceeds safe XIP slack window ({} B)",
                slack.len(),
                slack_file_end - slack_file_start
            )));
        }
        xip_slack_added_bytes = slack.len();
        opt[slack_file_start..slack_file_start + slack.len()].copy_from_slice(&slack);

        // ---- Apply Power Core Hooks ----
        if opts.power_core {
            if !syms.pram_main_mode {
                // Wave 2, Wave 3 & MyLab: unified 32-strip partial blit + adaptive WFI in main()
                if let (Some(s), Some(e)) = (syms.main_sync_start, syms.main_sync_end) {
                    let mut h = Vec::with_capacity(6);
                    h.extend_from_slice(&t32_bl(s, payload_va + OFF_V2_DIRTY_SYNC_AND_BLIT));
                    h.extend_from_slice(&t16_b(s + 4, e));
                    write_patch_pad_nops(&mut opt, xip_base, s, e, &h)?;
                    hooks_applied.push("32-strip dirty-rect partial LCD blit + adaptive WFI".into());
                }
                // Guard direct FN_DMA_START callers
                write_patch_pad_nops(
                    &mut opt,
                    xip_base,
                    syms.fn_dma_start,
                    syms.fn_dma_start + 0x1A,
                    &t32_b_w(syms.fn_dma_start, payload_va + OFF_V2_DMA_START_GUARD),
                )?;
                hooks_applied.push("ST7735S full-window DMA guard".into());

                // Main-loop SAR ADC hardware power-gating
                if let Some(adc_c) = syms.main_adc_call {
                    let off = va2f(adc_c);
                    opt[off..off + 4]
                        .copy_from_slice(&t32_bl(adc_c, payload_va + OFF_V2_ADC_POWER_GATE_HOOK));
                    hooks_applied.push("True SAR ADC HW + AHBCLKEN bit 12 gating (93.3% OFF)".into());
                }
            } else {
                // Wave 1 PRAM-main mode: hook XIP entry points called by PRAM every frame!
                write_patch_pad_nops(
                    &mut opt,
                    xip_base,
                    syms.fn_dma_busy,
                    syms.fn_dma_busy + 8,
                    &t32_b_w(syms.fn_dma_busy, payload_va + OFF_V2_W1_DMA_BUSY_WFI),
                )?;
                write_patch_pad_nops(
                    &mut opt,
                    xip_base,
                    syms.fn_dma_start,
                    syms.fn_dma_start + 0x1A,
                    &t32_b_w(syms.fn_dma_start, payload_va + OFF_V2_W1_DMA_START_DIRTY),
                )?;
                let adc_off = va2f(syms.fn_adc_update);
                opt[adc_off..adc_off + 4]
                    .copy_from_slice(&t32_b_w(syms.fn_adc_update, payload_va + OFF_V2_ADC_POWER_GATE_HOOK));
                hooks_applied.push("Wave 1 XIP-entry DMA WFI + 32-strip + ADC/AHBCLKEN + 12 MHz IHRC idle".into());
            }

            // TE Loop-1 WFI (nop -> wfi; Loop-2 stays polling for tear-free rising edge)
            let te_off = va2f(syms.te_wait_loop1_nop);
            if opt[te_off..te_off + 2] == t16_nop() {
                opt[te_off..te_off + 2].copy_from_slice(&t16_wfi());
                hooks_applied.push("TE sync Loop-1 WFI".into());
            }

            // 1-DMA Boot / Wake LCD Clear
            if let (Some(entry), Some(clr_va)) = (syms.dma_clear_entry, dma_clr_va) {
                let off = va2f(entry);
                opt[off..off + 4].copy_from_slice(&t32_b_w(entry, clr_va));
                hooks_applied.push("1-DMA boot/wake LCD clear".into());
            }

            // 32-byte stmia.w FB Clear Acceleration
            write_patch_pad_nops(&mut opt, xip_base, syms.fb_clear_rgb, syms.fb_clear_rgb + 0x10, &t32_b_w(syms.fb_clear_rgb, fill_va))?;
            write_patch_pad_nops(&mut opt, xip_base, syms.fb_layer0, syms.fb_layer0 + 0x10, &t32_b_w(syms.fb_layer0, tramp_l0_va))?;
            write_patch_pad_nops(&mut opt, xip_base, syms.fb_layer1, syms.fb_layer1 + 0x12, &t32_b_w(syms.fb_layer1, fill_va))?;
            hooks_applied.push("32-byte stmia.w framebuffer clear burst".into());

            // Debug UART0 Shutdown (reclaims 256 B scratch RAM; UART1 top-prong 100% untouched!)
            for &(va, _) in &syms.uart0_bx_lr_sites {
                let off = va2f(va);
                opt[off..off + 2].copy_from_slice(&t16_bx_lr());
            }
            for &(va, _) in &syms.uart0_printf_sites {
                let off = va2f(va);
                opt[off..off + 2].copy_from_slice(&t16_bx_lr());
                opt[off + 2..off + 4].copy_from_slice(&t16_nop());
            }
            {
                let off = va2f(syms.boot_printf_va);
                opt[off..off + 2].copy_from_slice(&t16_movs_imm(0, 0));
                opt[off + 2..off + 4].copy_from_slice(&t16_bx_lr());
            }
            hooks_applied.push("Debug UART0 shutdown (UART1 intact)".into());

            // Ultra-Fast 1 kHz SysTick XIP Callbacks (single-LDR P2.0/P2.1 dial + MUTE CT32B7 stop)
            {
                if syms.dial_systick_va != 0 {
                    let off = va2f(syms.dial_systick_va);
                    opt[off..off + 4].copy_from_slice(&t32_b_w(
                        syms.dial_systick_va,
                        payload_va + OFF_V2_DIAL_SYSTICK_HOOK,
                    ));
                }
                write_patch_pad_nops(
                    &mut opt,
                    xip_base,
                    syms.audio_systick_va,
                    syms.audio_systick_va + 6,
                    &t32_b_w(syms.audio_systick_va, payload_va + OFF_V2_AUDIO_SYSTICK_HOOK),
                )?;
                hooks_applied.push(if syms.dial_systick_va != 0 {
                    "Fast 1 kHz SysTick dial + MUTE CT32B7 stop".into()
                } else {
                    "Fast 1 kHz SysTick MUTE CT32B7 stop".into()
                });
            }

            // Dynamic Auto-Dim + ST7735S IDMON 0x39 + Faster <1 uA DPD Tail (Wave 2/3 & MyLab)
            if let Some(epi_va) = syms.idle_epilogue_va.filter(|_| opts.profile != PatchProfile::StockVisuals) {
                let off = va2f(epi_va);
                opt[off..off + 4].copy_from_slice(&t32_b_w(epi_va, idle_dim_tramp_va));
                hooks_applied.push("Dynamic auto-dim + ST7735S IDMON 0x39 + SRAM 12 MHz IHRC idle".into());
            }
            if let Some(to_va) = syms.idle_timeouts_va.filter(|_| opts.profile != PatchProfile::StockVisuals) {
                write_patch_pad_nops(
                    &mut opt,
                    xip_base,
                    to_va,
                    to_va + 10,
                    &t32_bl(to_va, payload_va + OFF_V2_APPLY_IDLE_TIMEOUTS),
                )?;
                hooks_applied.push("FPS-aware dynamic idle & DPD timeouts".into());
            }
        }

        // ---- Apply 16-Step Brightness, 11-Step Sound & Native 5-Row ECO Menu ----
        if opts.fine_ui_eco {
            // 16-step brightness driver + preserve 4-bit preset in FN_BL_ON
            let bl_off = va2f(syms.fn_bl_set);
            opt[bl_off..bl_off + 4]
                .copy_from_slice(&t32_b_w(syms.fn_bl_set, payload_va + OFF_V2_BL_SET));
            let ubfx_off = va2f(syms.fn_bl_on_ubfx);
            opt[ubfx_off..ubfx_off + 4].copy_from_slice(&[0xC0, 0xF3, 0x43, 0x00]); // ubfx #1, #4
            if let Some((s, e)) = syms.boot_contrast_site {
                let mut code = Vec::with_capacity(8);
                code.extend_from_slice(&t32_bl(s, payload_va + OFF_V2_BOOT_APPLY_CONTRAST));
                if syms.boot_contrast_sound_combined {
                    code.extend_from_slice(&t32_bl(s + 4, payload_va + OFF_V2_BOOT_APPLY_SOUND));
                }
                write_patch_pad_nops(&mut opt, xip_base, s, e, &code)?;
            }
            for &(s, e, comb) in &syms.extra_boot_contrast_sites {
                let mut code = Vec::with_capacity(8);
                code.extend_from_slice(&t32_bl(s, payload_va + OFF_V2_BOOT_APPLY_CONTRAST));
                if comb {
                    code.extend_from_slice(&t32_bl(s + 4, payload_va + OFF_V2_BOOT_APPLY_SOUND));
                }
                write_patch_pad_nops(&mut opt, xip_base, s, e, &code)?;
            }
            for &m3_va in &syms.setup_bl_mov3_sites {
                let off = va2f(m3_va);
                opt[off..off + 2].copy_from_slice(&t16_movs_imm(0, 9)); // mid-duty
            }

            // 11-step volume driver
            let aud_off = va2f(syms.fn_audio_set);
            opt[aud_off..aud_off + 4]
                .copy_from_slice(&t32_b_w(syms.fn_audio_set, payload_va + OFF_V2_AUDIO_SET));
            if let Some((s, e)) = syms.boot_sound_site {
                write_patch_pad_nops(&mut opt, xip_base, s, e, &t32_bl(s, payload_va + OFF_V2_BOOT_APPLY_SOUND))?;
            }
            for &(s, e) in &syms.extra_boot_sound_sites {
                write_patch_pad_nops(&mut opt, xip_base, s, e, &t32_bl(s, payload_va + OFF_V2_BOOT_APPLY_SOUND))?;
            }

            // Brightness UI (16 steps)
            {
                let (s, e) = syms.bl_ui_init_patch;
                let mut code = Vec::with_capacity(8);
                code.extend_from_slice(&t32_bl(s, payload_va + OFF_V2_BRIGHTNESS_INIT_HOOK));
                code.extend_from_slice(&t16_movs_imm(0, 0));
                code.extend_from_slice(&t16_movs_imm(1, 0));
                write_patch_pad_nops(&mut opt, xip_base, s, e, &code)?;

                let (us, ue) = syms.bl_ui_update_patch;
                let uoff = va2f(us);
                opt[uoff..uoff + 4]
                    .copy_from_slice(&t32_bl(us, payload_va + OFF_V2_BRIGHTNESS_UPDATE_HOOK));
                opt[uoff + 4..uoff + 6].copy_from_slice(&t16_b(us + 4, ue));

                let doff = va2f(syms.bl_ui_draw);
                opt[doff..doff + 4]
                    .copy_from_slice(&t32_b_w(syms.bl_ui_draw, payload_va + OFF_V2_BRIGHTNESS_DRAW_HOOK));
            }

            // Sound UI (11 steps)
            {
                let (s, e) = syms.snd_ui_init_patch;
                let mut code = Vec::with_capacity(8);
                code.extend_from_slice(&t32_bl(s, payload_va + OFF_V2_SOUND_INIT_HOOK));
                code.extend_from_slice(&t16_movs_imm(0, 0));
                code.extend_from_slice(&t16_movs_imm(1, 0));
                write_patch_pad_nops(&mut opt, xip_base, s, e, &code)?;

                let (us, ue) = syms.snd_ui_update_patch;
                let uoff = va2f(us);
                opt[uoff..uoff + 4]
                    .copy_from_slice(&t32_bl(us, payload_va + OFF_V2_SOUND_UPDATE_HOOK));
                opt[uoff + 4..uoff + 6].copy_from_slice(&t16_b(us + 4, ue));

                let doff = va2f(syms.snd_ui_draw);
                opt[doff..doff + 4]
                    .copy_from_slice(&t32_b_w(syms.snd_ui_draw, payload_va + OFF_V2_SOUND_DRAW_HOOK));
            }

            // Native ECO item in SETTINGS (4th on Paradise, 5th on MyLab) + 5-row ECO menu
            {
                let menu_tbl_va = payload_va
                    + if syms.is_mylab {
                        OFF_SETTINGS_MENU_TABLE_MYLAB
                    } else {
                        OFF_SETTINGS_MENU_TABLE
                    };
                let toff = va2f(syms.set_menu_tbl_va);
                opt[toff..toff + 4].copy_from_slice(&t32_movw(1, (menu_tbl_va & 0xFFFF) as u16));
                opt[toff + 4..toff + 8].copy_from_slice(&t32_movt(1, (menu_tbl_va >> 16) as u16));
                let coff = va2f(syms.set_menu_cnt_va);
                opt[coff..coff + 2].copy_from_slice(&t16_movs_imm(1, if syms.is_mylab { 5 } else { 4 }));

                if let Some(ref2_va) = syms.set_menu_tbl_ref2_va {
                    let r2off = va2f(ref2_va);
                    opt[r2off..r2off + 4].copy_from_slice(&t32_movw(1, (menu_tbl_va & 0xFFFF) as u16));
                    opt[r2off + 4..r2off + 8].copy_from_slice(&t32_movt(1, (menu_tbl_va >> 16) as u16));
                }
                if let Some(cnt2_va) = syms.set_menu_cnt_ref2_va {
                    let c2off = va2f(cnt2_va);
                    opt[c2off..c2off + 2].copy_from_slice(&[0x04, 0x28]); // cmp r0, #4
                }

                let (ss, se, sbr) = syms.set_item_sel_patch;
                if syms.is_mylab {
                    // MyLab: bl select_hook; cbz r0, +0 (fall through to stock fade+0x7FE0); b skip_exit
                    let mut sc = Vec::with_capacity(8);
                    sc.extend_from_slice(&t32_bl(ss, payload_va + OFF_V2_SETTINGS_SELECT_HOOK));
                    sc.extend_from_slice(&[0x00, 0xB1]); // cbz r0, ss+8 (skips 2-byte B below)
                    sc.extend_from_slice(&t16_b(ss + 6, sbr));
                    write_patch_pad_nops(&mut opt, xip_base, ss, se, &sc)?;
                } else {
                    let mut sc = Vec::with_capacity(6);
                    sc.extend_from_slice(&t32_bl(ss, payload_va + OFF_V2_SETTINGS_SELECT_HOOK));
                    sc.extend_from_slice(&t16_b(ss + 4, sbr));
                    write_patch_pad_nops(&mut opt, xip_base, ss, se, &sc)?;
                }

                let (ts, te, tbr) = syms.set_switch_tail_patch;
                let mut tc = Vec::with_capacity(6);
                tc.extend_from_slice(&t32_bl(ts, payload_va + OFF_V2_SETTINGS_SWITCH_TAIL));
                tc.extend_from_slice(&t16_b(ts + 4, tbr));
                write_patch_pad_nops(&mut opt, xip_base, ts, te, &tc)?;

                let doff = va2f(syms.set_ui_draw);
                opt[doff..doff + 4].copy_from_slice(&t32_b_w(
                    syms.set_ui_draw,
                    payload_va + OFF_V2_SETTINGS_DRAW_HOOK,
                ));

                if !syms.is_mylab && syms.render_page_str_bl != 0 {
                    let rpoff = va2f(syms.render_page_str_bl);
                    opt[rpoff..rpoff + 4].copy_from_slice(&t32_bl(
                        syms.render_page_str_bl,
                        payload_va + OFF_V2_OEM_MENU_STR_HOOK,
                    ));
                }
            }

            hooks_applied.push("16-step Brightness, 11-step Sound & 5-row native ECO UI".into());
        }

        // ---- Apply Paradise Quality-of-Life (QoL) Hooks ----
        if !syms.is_mylab && opts.any_qol_enabled() {
            let q = syms.qol.as_ref().expect("Paradise QoL symbols");
            if opts.qol_wake_shift {
                let toff = va2f(q.fn_tod);
                opt[toff..toff + 4].copy_from_slice(&t32_b_w(
                    q.fn_tod,
                    payload_va + OFF_V2_QOL_TIME_BUCKET_HOOK,
                ));
                for ep_bl in [q.sitter_now_epoch_bl_1, q.sitter_now_epoch_bl_2] {
                    let eoff = va2f(ep_bl);
                    opt[eoff..eoff + 4].copy_from_slice(&t32_bl(
                        ep_bl,
                        payload_va + OFF_V2_QOL_SITTER_NOW_EPOCH_HOOK,
                    ));
                }
                hooks_applied.push("Sleep-In Schedule menu in ECO settings (STOCK / +1H..+4H)".into());
            }
            if opts.qol_sitter_day_pass {
                let goff = va2f(q.sitter_gp_chk_bl);
                opt[goff..goff + 4].copy_from_slice(&t32_bl(
                    q.sitter_gp_chk_bl,
                    payload_va + OFF_V2_QOL_SITTER_GP_CHECK_HOOK,
                ));
                let soff = va2f(q.sitter_spend_bl);
                opt[soff..soff + 4].copy_from_slice(&t32_bl(
                    q.sitter_spend_bl,
                    payload_va + OFF_V2_QOL_SITTER_SPEND_HOOK,
                ));
                hooks_applied.push("Sitter Day Pass (300 GP/day cap across re-bookings)".into());
            }
            if opts.needs_catchup_hook() {
                let coff = va2f(q.fn_catchup);
                opt[coff..coff + 4].copy_from_slice(&t32_b_w(
                    q.fn_catchup,
                    payload_va + OFF_V2_QOL_CATCHUP_ENTRY_HOOK,
                ));
            }
            if opts.qol_wake_catchup_fix || opts.qol_auto_sitter || opts.qol_wake_shift {
                if opts.qol_wake_catchup_fix || opts.qol_auto_sitter {
                    let doff = va2f(q.defer_wake_done_bl);
                    opt[doff..doff + 4].copy_from_slice(&t32_bl(
                        q.defer_wake_done_bl,
                        payload_va + OFF_V2_QOL_DEFER_WAKE_DONE_HOOK,
                    ));
                }
                for tbl in [q.tick_bl_1, q.tick_bl_2] {
                    let toff = va2f(tbl);
                    opt[toff..toff + 4].copy_from_slice(&t32_bl(tbl, payload_va + OFF_V2_QOL_TICK_HOOK));
                }
                if opts.qol_wake_catchup_fix {
                    hooks_applied.push("Fix Bandai EM_REQ_WAKE retroactive 06:00 catch-up bug".into());
                }
                if opts.qol_auto_sitter {
                    hooks_applied.push("Auto-Sitter menu in ECO settings (OFF / 300G / FREE)".into());
                }
            }
            if opts.qol_no_sitter_penalty {
                let poff = va2f(q.sitter_penalty_bl);
                opt[poff..poff + 2].copy_from_slice(&t16_nop());
                opt[poff + 2..poff + 4].copy_from_slice(&t16_nop());
                hooks_applied.push("No 7 PM Sitter -5 happiness penalty".into());
            }
            if opts.qol_alert_volume {
                for &sva in &q.alert_sfx_sites {
                    let soff = va2f(sva);
                    opt[soff..soff + 4].copy_from_slice(&t32_bl(
                        sva,
                        payload_va + OFF_V2_QOL_ALERT_SFX_HOOK,
                    ));
                }
                hooks_applied.push("Care-Call Alert Volume menu in ECO settings (11 steps: OFF, 10%..100%, matching regular Sound)".into());
            }
            if opts.qol_telemetry_hud {
                hooks_applied.push("Stock-styled Battery %, Voltage, Care Miss & Fuel in ECO menu".into());
            }
            if opts.qol_travel_freeze {
                hooks_applied.push("Travel Freeze pause toggle in ECO menu".into());
            }
        }
    }

    // ---- ARC2 Compaction + Selective 1-9 Language & Font Pruning ----
    let orig_arc = parse_arc2(&orig_rom[..save_start], arc_off)?;
    if !orig_arc.checksum_ok() || orig_arc.sections.len() < 3 {
        return Err(EcoError::InvalidArc2 { offset: arc_off, reason: "Invalid resource archive checksum or section count".into() });
    }
    let orig_sec0 = &orig_arc.sections[0].data;
    let orig_sec1 = &orig_arc.sections[1].data;
    let orig_sec2 = &orig_arc.sections[2].data;

    let (new_sec0, sec0_bytes_saved) = if opts.compact_arc2 {
        strip_dead_sec0_tables(orig_sec0)?
    } else {
        (orig_sec0.clone(), 0)
    };

    let (new_sec2, font_keep_sets, loc_stats) = build_pruned_locale(
        &new_sec0,
        orig_sec2,
        &opts.keep_languages,
        opts.prune_dead_glyphs,
    )?;

    let (new_sec1, sec1_stats) = compact_sec1(
        orig_sec0,
        orig_sec1,
        opts.compact_arc2,
        opts.wave3_lz4_all_sprites,
        &font_keep_sets,
    )?;

    if sec1_stats.lz4_bytes_saved > 0 {
        hooks_applied.push(format!(
            "Wave-3 native 0x08 LZ4 sprite compaction (+{} KB; eye lengths preserved)",
            (sec1_stats.lz4_bytes_saved + 512) / 1024
        ));
    }

    // Preserve any extra ARC2 sections verbatim (e.g. MyLab's 21 nested DLC packs sec[3..23])!
    let mut rebuilt_secs: Vec<(u32, &[u8])> = Vec::with_capacity(orig_arc.sections.len());
    rebuilt_secs.push((orig_arc.sections[0].sec_id, &new_sec0));
    rebuilt_secs.push((orig_arc.sections[1].sec_id, &new_sec1));
    rebuilt_secs.push((orig_arc.sections[2].sec_id, &new_sec2));
    for extra in orig_arc.sections.iter().skip(3) {
        rebuilt_secs.push((extra.sec_id, &extra.data));
    }
    let new_arc_bytes = build_arc2(&rebuilt_secs);

    let orig_arc_end = arc_off + orig_arc.total_size();
    let new_arc_end = arc_off + new_arc_bytes.len();
    if new_arc_end > save_start {
        return Err(EcoError::BrickSafetyViolation(format!(
            "ARC2 end 0x{new_arc_end:x} exceeds save boundary 0x{save_start:x}"
        )));
    }
    opt[arc_off..new_arc_end].copy_from_slice(&new_arc_bytes);
    if new_arc_end < orig_arc_end {
        opt[new_arc_end..orig_arc_end].fill(0xFF);
    }

    if mylab {
        hooks_applied.push(format!(
            "MyLab 24-section lossless ARC2 compaction + {} language(s) kept (21 DLC packs preserved verbatim; Stage-1 Bootloader, SD Loader & Saves untouched)",
            loc_stats.kept_languages.len()
        ));
    }

    // Re-parse written ARC2 to verify byte-sum checksum!
    let verified_arc = parse_arc2(&opt, arc_off)?;
    let safety_audit = if mylab {
        let bl_lut_untouched = match syms_opt.as_ref() {
            Some(s) => {
                let off = va_to_file_at(s.stock_bl_lut_va, MYLAB_XIP_FILE_START);
                orig_rom[off..off + 16] == opt[off..off + 16]
            }
            None => true,
        };
        let audit = SafetyAudit {
            // Entire Stage-1 Bootloader + Stage-1 Boot ARC2 (0x000000..0x111000) 100% untouched!
            boot_header_untouched: orig_rom[0..MYLAB_XIP_FILE_START] == opt[0..MYLAB_XIP_FILE_START],
            // Secondary 4 KB XIP block (0x198000..0x199000) 100% untouched!
            encrypted_pram_untouched: orig_rom[0x198000..0x199000] == opt[0x198000..0x199000],
            // Entire 60 KB SD Loader / .tamastate module (0x1AE000..0x1BD000) 100% untouched!
            dpd_header_untouched: orig_rom[0x1AE000..0x1BD000] == opt[0x1AE000..0x1BD000],
            // Entire Save Area (0xCA0000..16 MiB) 100% untouched!
            save_area_untouched: orig_rom[MYLAB_SAVE_AREA_START..] == opt[MYLAB_SAVE_AREA_START..],
            stock_bl_lut_untouched: bl_lut_untouched,
            arc2_checksum_valid: verified_arc.checksum_ok(),
            arc2_fits_before_saves: arc_off + verified_arc.total_size() <= MYLAB_SAVE_AREA_START,
        };
        if !audit.all_passed() {
            return Err(EcoError::BrickSafetyViolation(format!(
                "MyLab safety audit failed: {:?}",
                audit
            )));
        }
        audit
    } else {
        verify_zero_brick_invariants(
            orig_rom,
            &opt,
            syms_opt.as_ref().map(|s| s.stock_bl_lut_va),
            verified_arc.total_size(),
            verified_arc.checksum_ok(),
        )?
    };

    let wave = if mylab {
        Wave::MyLab
    } else {
        syms_opt.as_ref().map(|s| s.wave).unwrap_or(Wave::Unknown)
    };
    let edition = if mylab {
        "Tamagotchi MyLab (128x160 Companion)".to_string()
    } else {
        detect_edition(orig_rom, sec1_stats.sprite_count, wave)
    };
    let arc_saved = (orig_arc.total_size() as isize) - (verified_arc.total_size() as isize);
    let total_space_saved_bytes = arc_saved - (xip_slack_added_bytes as isize);

    let report = PatchReport {
        edition,
        wave,
        wave_label: wave.label().to_string(),
        input_sha256,
        output_sha256: sha256_hex(&opt),
        profile: opts.profile,
        xip_slack_added_bytes,
        orig_arc2_bytes: orig_arc.total_size(),
        new_arc2_bytes: verified_arc.total_size(),
        sec0_bytes_saved,
        sec1_rle_bytes_saved: sec1_stats.rle_bytes_saved,
        sec1_lz4_bytes_saved: sec1_stats.lz4_bytes_saved,
        sec1_dedup_bytes_saved: sec1_stats.dedup_bytes_saved,
        sec1_font_bytes_saved: sec1_stats.font_pruned_bytes,
        sec2_lang_bytes_saved: loc_stats.sec2_bytes_saved,
        total_space_saved_bytes,
        free_flash_before_saves: save_start.saturating_sub(new_arc_end),
        kept_languages: loc_stats.kept_languages,
        dropped_languages: loc_stats.dropped_languages,
        primary_fallback_lang: loc_stats.primary_fallback,
        hooks_applied,
        safety_audit,
    };

    Ok((opt, report))
}
