use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use thiserror::Error;

pub const ROM_SIZE: usize = 16 * 1024 * 1024;
pub const BOOT_HEADER_END: usize = 0x001000;
pub const PRAM_START: usize = 0x001000;
pub const PRAM_END: usize = 0x011000;
pub const XIP_FILE_START: usize = 0x011000;
pub const XIP_FILE_END: usize = 0x110000;
pub const XIP_VA_BASE: u32 = 0x1000_0000;
pub const DPD_START: usize = 0x110000;
pub const DPD_END: usize = 0x111000;
pub const ARC2_MAIN_OFFSET: usize = 0x111000;
pub const SAVE_AREA_START: usize = 0xD29000;
pub const MYLAB_BOOT_ARC2_OFFSET: usize = 0x051000;
pub const MYLAB_XIP_FILE_START: usize = 0x111000;
pub const MYLAB_XIP_FILE_END: usize = 0x211000;
pub const MYLAB_MAIN_ARC2_OFFSET: usize = 0x211000;
pub const MYLAB_SAVE_AREA_START: usize = 0xCA0000;

#[derive(Debug, Error)]
pub enum EcoError {
    #[error("ROM size must be exactly 16 MiB (16,777,216 bytes), got {0} bytes")]
    InvalidSize(usize),
    #[error("Not a SONiX Tamagotchi Paradise ROM (missing SONIXDEV header)")]
    NotSonixRom,
    #[error("Invalid ARC2 container at 0x{offset:x}: {reason}")]
    InvalidArc2 { offset: usize, reason: String },
    #[error("Signature resolution failed for {symbol}: {reason}")]
    SignatureNotFound { symbol: &'static str, reason: String },
    #[error("Patch site verification mismatch at 0x{va:08x} ({desc})")]
    PatchMismatch { va: u32, desc: String },
    #[error("Safety invariant violated: {0}")]
    BrickSafetyViolation(String),
    #[error("At least one language must be kept")]
    NoLanguagesSelected,
    #[error("Invalid language code: {0}")]
    InvalidLanguage(String),
    #[error("UART error: {0}")]
    Uart(String),
    #[error("PICO-8 error: {0}")]
    Pico8(String),
    #[error("2FA error: {0}")]
    Totp(String),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

pub type Result<T> = std::result::Result<T, EcoError>;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Wave {
    Wave1,
    Wave2,
    Wave3,
    MyLab,
    Unknown,
}

impl Wave {
    pub fn label(self) -> &'static str {
        match self {
            Wave::Wave1 => "Wave 1",
            Wave::Wave2 => "Wave 2",
            Wave::Wave3 => "Wave 3",
            Wave::MyLab => "MyLab",
            Wave::Unknown => "Unknown Wave",
        }
    }
}

pub fn is_mylab_rom(rom: &[u8]) -> bool {
    rom.len() == ROM_SIZE
        && &rom[0..8] == b"SONIXDEV"
        && &rom[MYLAB_BOOT_ARC2_OFFSET..MYLAB_BOOT_ARC2_OFFSET + 4] == b"ARC2"
        && &rom[MYLAB_MAIN_ARC2_OFFSET..MYLAB_MAIN_ARC2_OFFSET + 4] == b"ARC2"
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct RomInspection {
    pub edition: String,
    pub wave: Wave,
    pub wave_label: String,
    pub sha256: String,
    pub xip_used_bytes: usize,
    pub xip_slack_bytes: usize,
    pub arc2_offset: usize,
    pub save_area_start: usize,
    pub flash_budget_bytes: usize,
    pub arc2_total_bytes: usize,
    pub arc2_checksum_ok: bool,
    pub sprite_count: usize,
    pub has_lz4_sprites: bool,
    pub language_count: usize,
    pub language_sizes: Vec<(String, usize)>,
    pub font_total_bytes: usize,
    pub free_flash_before_saves: usize,
    pub has_active_tbl12: bool,
    pub stock_bl_max_duty: u16,
    pub pram_main_mode: bool,
    pub already_patched: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SafetyAudit {
    pub boot_header_untouched: bool,
    pub encrypted_pram_untouched: bool,
    pub dpd_header_untouched: bool,
    pub save_area_untouched: bool,
    pub stock_bl_lut_untouched: bool,
    pub arc2_checksum_valid: bool,
    pub arc2_fits_before_saves: bool,
}

impl SafetyAudit {
    pub fn all_passed(&self) -> bool {
        self.boot_header_untouched
            && self.encrypted_pram_untouched
            && self.dpd_header_untouched
            && self.save_area_untouched
            && self.stock_bl_lut_untouched
            && self.arc2_checksum_valid
            && self.arc2_fits_before_saves
    }
}

pub fn sha256_hex(data: &[u8]) -> String {
    let digest = Sha256::digest(data);
    let mut s = String::with_capacity(64);
    for b in digest {
        use std::fmt::Write;
        let _ = write!(&mut s, "{b:02x}");
    }
    s
}

pub fn validate_sonix_rom(rom: &[u8]) -> Result<()> {
    if rom.len() != ROM_SIZE {
        return Err(EcoError::InvalidSize(rom.len()));
    }
    if &rom[0..8] != b"SONIXDEV" {
        return Err(EcoError::NotSonixRom);
    }
    Ok(())
}

pub fn va_to_file(va: u32) -> usize {
    (va.saturating_sub(XIP_VA_BASE)) as usize + XIP_FILE_START
}

pub fn va_to_file_at(va: u32, xip_file_start: usize) -> usize {
    (va.saturating_sub(XIP_VA_BASE)) as usize + xip_file_start
}

pub fn file_to_va(off: usize) -> u32 {
    (off.saturating_sub(XIP_FILE_START)) as u32 + XIP_VA_BASE
}

pub fn xip_used_end(rom: &[u8]) -> usize {
    let xip = &rom[XIP_FILE_START..XIP_FILE_END];
    let mut end = xip.len();
    while end > 0 && xip[end - 1] == 0xFF {
        end -= 1;
    }
    end
}

pub fn detect_edition(rom: &[u8], sprite_count: usize, wave: Wave) -> String {
    let rd = |off: usize| -> u32 {
        u32::from_le_bytes([rom[off], rom[off + 1], rom[off + 2], rom[off + 3]])
    };
    let check_neon = |p: usize| -> bool {
        if rd(p) != 7 {
            return false;
        }
        let k = rd(p + 0xFF8);
        let inv = rd(p + 0xFFC);
        k.wrapping_add(7) == 0x9943_1749 && inv == !k
    };
    if check_neon(0xD85000) || check_neon(0xEFD000) {
        return "Neon Planets".to_string();
    }
    const FOOTERS: [u32; 7] = [
        0,
        0x7016_9E2C,
        0x7016_9E2C,
        0x7016_9E2C,
        0x8496_33DB,
        0x96CB_83B8,
        0x96CB_83B8,
    ];
    let check_at = |p: usize, ids: &[u32]| -> Option<u32> {
        let v = rd(p);
        if !ids.contains(&v) {
            return None;
        }
        let k = rd(p + 0xFF8);
        let inv = rd(p + 0xFFC);
        let ft = |cc: u32| k.wrapping_add(v) == cc && inv == !k;
        if v == 4 && p != 0xD49000 && ft(FOOTERS[5]) {
            return Some(7);
        }
        if ft(FOOTERS[v as usize]) {
            return Some(v);
        }
        None
    };
    if let Some(id) = check_at(0xD29000, &[5, 6, 4])
        .or_else(|| check_at(0xD49000, &[1, 2, 3, 4]))
        .or_else(|| check_at(0xEFD000, &[1, 2, 3, 4, 5, 6]))
    {
        return match id {
            1 => "Pink Land",
            2 => "Blue Water",
            3 => "Purple Sky",
            4 => "Jade Forest",
            5 => "Tropical",
            6 => "White Glacier",
            7 => "Tropical / Glacier",
            _ => "Tamagotchi Paradise",
        }
        .to_string();
    }
    match wave {
        Wave::MyLab => "Tamagotchi MyLab".to_string(),
        Wave::Wave3 => "Neon Planets".to_string(),
        Wave::Wave2 => {
            if sprite_count >= 2200 {
                "Tropical / Glacier".to_string()
            } else {
                "Jade Forest".to_string()
            }
        }
        Wave::Wave1 => "Land / Water / Sky".to_string(),
        Wave::Unknown => "Tamagotchi Paradise".to_string(),
    }
}

pub fn verify_zero_brick_invariants(
    orig: &[u8],
    patched: &[u8],
    stock_bl_lut_va: Option<u32>,
    new_arc2_len: usize,
    arc2_checksum_ok: bool,
) -> Result<SafetyAudit> {
    if patched.len() != ROM_SIZE {
        return Err(EcoError::BrickSafetyViolation(format!(
            "Output size {} != 16 MiB",
            patched.len()
        )));
    }
    let boot_header_untouched = orig[0..BOOT_HEADER_END] == patched[0..BOOT_HEADER_END];
    let encrypted_pram_untouched = orig[PRAM_START..PRAM_END] == patched[PRAM_START..PRAM_END];
    let dpd_header_untouched = orig[DPD_START..DPD_END] == patched[DPD_START..DPD_END];
    let save_area_untouched = orig[SAVE_AREA_START..ROM_SIZE] == patched[SAVE_AREA_START..ROM_SIZE];
    let stock_bl_lut_untouched = match stock_bl_lut_va {
        Some(va) => {
            let off = va_to_file(va);
            orig[off..off + 16] == patched[off..off + 16]
        }
        None => true,
    };
    let arc2_fits_before_saves = ARC2_MAIN_OFFSET + new_arc2_len <= SAVE_AREA_START;

    let audit = SafetyAudit {
        boot_header_untouched,
        encrypted_pram_untouched,
        dpd_header_untouched,
        save_area_untouched,
        stock_bl_lut_untouched,
        arc2_checksum_valid: arc2_checksum_ok,
        arc2_fits_before_saves,
    };

    if !audit.all_passed() {
        return Err(EcoError::BrickSafetyViolation(format!(
            "Safety audit failed: {:?}",
            audit
        )));
    }
    Ok(audit)
}
