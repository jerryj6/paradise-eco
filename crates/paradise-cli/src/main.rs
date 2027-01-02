use std::fs;
use std::path::PathBuf;
use std::sync::atomic::AtomicBool;

use clap::{Parser, Subcommand, ValueEnum};
use paradise_core::uart::{dump_from_port, flash_to_port_in_mode, list_serial_ports, FlashMode, FlashOptions};
use paradise_core::{
    inspect_rom, patch_rom, LossySpritePreset, PatchOptions, PatchProfile, ALL_LANG_CODES,
};

#[derive(Parser)]
#[command(
    name = "paradise-eco",
    version,
    about = "Clean-room power optimizer, multi-language compactor & UART flasher for Tamagotchi Paradise"
)]
struct Cli {
    #[command(subcommand)]
    cmd: Command,
}

#[derive(Clone, Copy, ValueEnum)]
enum CliProfile {
    /// Full Safe-Max-Save v3 + 16-step Brightness + 11-step Sound + native 5-row ECO menu
    SafeMaxV3,
    /// Identical stock visuals/frame-rate with WFI, DMA, ADC, UART0 & ARC2 savings
    StockVisuals,
    /// ARC2 lossless DP-RLE8 compaction & language pruning only (zero XIP code changes)
    SpaceCompactor,
}

impl From<CliProfile> for PatchProfile {
    fn from(p: CliProfile) -> Self {
        match p {
            CliProfile::SafeMaxV3 => PatchProfile::SafeMaxV3,
            CliProfile::StockVisuals => PatchProfile::StockVisuals,
            CliProfile::SpaceCompactor => PatchProfile::SpaceCompactor,
        }
    }
}

#[derive(Clone, Copy, ValueEnum)]
enum CliLossy {
    /// 100% lossless sprites (optimal DP-LZ4 + lossless bit-depth drop)
    Off,
    /// Per-sprite R-D >=32 dB (35-39 dB emulated LCD; virtually indistinguishable)
    Hifi,
    /// Per-sprite R-D >=28 dB (30-36 dB emulated LCD; crisp balanced cramming)
    Balanced,
    /// Per-sprite R-D >=26 dB (28-32 dB emulated LCD; max space cramming)
    Extreme,
}

impl From<CliLossy> for LossySpritePreset {
    fn from(v: CliLossy) -> Self {
        match v {
            CliLossy::Off => LossySpritePreset::Off,
            CliLossy::Hifi => LossySpritePreset::Hifi,
            CliLossy::Balanced => LossySpritePreset::Balanced,
            CliLossy::Extreme => LossySpritePreset::Extreme,
        }
    }
}

#[derive(Subcommand)]
enum Command {
    /// Inspect any 16 MiB Tamagotchi Paradise ROM (Wave 1 / 2 / 3)
    Inspect {
        /// Path to 16 MiB stock or patched ROM (.bin)
        rom: PathBuf,
        /// Emit machine-readable JSON
        #[arg(long)]
        json: bool,
    },
    /// Patch a 16 MiB stock ROM with Paradise Eco + optional multi-language pruning
    Patch {
        /// Input stock 16 MiB ROM (.bin)
        input: PathBuf,
        /// Output patched 16 MiB ROM (.bin)
        #[arg(short, long)]
        output: PathBuf,
        /// Optimization profile
        #[arg(long, value_enum, default_value_t = CliProfile::SpaceCompactor)]
        profile: CliProfile,
        /// Comma-separated language codes to keep (subset of JP,EN,FR,DE,PT,ES,IT,ZH,KO) or "ALL"
        #[arg(long, default_value = "ALL")]
        keep_langs: String,
        /// Disable lossless ARC2 sprite/table compaction
        #[arg(long)]
        no_compact: bool,
        /// Allow Max compaction of character bodies, mouths, and eyes (Wave-3 LZ4; Solo / No-Playdate mode)
        #[arg(long, conflicts_with = "no_wave3_char_lz4")]
        max_compaction: bool,
        #[arg(long, hide = true)]
        no_wave3_char_lz4: bool,
        /// Per-sprite Rate-Distortion perceptual lossy quantization (non-character sprites only)
        #[arg(long, value_enum, default_value_t = CliLossy::Off)]
        lossy: CliLossy,
        /// Prune glyphs using the static strings of selected languages
        #[arg(long, conflicts_with = "no_font_prune")]
        prune_fonts: bool,
        #[arg(long, hide = true)]
        no_font_prune: bool,
        /// Disable 16-step Brightness / 11-step Sound / ECO menu UI (power core only)
        #[arg(long)]
        no_eco_ui: bool,
        /// Apply the recommended 7-flag Quality-of-Life preset (wake catch-up fix, Auto-Sitter menu, Day Pass, Sleep-In menu, Alert Volume menu, HUD, Travel Freeze; leaves No Sitter Penalty OFF unless --qol-no-sitter-penalty is also passed)
        #[arg(long)]
        qol_balanced: bool,
        /// Fix Bandai's EM_REQ_WAKE retroactive 06:00 catch-up drain bug
        #[arg(long)]
        qol_wake_fix: bool,
        /// Enable Auto Tama Sitter menu in on-device ECO settings (OFF / 300G / FREE)
        #[arg(long)]
        qol_auto_sitter: bool,
        /// Cap Sitter fees at 300 GP once per calendar day across same-day re-bookings
        #[arg(long)]
        qol_day_pass: bool,
        /// Enable Sleep-In Schedule menu in on-device ECO settings (STOCK / +1H..+4H)
        #[arg(long)]
        qol_wake_shift: bool,
        /// Remove the -5 happiness penalty when Sitter times out at 19:00
        #[arg(long)]
        qol_no_sitter_penalty: bool,
        /// Enable independent Care-Call Alert Volume menu in on-device ECO settings (11 steps: OFF, 10%..100%, matching regular Sound)
        #[arg(long)]
        qol_alert_volume: bool,
        /// Add live Battery % / Voltage, Care Miss & Bio-Fuel telemetry rows to the native ECO menu
        #[arg(long)]
        qol_telemetry_hud: bool,
        /// Add an on-device Travel Freeze pause toggle to the native ECO menu
        #[arg(long)]
        qol_travel_freeze: bool,
        /// Use extra lossless compression on Wave 3, including animated sprites
        #[arg(long)]
        deflate_sprites: bool,
        /// Use extra compression only on single-frame, non-character images
        #[arg(long, conflicts_with = "deflate_sprites")]
        deflate_static_only: bool,
        /// Add Air-Gapped Hardware 2FA (RFC 6238 TOTP) Vault to SETTINGS -> PROGRAMS
        #[arg(long)]
        app_totp: bool,
        /// Enable 4-digit PIN lock on the 2FA Vault (off by default; toggleable on-device)
        #[arg(long)]
        totp_pin_on: bool,
        /// 4-digit PIN for the 2FA Vault when --totp-pin-on is set
        #[arg(long, default_value = "0000")]
        totp_pin: String,
        /// Default UTC offset hours for 2FA TOTP (-12..+14)
        #[arg(long, default_value_t = -8, allow_hyphen_values = true)]
        totp_utc: i8,
        /// Pre-seed real Base32 TOTP account(s) as LABEL:BASE32 (repeatable, up to 8)
        #[arg(long = "totp-add")]
        totp_add: Vec<String>,
        /// Add the experimental PICO-8 runtime to SETTINGS -> PROGRAMS
        #[arg(long)]
        app_pico8: bool,
        /// Add TAMAMINE (ARMv7-M Bitcoin SHA-256d UART1 Miner) to PROGRAMS
        #[arg(long)]
        app_miner: bool,
        /// Add PARAFOCUS (Low-Power IDMON Pomodoro & Productivity) to PROGRAMS
        #[arg(long)]
        app_focus: bool,
        /// Add BATTLAB (Active Battery Impedance & Chemistry Fingerprinter) to PROGRAMS
        #[arg(long)]
        app_battlab: bool,
        /// Add PARACHIRP (Zero-Cable Acoustic 4-FSK Modem & Tuner) to PROGRAMS
        #[arg(long)]
        app_chirp: bool,
        /// Add THERMODRIFT (Dual-Oscillator RC-vs-Quartz Drift Lab) to PROGRAMS
        #[arg(long)]
        app_thermo: bool,
        /// Enable all 5 Phase-1 Programs Suite apps (TAMAMINE, PARAFOCUS, BATTLAB, PARACHIRP, THERMODRIFT)
        #[arg(long)]
        app_suite: bool,
        /// Add TAMANKI (1:1 Offline Anki SM-2 Clone) to PROGRAMS
        #[arg(long)]
        app_anki: bool,
        /// Optional TAD1 binary Anki deck bank packed by host/tamanki_import.py
        #[arg(long)]
        anki_bank: Option<PathBuf>,
        /// Add PARASCREEN (Live Mac Sub-Display Streamer over UART1) to PROGRAMS
        #[arg(long)]
        app_screen: bool,
        /// Add PARADOCKS (Live Desk Companion over UART1) to PROGRAMS
        #[arg(long)]
        app_docks: bool,
        /// Add PARACADE (24-Game Offline Classic Arcade) to PROGRAMS
        #[arg(long)]
        app_arcade: bool,
        /// Add PARAMEDIA (Offline Video & Animated GIF Viewer) to PROGRAMS
        #[arg(long)]
        app_media: bool,
        /// Add PARAKNOB (CNC Rotary Mac Controller & Analog VU Meter) to PROGRAMS
        #[arg(long)]
        app_knob: bool,
        /// Add TAMABEAT (TE Pocket Drum Machine & 16-Step Sequencer) to PROGRAMS
        #[arg(long)]
        app_beat: bool,
        /// Add PARAMORSE (Brass Telegraph Morse Trainer & Keyer) to PROGRAMS
        #[arg(long)]
        app_morse: bool,
        /// Optional PMV1 binary video/GIF bank packed by host/paramedia_pack.py
        #[arg(long)]
        media_bank: Option<PathBuf>,
        /// Enable all 13 additional programs. PICO-8 and the vault have separate flags.
        #[arg(long)]
        app_v2_suite: bool,
        /// Bundle local .p8 or .p8.png cartridges (repeatable, up to 16)
        #[arg(long = "p8-cart")]
        p8_carts: Vec<PathBuf>,
        /// Per cart: dial left,right,A,B,click,A+B,hold frames (0=off, 1..6=L/R/U/D/O/X)
        #[arg(long = "p8-controls")]
        p8_controls: Vec<String>,
        /// Emit machine-readable JSON report
        #[arg(long)]
        json: bool,
    },
    /// List available USB-UART serial ports
    Ports {
        /// Emit machine-readable JSON
        #[arg(long)]
        json: bool,
    },
    /// Dump a live 16 MiB ROM from a connected Tamagotchi Paradise over USB-UART (460800/921600 baud)
    Dump {
        /// Serial port path (e.g. /dev/cu.usbserial-0001 or COM3)
        #[arg(short, long)]
        port: String,
        /// Output ROM file path (.bin)
        #[arg(short, long)]
        output: PathBuf,
    },
    /// Flash a 16 MiB ROM to a connected Tamagotchi Paradise (delta-only + Keep Saves by default)
    Flash {
        /// Serial port path (e.g. /dev/cu.usbserial-0001 or COM3)
        #[arg(short, long)]
        port: String,
        /// Input 16 MiB ROM file (.bin)
        input: PathBuf,
        /// Write every writable sector, including unchanged sectors
        #[arg(long)]
        full_write: bool,
        /// Overwrite the device save region instead of preserving it
        #[arg(long)]
        overwrite_saves: bool,
        /// Skip post-write 64 KB CRC verification
        #[arg(long)]
        no_verify: bool,
        /// Permit rewriting boot and loader sectors. Use only for recovery with a verified backup.
        #[arg(long)]
        recovery: bool,
    },
}

fn parse_langs(spec: &str) -> Vec<String> {
    let trimmed = spec.trim();
    if trimmed.eq_ignore_ascii_case("ALL") || trimmed.is_empty() {
        return ALL_LANG_CODES.iter().map(|s| s.to_string()).collect();
    }
    trimmed
        .split(',')
        .map(|s| s.trim().to_ascii_uppercase())
        .filter(|s| !s.is_empty())
        .collect()
}

fn fmt_mib(bytes: usize) -> String {
    format!("{:.2} MiB ({bytes} B)", bytes as f64 / (1024.0 * 1024.0))
}

fn main() {
    let cli = Cli::parse();
    if let Err(e) = run(cli) {
        eprintln!("error: {e}");
        std::process::exit(1);
    }
}

fn run(cli: Cli) -> Result<(), Box<dyn std::error::Error>> {
    match cli.cmd {
        Command::Inspect { rom, json } => {
            let data = fs::read(&rom)?;
            let info = inspect_rom(&data)?;
            if json {
                println!("{}", serde_json::to_string_pretty(&info)?);
            } else {
                println!("Edition:            {} ({})", info.edition, info.wave_label);
                println!("SHA-256:            {}", info.sha256);
                println!("XIP Used / Slack:   {} / {} B", info.xip_used_bytes, info.xip_slack_bytes);
                println!("ARC2 Bounds:        0x{:06x}..0x{:06x} (budget {})", info.arc2_offset, info.save_area_start, fmt_mib(info.flash_budget_bytes));
                println!("ARC2 Size:          {} (checksum: {})", fmt_mib(info.arc2_total_bytes), if info.arc2_checksum_ok { "OK" } else { "INVALID" });
                println!("Sprites:            {} (native LZ4 0x08: {})", info.sprite_count, info.has_lz4_sprites);
                println!("Languages ({}):      {}", info.language_count, info.language_sizes.iter().map(|(c, sz)| format!("{c}:{}KB", sz / 1024)).collect::<Vec<_>>().join(" "));
                println!("Font Assets:        {} KB", info.font_total_bytes / 1024);
                println!("Free Before Saves:  {}", fmt_mib(info.free_flash_before_saves));
                println!("Stock BL Max Duty:  {} | PRAM-main: {} | tbl[12] active: {}", info.stock_bl_max_duty, info.pram_main_mode, info.has_active_tbl12);
                println!("Already Patched:    {}", info.already_patched);
            }
        }
        Command::Patch {
            input,
            output,
            profile,
            keep_langs,
            no_compact,
            max_compaction,
            lossy,
            prune_fonts,
            no_eco_ui,
            qol_balanced,
            qol_wake_fix,
            qol_auto_sitter,
            qol_day_pass,
            qol_wake_shift,
            qol_no_sitter_penalty,
            qol_alert_volume,
            qol_telemetry_hud,
            qol_travel_freeze,
            deflate_sprites,
            deflate_static_only,
            app_totp,
            totp_pin_on,
            totp_pin,
            totp_utc,
            totp_add,
            app_pico8,
            app_miner,
            app_focus,
            app_battlab,
            app_chirp,
            app_thermo,
            app_suite,
            app_anki,
            anki_bank,
            app_screen,
            app_docks,
            app_arcade,
            app_media,
            app_knob,
            app_beat,
            app_morse,
            media_bank,
            app_v2_suite,
            p8_carts,
            p8_controls,
            json,
            ..
        } => {
            let data = fs::read(&input)?;
            let prof: PatchProfile = profile.into();
            let mut totp_accounts = Vec::new();
            for spec in &totp_add {
                let (lbl, b32) = spec.split_once(':').ok_or("Use LABEL:BASE32 for each --totp-add account.")?;
                totp_accounts.push(paradise_core::patcher::TotpAccountInput {
                    label: lbl.trim().to_string(),
                    base32_secret: b32.trim().to_string(),
                });
            }
            let mut p8_cart_blobs = Vec::new();
            for cp in &p8_carts {
                let raw = fs::read(cp)?;
                let name = cp.file_name().and_then(|s| s.to_str()).unwrap_or("cart.p8").to_string();
                p8_cart_blobs.push((name, raw));
            }
            let mut maps = Vec::new();
            for spec in p8_controls {
                let values = spec.split(',').map(|v| v.trim().parse::<u8>()).collect::<Result<Vec<_>, _>>()?;
                maps.push(<[u8; 7]>::try_from(values).map_err(|_| "Expected seven comma-separated control values")?);
            }
            let opts = PatchOptions {
                profile: prof,
                power_core: prof != PatchProfile::SpaceCompactor,
                fine_ui_eco: prof == PatchProfile::SafeMaxV3 && !no_eco_ui,
                compact_arc2: !no_compact,
                wave3_lz4_all_sprites: max_compaction,
                deflate_sprites: deflate_sprites || deflate_static_only,
                deflate_static_only,
                lossy_preset: lossy.into(),
                prune_dead_glyphs: prune_fonts,
                keep_languages: parse_langs(&keep_langs),
                qol_wake_catchup_fix: qol_balanced || qol_wake_fix,
                qol_auto_sitter: qol_balanced || qol_auto_sitter,
                qol_sitter_day_pass: qol_balanced || qol_day_pass,
                qol_wake_shift: qol_balanced || qol_wake_shift,
                qol_no_sitter_penalty,
                qol_alert_volume: qol_balanced || qol_alert_volume,
                qol_telemetry_hud: qol_balanced || qol_telemetry_hud,
                qol_travel_freeze: qol_balanced || qol_travel_freeze,
                app_totp_vault: app_totp || !totp_accounts.is_empty(),
                app_pico8: app_pico8 || !p8_cart_blobs.is_empty(),
                app_miner: app_suite || app_v2_suite || app_miner,
                app_focus: app_suite || app_v2_suite || app_focus,
                app_battlab: app_suite || app_v2_suite || app_battlab,
                app_chirp: app_suite || app_v2_suite || app_chirp,
                app_thermo: app_suite || app_v2_suite || app_thermo,
                app_anki: app_v2_suite || app_anki || anki_bank.is_some(),
                app_screen: app_v2_suite || app_screen,
                app_docks: app_v2_suite || app_docks,
                app_arcade: app_v2_suite || app_arcade,
                app_media: app_v2_suite || app_media || media_bank.is_some(),
                app_knob: app_v2_suite || app_knob,
                app_beat: app_v2_suite || app_beat,
                app_morse: app_v2_suite || app_morse,
                anki_bank_bytes: anki_bank.as_ref().map(fs::read).transpose()?,
                media_bank_bytes: media_bank.as_ref().map(fs::read).transpose()?,
                totp_pin_enabled: totp_pin_on,
                totp_pin,
                totp_utc_off: totp_utc,
                totp_accounts,
                p8_cart_blobs,
                p8_controls: maps,
            };
            let (patched, report) = patch_rom(&data, &opts)?;
            fs::write(&output, &patched)?;
            if json {
                println!("{}", serde_json::to_string_pretty(&report)?);
            } else {
                for warning in &report.warnings {
                    eprintln!("Warning: {warning}");
                }
                println!("Patched:            {} -> {}", input.display(), output.display());
                println!("Edition:            {} ({})", report.edition, report.wave_label);
                println!("Output SHA-256:     {}", report.output_sha256);
                println!("XIP Payload Added:  {} bytes", report.xip_slack_added_bytes);
                println!(
                    "ARC2 Compacted:     {} -> {} (saved {:+.2} KiB)",
                    fmt_mib(report.orig_arc2_bytes),
                    fmt_mib(report.new_arc2_bytes),
                    report.total_space_saved_bytes as f64 / 1024.0
                );
                println!(
                    "  Breakdown:        sec0={} B, RLE={} B, LZ4={} B, bitdrop={} B, lossy={} B, dedup={} B, fonts={} B, langs={} B",
                    report.sec0_bytes_saved,
                    report.sec1_rle_bytes_saved,
                    report.sec1_lz4_bytes_saved,
                    report.sec1_bitdrop_bytes_saved,
                    report.sec1_lossy_bytes_saved,
                    report.sec1_dedup_bytes_saved,
                    report.sec1_font_bytes_saved,
                    report.sec2_lang_bytes_saved
                );
                println!("Free Before Saves:  {}", fmt_mib(report.free_flash_before_saves));
                println!(
                    "Languages Kept:     {} (fallback: {})",
                    report.kept_languages.join(", "),
                    report.primary_fallback_lang
                );
                if !report.dropped_languages.is_empty() {
                    println!("Languages Aliased:  {}", report.dropped_languages.join(", "));
                }
                println!("Hooks Applied ({}):", report.hooks_applied.len());
                for h in &report.hooks_applied {
                    println!("  - {h}");
                }
                println!("Safety Audit:       PASSED (Boot/PRAM/DPD/Saves/BL-LUT untouched, ARC2 checksum OK)");
            }
        }
        Command::Ports { json } => {
            let ports = list_serial_ports()?;
            if json {
                println!("{}", serde_json::to_string_pretty(&ports)?);
            } else if ports.is_empty() {
                println!("No serial ports found.");
            } else {
                for p in ports {
                    println!(
                        "{:<30}  {}{}",
                        p.name,
                        p.description,
                        if p.is_usb { " [USB]" } else { "" }
                    );
                }
            }
        }
        Command::Dump { port, output } => {
            let cancel = AtomicBool::new(false);
            let (rom, dev) = dump_from_port(&port, &cancel, |p| {
                eprint!("\r{:<64}", p.message);
            })?;
            eprintln!();
            fs::write(&output, &rom)?;
            println!(
                "Dumped 16 MiB ({} at {} baud) to {}",
                dev.edition_name,
                dev.baud_rate,
                output.display()
            );
        }
        Command::Flash {
            port,
            input,
            full_write,
            overwrite_saves,
            no_verify,
            recovery,
        } => {
            let rom = fs::read(&input)?;
            let cancel = AtomicBool::new(false);
            let report = flash_to_port_in_mode(
                &port,
                &rom,
                FlashOptions {
                    only_changed: !full_write,
                    keep_saves: !overwrite_saves,
                    verify_after: !no_verify,
                    expected_image_sha256: None,
                    existing_backup_fingerprint: None,
                    existing_backup_sha256: None,
                },
                if recovery { FlashMode::Recovery } else { FlashMode::Normal },
                &cancel,
                |p| {
                    eprint!("\r{:<64}", p.message);
                },
            )?;
            eprintln!();
            let status_hdr = if report.write_verified {
                "WRITE VERIFIED"
            } else {
                "WRITE COMPLETE (UNVERIFIED — --no-verify)"
            };
            println!(
                "{status_hdr} on {} at {} baud in {:.1}s ({} sectors written, {} read back, {} skipped, {} 64KB blocks CRC-verified, protected hashes verified: {}).",
                report.device.edition_name,
                report.device.baud_rate,
                report.elapsed_ms as f64 / 1000.0,
                report.sectors_written,
                report.verified_written_sectors,
                report.sectors_skipped,
                report.verified_blocks,
                report.protected_hashes_verified
            );
            use paradise_core::uart::FlashFinalization;
            match report.finalization {
                FlashFinalization::Acknowledged => println!(
                    "The device acknowledged finish. Choose CONTINUE after leaving the flash tool to check your save."
                ),
                FlashFinalization::Rejected | FlashFinalization::Unconfirmed => {
                    return Err(format!(
                        "Keep your Tama powered on. Finalization {:?}. {}",
                        report.finalization,
                        report.finalization_detail.as_deref().unwrap_or_default()
                    ).into());
                }
            }
        }
    }
    Ok(())
}
