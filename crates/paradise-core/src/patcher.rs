use serde::{Deserialize, Serialize};

use crate::arc2::{
    build_arc2, compact_sec1_with_policy, parse_arc2, parse_sec0_subtables, strip_dead_sec0_tables, wr_u16,
    wr_u32, LossySpritePreset,
};
use crate::locale::{build_pruned_locale, parse_font_tables, ALL_LANG_CODES};
use crate::pico8::{build_p8_bank, compile_p8_cart, parse_p8_cart};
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
const OFF_FN_IS_EV_REQUESTED: usize = 0x338;
const OFF_FN_IS_EV_PENDING: usize = 0x33C;
const OFF_FN_LZ4_DECOMPRESS: usize = 0x340;
const OFF_APPS_FLAGS: usize = 0x344;
const OFF_TOTP_PIN_HASH: usize = 0x348;
const OFF_TOTP_UTC_OFF: usize = 0x34C;
const OFF_SETTINGS_MENU_TABLE_EXT: u32 = 0x3F8;
const OFF_FN_STR_LOOKUP_LANG: usize = 0x434;
const OFF_FN_FLASH_READ: usize = 0x438;
const OFF_FN_FLASH_ERASE: usize = 0x43C;
const OFF_FN_FLASH_WRITE: usize = 0x440;
const OFF_P8_BANK_VA: usize = 0x444;
const OFF_ANKI_BANK_VA: usize = 0x460;
const OFF_MEDIA_BANK_VA: usize = 0x464;
const OFF_REG_LZ4_STAGE_BUF: usize = 0x448;
const OFF_TOTP_VAULT_FLASH_ADDR: usize = 0x44C;
const OFF_TOTP_PIN_ENABLED: usize = 0x450;

const TOTP_VAULT_FLASH_ADDR: usize = 0x00D20000;

const OFF_V2_DMA_START_GUARD: u32 = 1260;
const OFF_V2_DIRTY_SYNC_AND_BLIT: u32 = 1340;
const OFF_V2_W1_DMA_BUSY_WFI: u32 = 2536;
const OFF_V2_W1_DMA_START_DIRTY: u32 = 2554;
const OFF_V2_IDLE_DIM_HOOK: u32 = 2674;
const OFF_V2_ADC_POWER_GATE_HOOK: u32 = 3312;
const OFF_V2_DIAL_SYSTICK_HOOK: u32 = 3578;
const OFF_V2_AUDIO_SYSTICK_HOOK: u32 = 3666;
const OFF_V2_BL_SET: u32 = 3812;
const OFF_V2_BOOT_APPLY_CONTRAST: u32 = 3910;
const OFF_V2_AUDIO_SET: u32 = 3928;
const OFF_V2_BOOT_APPLY_SOUND: u32 = 3984;
const OFF_V2_APPLY_IDLE_TIMEOUTS: u32 = 4144;
const OFF_V2_BRIGHTNESS_INIT_HOOK: u32 = 4310;
const OFF_V2_BRIGHTNESS_UPDATE_HOOK: u32 = 4352;
const OFF_V2_BRIGHTNESS_DRAW_HOOK: u32 = 4584;
const OFF_V2_SITTER_BUTTONS: u32 = 60746;
const OFF_V2_SETTINGS_BACK: u32 = 60908;
const OFF_V2_NIGHT_MENU: u32 = 60612;
const OFF_V2_SOUND_INIT_HOOK: u32 = 5048;
const OFF_V2_SOUND_UPDATE_HOOK: u32 = 5112;
const OFF_V2_SOUND_DRAW_HOOK: u32 = 5388;
const OFF_V2_QOL_TIME_BUCKET_HOOK: u32 = 5738;
const OFF_V2_QOL_SITTER_NOW_EPOCH_HOOK: u32 = 5866;
const OFF_V2_QOL_SITTER_GP_CHECK_HOOK: u32 = 5906;
const OFF_V2_QOL_SITTER_SPEND_HOOK: u32 = 6024;
const OFF_V2_QOL_ALERT_SFX_HOOK: u32 = 6120;
const OFF_V2_QOL_DEFER_WAKE_DONE_HOOK: u32 = 6172;
const OFF_V2_QOL_TICK_HOOK: u32 = 6276;
const OFF_V2_QOL_ROLLOVER_HOOK: u32 = 6872;
const OFF_V2_QOL_CATCHUP_ENTRY_HOOK: u32 = 6910;
const OFF_V2_STR_LOOKUP_LANG_HOOK: u32 = 7880;
const OFF_V2_OEM_MENU_STR_HOOK: u32 = 8304;
const OFF_V2_SETTINGS_SELECT_HOOK: u32 = 9478;
const OFF_V2_LZ4_OR_DEFLATE_DISPATCH: u32 = 9708;
const OFF_V2_SETTINGS_SWITCH_TAIL: u32 = 18004;
const OFF_V2_SETTINGS_DRAW_HOOK: u32 = 36040;

const APP_F_DEFLATE_CODEC: u32 = 1 << 0;
const APP_F_TOTP_VAULT: u32 = 1 << 1;
const APP_F_PICO8: u32 = 1 << 2;
const APP_F_MINER: u32 = 1 << 3;
const APP_F_BATTLAB: u32 = 1 << 4;
const APP_F_CHIRP: u32 = 1 << 5;
const APP_F_FOCUS: u32 = 1 << 6;
const APP_F_THERMO: u32 = 1 << 7;
const APP_F_ANKI: u32 = 1 << 8;
const APP_F_SCREEN: u32 = 1 << 9;
const APP_F_DOCKS: u32 = 1 << 10;
const APP_F_ARCADE: u32 = 1 << 11;
const APP_F_MEDIA: u32 = 1 << 12;
const APP_F_KNOB: u32 = 1 << 13;
const APP_F_BEAT: u32 = 1 << 14;
const APP_F_MORSE: u32 = 1 << 15;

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
pub struct TotpAccountInput {
    pub label: String,
    pub base32_secret: String,
}

fn default_totp_pin() -> String { "0000".into() }
fn default_totp_utc_off() -> i8 { -8 }

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PatchOptions {
    pub profile: PatchProfile,
    pub power_core: bool,
    pub fine_ui_eco: bool,
    pub compact_arc2: bool,
    #[serde(default)]
    pub wave3_lz4_all_sprites: bool,
    #[serde(default)]
    pub deflate_sprites: bool,
    #[serde(default)]
    pub deflate_static_only: bool,
    #[serde(default)]
    pub lossy_preset: LossySpritePreset,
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
    #[serde(default)]
    pub app_totp_vault: bool,
    #[serde(default)]
    pub app_pico8: bool,
    #[serde(default)]
    pub app_miner: bool,
    #[serde(default)]
    pub app_focus: bool,
    #[serde(default)]
    pub app_battlab: bool,
    #[serde(default)]
    pub app_chirp: bool,
    #[serde(default)]
    pub app_thermo: bool,
    #[serde(default)]
    pub app_anki: bool,
    #[serde(default)]
    pub app_screen: bool,
    #[serde(default)]
    pub app_docks: bool,
    #[serde(default)]
    pub app_arcade: bool,
    #[serde(default)]
    pub app_media: bool,
    #[serde(default)]
    pub app_knob: bool,
    #[serde(default)]
    pub app_beat: bool,
    #[serde(default)]
    pub app_morse: bool,
    #[serde(default)]
    pub anki_bank_bytes: Option<Vec<u8>>,
    #[serde(default)]
    pub media_bank_bytes: Option<Vec<u8>>,
    #[serde(default)]
    pub totp_pin_enabled: bool,
    #[serde(default = "default_totp_pin")]
    pub totp_pin: String,
    #[serde(default = "default_totp_utc_off")]
    pub totp_utc_off: i8,
    #[serde(default)]
    pub totp_accounts: Vec<TotpAccountInput>,
    #[serde(default)]
    pub p8_cart_blobs: Vec<(String, Vec<u8>)>,
    /// Dial left/right, A, B, click, A+B and dial hold in frames.
    #[serde(default)]
    pub p8_controls: Vec<[u8; 7]>,
}

impl PatchOptions {
    fn has_suite(&self) -> bool {
        self.app_miner || self.app_focus || self.app_battlab || self.app_chirp || self.app_thermo
            || self.app_anki || self.app_screen || self.app_docks || self.app_arcade
            || self.app_media || self.app_knob || self.app_beat || self.app_morse
    }

    fn has_programs(&self) -> bool {
        self.app_totp_vault || self.app_pico8 || self.has_suite()
    }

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
            || self.qol_wake_shift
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
            deflate_sprites: false,
            deflate_static_only: false,
            lossy_preset: LossySpritePreset::Off,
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
            app_totp_vault: false,
            app_pico8: false,
            app_miner: false,
            app_focus: false,
            app_battlab: false,
            app_chirp: false,
            app_thermo: false,
            app_anki: false,
            app_screen: false,
            app_docks: false,
            app_arcade: false,
            app_media: false,
            app_knob: false,
            app_beat: false,
            app_morse: false,
            anki_bank_bytes: None,
            media_bank_bytes: None,
            totp_pin_enabled: false,
            totp_pin: "0000".into(),
            totp_utc_off: -8,
            totp_accounts: Vec::new(),
            p8_cart_blobs: Vec::new(),
            p8_controls: Vec::new(),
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
    pub sec1_bitdrop_bytes_saved: usize,
    pub sec1_lossy_bytes_saved: usize,
    pub sec2_lang_bytes_saved: usize,
    pub total_space_saved_bytes: isize,
    pub free_flash_before_saves: usize,
    pub kept_languages: Vec<String>,
    pub dropped_languages: Vec<String>,
    pub primary_fallback_lang: String,
    pub hooks_applied: Vec<String>,
    pub warnings: Vec<String>,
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
        // AND populate 5-row extended table (adding 5th PROGRAMS row = 0x80FF)
        for r in 0..3 {
            for c in 0..6 {
                wr_u16(
                    payload,
                    OFF_SETTINGS_MENU_TABLE as usize + (r * 6 + c) * 2,
                    syms.stock_settings_rows[r][c],
                );
                wr_u16(
                    payload,
                    OFF_SETTINGS_MENU_TABLE_EXT as usize + (r * 6 + c) * 2,
                    syms.stock_settings_rows[r][c],
                );
            }
        }
        let eco_row: [u16; 6] = [49, 0, 0, 0, 0, 0];
        let prog_row: [u16; 6] = [0x80FF, 0, 0, 0, 0, 0];
        for c in 0..6 {
            wr_u16(
                payload,
                OFF_SETTINGS_MENU_TABLE as usize + (3 * 6 + c) * 2,
                eco_row[c],
            );
            wr_u16(
                payload,
                OFF_SETTINGS_MENU_TABLE_EXT as usize + (3 * 6 + c) * 2,
                eco_row[c],
            );
            wr_u16(
                payload,
                OFF_SETTINGS_MENU_TABLE_EXT as usize + (4 * 6 + c) * 2,
                prog_row[c],
            );
        }
    }

    if !syms.is_mylab && (opts.any_qol_enabled() || opts.has_programs())
    {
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
        wr_u32(payload, OFF_FN_IS_EV_REQUESTED, thumb(q.fn_is_ev_requested));
        wr_u32(payload, OFF_FN_IS_EV_PENDING, thumb(q.fn_is_ev_pending));
    }
    let mut apps_flags = 0u32;
    if opts.deflate_sprites && syms.fn_lz4_decompress != 0 && syms.lz4_call_plain_va != 0 && syms.lz4_call_xor_va != 0 {
        wr_u32(payload, OFF_FN_LZ4_DECOMPRESS, syms.fn_lz4_decompress);
        apps_flags |= APP_F_DEFLATE_CODEC;
    }
    if !syms.is_mylab && opts.fine_ui_eco {
        if opts.app_totp_vault { apps_flags |= APP_F_TOTP_VAULT; }
        if opts.app_pico8 { apps_flags |= APP_F_PICO8; }
        if opts.app_miner { apps_flags |= APP_F_MINER; }
        if opts.app_battlab { apps_flags |= APP_F_BATTLAB; }
        if opts.app_chirp { apps_flags |= APP_F_CHIRP; }
        if opts.app_focus { apps_flags |= APP_F_FOCUS; }
        if opts.app_thermo { apps_flags |= APP_F_THERMO; }
        if opts.app_anki { apps_flags |= APP_F_ANKI; }
        if opts.app_screen { apps_flags |= APP_F_SCREEN; }
        if opts.app_docks { apps_flags |= APP_F_DOCKS; }
        if opts.app_arcade { apps_flags |= APP_F_ARCADE; }
        if opts.app_media { apps_flags |= APP_F_MEDIA; }
        if opts.app_knob { apps_flags |= APP_F_KNOB; }
        if opts.app_beat { apps_flags |= APP_F_BEAT; }
        if opts.app_morse { apps_flags |= APP_F_MORSE; }
    }
    wr_u32(payload, OFF_APPS_FLAGS, apps_flags);
    if !syms.is_mylab && opts.fine_ui_eco {
        wr_u32(payload, OFF_FN_MENU_CREATE, thumb(syms.fn_menu_create));
        wr_u32(payload, OFF_FN_MENU_SET_CURSOR, thumb(syms.fn_menu_set_cursor));
        wr_u32(payload, OFF_FN_MENU_POLL, thumb(syms.fn_menu_poll));
        wr_u32(payload, OFF_FN_MENU_IS_OK, thumb(syms.fn_menu_is_ok));
        wr_u32(payload, OFF_FN_STR_LOOKUP, thumb(syms.fn_str_lookup));
        wr_u32(payload, OFF_FN_MALLOC, thumb(syms.fn_malloc));
        wr_u32(payload, OFF_FN_FREE, thumb(syms.fn_free));
        if syms.fn_str_lookup_lang != 0 {
            wr_u32(payload, OFF_FN_STR_LOOKUP_LANG, thumb(syms.fn_str_lookup_lang));
        }
        if syms.fn_flash_read != 0 {
            wr_u32(payload, OFF_FN_FLASH_READ, thumb(syms.fn_flash_read));
        }
        if syms.fn_flash_erase != 0 {
            wr_u32(payload, OFF_FN_FLASH_ERASE, thumb(syms.fn_flash_erase));
        }
        if syms.fn_flash_write != 0 {
            wr_u32(payload, OFF_FN_FLASH_WRITE, thumb(syms.fn_flash_write));
        }
        wr_u32(payload, OFF_REG_LZ4_STAGE_BUF, syms.reg_lz4_stage_buf);
        wr_u32(payload, OFF_TOTP_VAULT_FLASH_ADDR, TOTP_VAULT_FLASH_ADDR as u32);
        payload[OFF_TOTP_PIN_ENABLED] = if opts.totp_pin_enabled { 1 } else { 0 };
        payload[OFF_TOTP_UTC_OFF] = opts.totp_utc_off as u8;
        let pin_bytes = parse_pin4(&opts.totp_pin);
        let chk = sha1_pin_kdf(&pin_bytes, b'C');
        payload[OFF_TOTP_PIN_HASH..OFF_TOTP_PIN_HASH + 4].copy_from_slice(&chk[..4]);
    }
    Ok(())
}

fn parse_pin4(s: &str) -> [u8; 4] {
    let mut p = [0u8; 4];
    for (i, ch) in s.bytes().filter(|b| b.is_ascii_digit()).take(4).enumerate() {
        p[i] = ch - b'0';
    }
    p
}

fn sha1_raw(msg: &[u8]) -> [u8; 20] {
    let mut h: [u32; 5] = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0];
    let mut buf = msg.to_vec();
    let bit_len = (msg.len() as u64) * 8;
    buf.push(0x80);
    while (buf.len() % 64) != 56 {
        buf.push(0);
    }
    buf.extend_from_slice(&bit_len.to_be_bytes());
    for chunk in buf.chunks_exact(64) {
        let mut w = [0u32; 80];
        for i in 0..16 {
            w[i] = u32::from_be_bytes(chunk[i * 4..i * 4 + 4].try_into().unwrap());
        }
        for i in 16..80 {
            w[i] = (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]).rotate_left(1);
        }
        let (mut a, mut b, mut c, mut d, mut e) = (h[0], h[1], h[2], h[3], h[4]);
        for i in 0..80 {
            let (f, k) = match i {
                0..=19 => ((b & c) | ((!b) & d), 0x5A827999u32),
                20..=39 => (b ^ c ^ d, 0x6ED9EBA1u32),
                40..=59 => ((b & c) | (b & d) | (c & d), 0x8F1BBCDCu32),
                _ => (b ^ c ^ d, 0xCA62C1D6u32),
            };
            let t = a.rotate_left(5).wrapping_add(f).wrapping_add(e).wrapping_add(k).wrapping_add(w[i]);
            e = d; d = c; c = b.rotate_left(30); b = a; a = t;
        }
        h[0] = h[0].wrapping_add(a); h[1] = h[1].wrapping_add(b);
        h[2] = h[2].wrapping_add(c); h[3] = h[3].wrapping_add(d);
        h[4] = h[4].wrapping_add(e);
    }
    let mut out = [0u8; 20];
    for i in 0..5 {
        out[i * 4..i * 4 + 4].copy_from_slice(&h[i].to_be_bytes());
    }
    out
}

fn sha1_pin_kdf(pin: &[u8; 4], mode_tag: u8) -> [u8; 20] {
    let mut buf = [0u8; 13];
    buf[..8].copy_from_slice(b"PECO-2FA");
    buf[8] = mode_tag;
    for i in 0..4 {
        buf[9 + i] = b'0' + (pin[i] % 10);
    }
    sha1_raw(&buf)
}

fn decode_base32(src: &str) -> Option<Vec<u8>> {
    let normalized: Vec<_> = src.bytes().filter(|b| !b.is_ascii_whitespace() && *b != b'-').collect();
    let key_len = normalized.iter().rposition(|&b| b != b'=')? + 1;
    if key_len > 32 || matches!(key_len % 8, 1 | 3 | 6)
        || (key_len != normalized.len() && normalized.len() % 8 != 0)
    {
        return None;
    }
    let mut acc = 0u32;
    let mut bits = 0u32;
    let mut out = Vec::new();
    for &ch in &normalized[..key_len] {
        let u = ch.to_ascii_uppercase();
        let v = match u {
            b'A'..=b'Z' => (u - b'A') as u32,
            b'2'..=b'7' => (u - b'2' + 26) as u32,
            _ => return None,
        };
        acc = (acc << 5) | v;
        bits += 5;
        if bits >= 8 {
            bits -= 8;
            out.push(((acc >> bits) & 0xFF) as u8);
        }
    }
    (acc & ((1 << bits) - 1) == 0).then_some(out)
}

fn build_totp_vault_512(opts: &PatchOptions) -> Result<[u8; 512]> {
    let mut v = [0u8; 512];
    v[0..4].copy_from_slice(b"T2FA");
    v[4] = 2; // version
    v[5] = if opts.totp_pin_enabled { 1 } else { 0 };
    v[6] = opts.totp_utc_off as u8;
    let pin = parse_pin4(&opts.totp_pin);
    if opts.totp_pin_enabled {
        let chk = sha1_pin_kdf(&pin, b'C');
        v[8..12].copy_from_slice(&chk[..4]);
    }
    let ks = if opts.totp_pin_enabled { sha1_pin_kdf(&pin, b'K') } else { [0u8; 20] };
    let mut cnt = 0usize;
    for acct in opts.totp_accounts.iter().take(8) {
        let dec = decode_base32(&acct.base32_secret).ok_or_else(|| {
            EcoError::Totp("Each account needs a valid Base32 secret of up to 32 characters.".into())
        })?;
        let base = 0x0C + cnt * 36;
        let lbl = acct.label.trim().to_ascii_uppercase();
        let lb = lbl.as_bytes();
        let n = lb.len().min(10);
        v[base..base + n].copy_from_slice(&lb[..n]);
        for j in 0..dec.len().min(20) {
            v[base + 12 + j] = dec[j] ^ ks[j];
        }
        v[base + 32] = dec.len().min(20) as u8;
        cnt += 1;
    }
    v[7] = cnt as u8;
    let crc = crc32fast::hash(&v[..0x12C]);
    v[0x12C..0x130].copy_from_slice(&crc.to_le_bytes());
    Ok(v)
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

// Keep the large menu typeface local to the owner's image. Decode once during
// the build so drawing a menu never borrows the cartridge's LZ4 staging RAM.
fn program_font(sec0: &[u8], sec1: &[u8]) -> Option<Vec<u8>> {
    use crate::arc2::{decode_lz4_block, rd_u32};
    let fonts = parse_font_tables(sec0).ok()?;
    let font = fonts.get(2)?;
    let slot = font.spr_id * 4;
    if font.w != 12 || font.h != 12 || slot + 4 > sec1.len() {
        return None;
    }
    let b = sec1.get(rd_u32(sec1, slot) as usize..)?;
    if b.len() < 24 || b[4] & 8 == 0 || b[5] != 1 || b[8..10] != [16, 16] {
        return None;
    }
    let data = b.get(rd_u32(b, 20) as usize..)?;
    let mut rows = Vec::with_capacity(38 * 24);
    for frame in 0x131..0x157 {
        let entry = data.get(frame * 8..frame * 8 + 8)?;
        let off = rd_u32(entry, 0) as usize;
        let size = rd_u32(entry, 4) as usize;
        if size > 128 { return None; }
        let raw = decode_lz4_block(data.get(off..off + size)?, 0x53).ok()?;
        if raw.len() != 64 { return None; }
        for y in 3..15 {
            let mut row = 0u16;
            for x in 2..14 {
                if (raw[y * 4 + x / 4] >> ((x % 4) * 2)) & 3 == 2 {
                    row |= 1 << (x - 2);
                }
            }
            rows.extend_from_slice(&row.to_le_bytes());
        }
    }
    Some(rows)
}

/// Apply Paradise Eco patches cleanly to a stock 16 MiB Tamagotchi Paradise or MyLab ROM.
pub fn patch_rom(orig_rom: &[u8], opts: &PatchOptions) -> Result<(Vec<u8>, PatchReport)> {
    validate_sonix_rom(orig_rom)?;
    if opts.anki_bank_bytes.as_ref().is_some_and(|b| !opts.app_anki || !crate::program_banks::deck(b)) {
        return Err(EcoError::BrickSafetyViolation("Enable TamAnki and supply a valid TAD1 deck.".into()));
    }
    if opts.media_bank_bytes.as_ref().is_some_and(|b| !opts.app_media || !crate::program_banks::media(b)) {
        return Err(EcoError::BrickSafetyViolation("Enable ParaMedia and supply a valid PMV1 clip.".into()));
    }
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
    if opts.has_programs() && (!opts.fine_ui_eco || mylab) {
        return Err(EcoError::BrickSafetyViolation(
            "Programs require Paradise Fine Controls & Native ECO Menu.".into(),
        ));
    }
    let orig_arc = parse_arc2(&orig_rom[..save_start], arc_off)?;
    if !orig_arc.checksum_ok() || orig_arc.sections.len() < 3 {
        return Err(EcoError::InvalidArc2 { offset: arc_off, reason: "Invalid resource archive checksum or section count".into() });
    }
    let orig_sec0 = &orig_arc.sections[0].data;
    let orig_sec1 = &orig_arc.sections[1].data;
    let orig_sec2 = &orig_arc.sections[2].data;

    let want_xip = (opts.profile != PatchProfile::SpaceCompactor && opts.power_core)
        || (!mylab && opts.any_qol_enabled())
        || (!mylab && (opts.deflate_sprites || opts.has_programs()));

    let syms_opt = if want_xip {
        Some(resolve_symbols(orig_rom)?)
    } else {
        resolve_symbols(orig_rom).ok()
    };

    let mut warnings = Vec::new();
    let mut xip_slack_added_bytes = 0usize;
    let mut deflate_hook_installed = false;

    if want_xip {
        let syms = syms_opt.as_ref().expect("resolved above");
        if opts.power_core && !syms.pram_main_mode && opts.profile != PatchProfile::StockVisuals
            && syms.idle_timeouts_va.is_none()
        {
            return Err(EcoError::BrickSafetyViolation("Cannot verify the dim and sleep routines in this firmware.".into()));
        }
        if opts.has_programs() && (syms.wave != Wave::Wave3
            || syms.fn_malloc == 0 || syms.fn_free == 0
            || ((opts.app_pico8 || opts.has_suite()) && syms.reg_lz4_stage_buf != 0x1800_13d0)
            || (opts.app_totp_vault && (syms.fn_flash_read == 0 || syms.fn_flash_erase == 0
                || syms.fn_flash_write == 0 || !syms.qol.as_ref().is_some_and(|q| q.fn_rtc_read != 0 && q.reg_rtc_now != 0)))) {
            return Err(EcoError::BrickSafetyViolation("Programs requires the supported Wave 3 memory layout and hardware routines.".into()));
        }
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

        // 1. Minimal ASM helpers (Bandai's framebuffer is 2-byte aligned on Wave 2/3, so we
        //    strictly keep Bandai's native single-register `str` clear loops and never emit `stmia.w`!)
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

        // Optional Real PICO-8 Multi-Cart Bank (`P8BK`) appended right after eco_payload.bin in XIP slack!
        let mut p8_bank_bytes: Vec<u8> = Vec::new();
        if !syms.is_mylab && opts.fine_ui_eco && opts.app_pico8 && !opts.p8_cart_blobs.is_empty() {
            let mut compiled = Vec::with_capacity(opts.p8_cart_blobs.len());
            if !opts.p8_controls.is_empty() && opts.p8_controls.len() != opts.p8_cart_blobs.len() {
                return Err(EcoError::Pico8("Expected one control map per cartridge.".into()));
            }
            for (i, (name, blob)) in opts.p8_cart_blobs.iter().enumerate() {
                let parsed = parse_p8_cart(blob, name)?;
                let mut cart = compile_p8_cart(&parsed)?;
                if cart.uses_audio {
                    warnings.push(format!("{} runs without cartridge audio on Tama.", cart.title));
                }
                if let Some(map) = opts.p8_controls.get(i) {
                    if map[..6].iter().any(|&b| b > 6) || !(1..=12).contains(&map[6]) {
                        return Err(EcoError::Pico8("Invalid cartridge controls.".into()));
                    }
                    cart.bytes[0x22] |= 2;
                    cart.bytes.extend_from_slice(map);
                    cart.bytes.push(0);
                }
                compiled.push(cart);
            }
            p8_bank_bytes = build_p8_bank(&compiled)?;
            let mut bank_off = payload.len();
            while (bank_off & 3) != 0 {
                payload.push(0xFF);
                bank_off += 1;
            }
            let p8_bank_va = payload_va + bank_off as u32;
            wr_u32(&mut payload, OFF_P8_BANK_VA, p8_bank_va);
        }

        if opts.has_programs() {
            if let Some(font) = program_font(orig_sec0, orig_sec1).filter(|font| {
                let mut used = slack.len() + payload.len() + font.len() + p8_bank_bytes.len();
                for bank in [&opts.anki_bank_bytes, &opts.media_bank_bytes].into_iter().flatten() {
                    if !bank.is_empty() {
                        used = (used + 3) & !3;
                        used += bank.len();
                    }
                }
                used <= slack_file_end - slack_file_start
            }) {
                let font_va = payload_va + payload.len() as u32;
                wr_u32(&mut payload, 0x45c, font_va);
                payload.extend_from_slice(&font);
                if !p8_bank_bytes.is_empty() {
                    wr_u32(&mut payload, OFF_P8_BANK_VA, font_va + font.len() as u32);
                }
            }
        }
        let payload_slack_off = slack.len();
        slack.extend_from_slice(&payload);
        if !p8_bank_bytes.is_empty() {
            slack.extend_from_slice(&p8_bank_bytes);
        }
        if !syms.is_mylab && opts.fine_ui_eco {
            if let Some(ref tad) = opts.anki_bank_bytes {
                if !tad.is_empty() {
                    while (slack.len() & 3) != 0 {
                        slack.push(0xFF);
                    }
                    let bank_va = payload_va + (slack.len() - payload_slack_off) as u32;
                    wr_u32(&mut slack[payload_slack_off..], OFF_ANKI_BANK_VA, bank_va);
                    slack.extend_from_slice(tad);
                }
            }
            if let Some(ref pmv) = opts.media_bank_bytes {
                if !pmv.is_empty() {
                    while (slack.len() & 3) != 0 {
                        slack.push(0xFF);
                    }
                    let bank_va = payload_va + (slack.len() - payload_slack_off) as u32;
                    wr_u32(&mut slack[payload_slack_off..], OFF_MEDIA_BANK_VA, bank_va);
                    slack.extend_from_slice(pmv);
                }
            }
        }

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
                    hooks_applied.push("True SAR ADC HW power-gating (93.3% OFF)".into());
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
                hooks_applied.push("Wave 1 XIP-entry DMA WFI + 32-strip + SAR ADC HW gate".into());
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
                hooks_applied.push("Dynamic auto-dim + ST7735S IDMON 0x39".into());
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

        // Debug UART0 Shutdown (reclaims 256 B EcoScratch RAM whenever Power Core OR QoL catch-up hooks use EcoScratch; UART1 top-prong 100% untouched!)
        if opts.power_core || (!syms.is_mylab && opts.needs_catchup_hook()) {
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

            // The exact executable identifies both menu layouts and the sleep predicate.
            if syms.wave == Wave::Wave3 && sha256_hex(&orig_rom[0x11000..0x110000]) == "f863691a478729a73b3c7678dc7b1292a985a171c6b8bab560ed1ddd203f0a88" {
                let gate = va2f(0x1003bd4a);
                opt[gate..gate+2].copy_from_slice(&[0x00, 0xbf]); // keep Travel blocked
                for site in [0x1008f216, 0x1008efbc] {
                    let at = va2f(site);
                    opt[at..at+4].copy_from_slice(&t32_bl(site, payload_va + OFF_V2_NIGHT_MENU));
                }
                for (site, target) in [(0x1004e0b2, OFF_V2_SITTER_BUTTONS), (0x10047aa6, OFF_V2_SETTINGS_BACK)] {
                    let at = va2f(site);
                    opt[at..at+4].copy_from_slice(&t32_bl(site, payload_va + target));
                }
                hooks_applied.push("Hold the dial during sitter care for Settings".into());
                hooks_applied.push("Nighttime Connection > Download".into());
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

            // Native ECO item in SETTINGS (4th on Paradise, 5th on MyLab) + optional 5th PROGRAMS page
            {
                let has_programs = !syms.is_mylab && opts.has_programs();
                let menu_tbl_va = payload_va
                    + if syms.is_mylab {
                        OFF_SETTINGS_MENU_TABLE_MYLAB
                    } else if has_programs {
                        OFF_SETTINGS_MENU_TABLE_EXT
                    } else {
                        OFF_SETTINGS_MENU_TABLE
                    };
                let toff = va2f(syms.set_menu_tbl_va);
                opt[toff..toff + 4].copy_from_slice(&t32_movw(1, (menu_tbl_va & 0xFFFF) as u16));
                opt[toff + 4..toff + 8].copy_from_slice(&t32_movt(1, (menu_tbl_va >> 16) as u16));
                let coff = va2f(syms.set_menu_cnt_va);
                opt[coff..coff + 2].copy_from_slice(&t16_movs_imm(
                    1,
                    if syms.is_mylab || has_programs { 5 } else { 4 },
                ));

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
                // Global fn_str_lookup inner BL hook (enables "PROGRAMS" OEM title + Sitter 0 GP rewrite in all 9 langs!)
                if !syms.is_mylab && syms.str_lookup_inner_bl != 0 && syms.fn_str_lookup_lang != 0 {
                    let sloff = va2f(syms.str_lookup_inner_bl);
                    opt[sloff..sloff + 4].copy_from_slice(&t32_bl(
                        syms.str_lookup_inner_bl,
                        payload_va + OFF_V2_STR_LOOKUP_LANG_HOOK,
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
                let roff = va2f(q.rollover_bl);
                opt[roff..roff + 4].copy_from_slice(&t32_bl(
                    q.rollover_bl,
                    payload_va + OFF_V2_QOL_ROLLOVER_HOOK,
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
        // Wave-3 Lossless RFC 1951 Raw Deflate Sprite Decoder Hook (0x1007B290 & 0x1007B32E -> XIP payload)
        if !syms.is_mylab
            && opts.deflate_sprites
            && syms.lz4_call_plain_va != 0
            && syms.lz4_call_xor_va != 0
            && syms.fn_lz4_decompress != 0
        {
            let target_va = payload_va + OFF_V2_LZ4_OR_DEFLATE_DISPATCH;
            let p1 = va2f(syms.lz4_call_plain_va);
            let p2 = va2f(syms.lz4_call_xor_va);
            opt[p1..p1 + 4].copy_from_slice(&t32_b_w(syms.lz4_call_plain_va, target_va));
            opt[p2..p2 + 4].copy_from_slice(&t32_b_w(syms.lz4_call_xor_va, target_va));
            deflate_hook_installed = true;
            hooks_applied.push("Wave-3 XIP RFC 1951 Raw Deflate sprite codec hook (tinf, 100% lossless)".into());
        }
        if !syms.is_mylab && opts.fine_ui_eco && opts.app_totp_vault {
            hooks_applied.push("TOTP authenticator in SETTINGS -> PROGRAMS".into());
        }
        if !syms.is_mylab && opts.fine_ui_eco && opts.app_pico8 {
            hooks_applied.push(format!(
                "Experimental PICO-8 runtime in SETTINGS -> PROGRAMS ({} cart(s))",
                opts.p8_cart_blobs.len()
            ));
        }
        // Hard invariant: Bandai's original framebuffer clear routines must remain 100% unmodified!
        for &(name, va) in &[
            ("fb_clear_rgb", syms.fb_clear_rgb),
            ("fb_layer0", syms.fb_layer0),
            ("fb_layer1", syms.fb_layer1),
        ] {
            if va != 0 {
                let off = va2f(va);
                if orig_rom[off..off + 16] != opt[off..off + 16] {
                    return Err(EcoError::BrickSafetyViolation(format!(
                        "Bandai original framebuffer clear routine {name} at 0x{va:08x} was modified!"
                    )));
                }
            }
        }
    }

    // ---- ARC2 Compaction + Selective 1-9 Language & Font Pruning ----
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

    let effective_lossy = if opts.compact_arc2 { opts.lossy_preset } else { LossySpritePreset::Off };
    let effective_deflate = opts.compact_arc2 && opts.deflate_sprites && deflate_hook_installed;
    let (new_sec1, sec1_stats) = compact_sec1_with_policy(
        orig_sec0,
        orig_sec1,
        opts.compact_arc2,
        opts.wave3_lz4_all_sprites,
        effective_deflate,
        opts.deflate_static_only,
        effective_lossy,
        &font_keep_sets,
    )?;

    if sec1_stats.lz4_bytes_saved > 0 {
        hooks_applied.push(format!(
            "Optimal DP-LZ4 sprite compaction (+{} KB)",
            (sec1_stats.lz4_bytes_saved + 512) / 1024
        ));
    }
    if sec1_stats.bitdrop_bytes_saved > 0 {
        hooks_applied.push(format!(
            "Lossless palette bit-depth reduction 8->4 / 4->2 bpp (+{} KB)",
            (sec1_stats.bitdrop_bytes_saved + 512) / 1024
        ));
    }
    if sec1_stats.lossy_bytes_saved > 0 {
        hooks_applied.push(format!(
            "Per-sprite R-D perceptual quantization [{}] (+{} KB; character palettes lossless)",
            effective_lossy.label(),
            (sec1_stats.lossy_bytes_saved + 512) / 1024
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
    let new_arc_bytes = if !opts.compact_arc2 && !opts.prune_dead_glyphs && loc_stats.kept_languages.len() == 9 { orig_rom[arc_off..arc_off + orig_arc.total_size()].to_vec() } else { build_arc2(&rebuilt_secs) };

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

    // Pre-seed isolated persistent 2FA Vault sector (0xD20000, 36 KiB before Bandai 0xD29000 saves!)
    if !mylab
        && opts.fine_ui_eco
        && opts.app_totp_vault
    {
        if new_arc_end > TOTP_VAULT_FLASH_ADDR {
            return Err(EcoError::BrickSafetyViolation(format!(
                "ARC2 end 0x{new_arc_end:x} overlaps isolated 2FA Vault sector 0x{TOTP_VAULT_FLASH_ADDR:x}"
            )));
        }
        let sector = &mut opt[TOTP_VAULT_FLASH_ADDR..TOTP_VAULT_FLASH_ADDR + 4096];
        if sector.iter().any(|&b| b != 0xff) && !(sector.starts_with(b"T2FA")
            && sector[4] == 2 && sector[7] <= 8 && sector[512..].iter().all(|&b| b == 0xff)
            && sector[0x12c..0x130] == crc32fast::hash(&sector[..0x12c]).to_le_bytes()) {
            return Err(EcoError::BrickSafetyViolation("2FA sector contains unknown or damaged data.".into()));
        }
        if opts.totp_accounts.len() > 8 || !(-12..=14).contains(&opts.totp_utc_off)
            || (opts.totp_pin_enabled && (opts.totp_pin.len() != 4 || !opts.totp_pin.bytes().all(|b| b.is_ascii_digit()))) {
            return Err(EcoError::Totp("Invalid account count, UTC offset or four-digit PIN.".into()));
        }
        if !opts.totp_accounts.is_empty() {
            sector[..512].copy_from_slice(&build_totp_vault_512(opts)?);
        }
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
        sec1_bitdrop_bytes_saved: sec1_stats.bitdrop_bytes_saved,
        sec1_lossy_bytes_saved: sec1_stats.lossy_bytes_saved,
        sec2_lang_bytes_saved: loc_stats.sec2_bytes_saved,
        total_space_saved_bytes,
        free_flash_before_saves: save_start.saturating_sub(new_arc_end),
        kept_languages: loc_stats.kept_languages,
        dropped_languages: loc_stats.dropped_languages,
        primary_fallback_lang: loc_stats.primary_fallback,
        hooks_applied,
        warnings,
        safety_audit,
    };

    Ok((opt, report))
}
