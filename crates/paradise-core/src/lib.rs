pub mod arc2;
pub mod deflate;
pub mod locale;
pub mod patcher;
pub mod pico8;
pub mod rom;
pub mod signatures;
#[cfg(feature = "uart")]
pub mod uart;

pub use arc2::LossySpritePreset;
pub use locale::{LocalePruneStats, ALL_LANG_CODES};
pub use patcher::{inspect_rom, patch_rom, PatchOptions, PatchProfile, PatchReport};
pub use rom::{EcoError, Result, RomInspection, SafetyAudit, Wave, ROM_SIZE};

mod program_banks;
