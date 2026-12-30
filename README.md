<div align="center">
  <img src="web/assets/logo.svg" width="84" height="84" alt="Paradise Eco logo">
  <h1>Paradise Eco</h1>
  <p><strong>Power optimizer, Quality-of-Life mods, selective multi-language space compactor &amp; USB-UART flasher for Tamagotchi Paradise (Wave 1, 2, 3) and Tamagotchi MyLab.</strong></p>

  <p>
    <img src="https://img.shields.io/github/v/release/jerryj6/paradise-eco?style=flat-square&color=E6009E&label=Release" alt="Release">
    <img src="https://img.shields.io/github/actions/workflow/status/jerryj6/paradise-eco/ci.yml?style=flat-square&label=CI" alt="CI">
    <img src="https://img.shields.io/badge/License-GPL--3.0--or--later-0F7A51?style=flat-square" alt="License: GPL-3.0-or-later">
    <img src="https://img.shields.io/badge/Hardware-Wave%201%20%7C%202%20%7C%203%20%7C%20MyLab-4886BC?style=flat-square" alt="Supported Hardware">
  </p>

</div>

## Quick Start

1. Open the [Web Studio](https://jerryj6.github.io/paradise-eco/) or download the desktop app or standalone HTML from [Releases](https://github.com/jerryj6/paradise-eco/releases).
2. Load your own 16 MiB Paradise or MyLab dump. Studio can also read a connected unit in download mode through a 3.3 V USB-UART adapter. Browser UART requires Chrome or Edge with Web Serial.
3. Choose your languages and build a `.bin`. Export it for Paramix Studio or ParaLab, or use Studio to flash a supported Paradise unit. MyLab builds can be exported from Studio.

Studio initially preserves the existing archive and language slots. Select a preset or individual changes before building. Dropped language slots use the primary kept language. Studio estimates available flash space for the loaded dump and settings.

| Profile | Behavior |
|---|---|
| **Max Mods** | Enables Safe-Max v3, the ECO menu and all eight Paradise QoL options. Preserves existing assets, fonts and language slots, including any prior compression. |
| **Space Compactor** | Compacts the resource archive and leaves firmware code in place. |
| **Stock Visuals** | Enables the Power Engine with stock visual timing and brightness policy. |
| **Safe-Max v3** | Enables the Power Engine, fine brightness and volume, and on-device ECO controls. Available ECO controls depend on the hardware wave. |

**Connection Fidelity** preserves the encoded character assets identified in the ROM. Start from your stock dump if the input was already compressed with Max. **Max Compaction** can also repack character bodies and mouths. Both modes preserve encoded eye assets. Full Playdate and breeding compatibility remains unverified.

**Prune Fonts** is optional. It removes glyph frames based on static text in the retained languages. Keep stock glyphs for coverage of player names, visitors, and DLC.

## Quality of Life (Paradise Wave 1, 2, 3)

Studio enables Morning Catch-Up with Auto Sitter because bookings can fail without it. When using the CLI, pair `--qol-auto-sitter` with `--qol-wake-fix`. The **Recommended 7** preset and `--qol-balanced` include both. Menu-backed options are adjusted directly on the device inside Bandai's native **`SETTINGS -> ECO`** menu and persist across battery pulls and reboots.

| Feature | CLI Flag | On-Device (`SETTINGS -> ECO`) | What It Does |
|---|---|---|---|
| **Wake Catch-Up Fix** | `--qol-wake-fix` | Automatic | Blocks Bandai's `EM_REQ_WAKE` retroactive `06:00` catch-up care-miss spike on wakeup. |
| **Auto Tama Sitter** | `--qol-auto-sitter` | `SITTER` (`OFF` / `300G` / `FREE`) | Automatically calls Tama Sitter if morning care is missed before care errors stack up. |
| **Same-Day Sitter Day-Pass** | `--qol-day-pass` | Automatic | Caps Tama Sitter fees at `300 GP` once per calendar day so cancelling and re-booking later costs `0G`. |
| **Sleep-In Schedule** | `--qol-wake-shift` | `WAKE` (`STOCK` / `+1H..+4H`) | Shifts the pet's daytime wake/sleep schedule later without changing the real-time clock. |
| **No Sitter Penalty** | `--qol-no-sitter-penalty` | Automatic | Removes the `-5` happiness penalty when Tama Sitter times out at `19:00`. |
| **Care-Call Alert Volume** | `--qol-alert-volume` | `ALERT` (`OFF`, `10%..100%`) | 11-step care-call volume matching Fine Sound (`fine_vol_lut[11]`), independent of main `SOUND` volume. |
| **Care &amp; Battery HUD** | `--qol-telemetry-hud` | `BATT`, `MISS`, `FUEL` | Read-only live battery (% and voltage), care-miss count, and bio-fuel level inside `SETTINGS -> ECO`. |
| **Travel Freeze** | `--qol-travel-freeze` | `FREEZE` (`OFF` / `ON`) | Pauses all pet stat decay when needed without removing batteries. |

<p align="center">
  <img src="docs/screenshots/app-main.png" width="760" alt="Paradise Eco Studio Quality of Life pre-flash controls">
</p>

## Flashing and Saves

- Normal direct flashing compares the image's boot and loader regions with the connected device, then excludes those sectors from the write plan. Use your own device's dump as the input.
- Keep Saves excludes sectors from `0xD29000` on Paradise and `0xCA0000` on MyLab through the end of flash. On Paradise it also requires a recognized, matching edition family.
- In Web Studio, use **Dump Live via UART**, choose a preset, then run **Preflight & Backup**. Save the full 16 MiB download and reopen it in step 2. Studio checks its SHA-256. If live data has changed, take a fresh dump and rebuild.
- Check the sector counts before choosing **Flash Verified Plan**. Max Mods should show zero asset sectors. Studio rereads the whole chip before writing, checks each changed sector immediately, verifies protected regions and compares the full final image. Keep power and USB connected throughout.
- A successful readback confirms the bytes. Boot, Continue and save persistence still need a physical test. An interrupted erase or an incompatible firmware image may require external recovery. Keep the original backup separately.
- The embedded Paramix Studio v1.7.7 RAM flasher starts at 460800 baud, can negotiate 921600 baud with compatible adapters, and uses batched 64 KiB reads, 16-sector CRC comparisons, and single-exchange sector writes when the applet reports support. Older applet capabilities fall back to the checked two-step write path.
- The CLI exposes `flash --recovery` for intentionally restoring protected boot sectors from a trusted device backup. Use `--overwrite-saves` only when you intend to replace saves. Direct MyLab flashing has been exercised on virtual UART. Physical MyLab flashing remains unverified.

<details>
<summary>USB-UART wiring</summary>
<p align="center">
  <img src="docs/screenshots/app-uart-dialog.png" width="760" alt="Paradise USB-UART pinout and download mode">
</p>
</details>

## CLI

```bash
paradise-eco inspect stock.bin
paradise-eco patch stock.bin -o compact.bin --keep-langs EN,ZH
paradise-eco patch stock.bin -o eco.bin --profile safe-max-v3 --keep-langs JP,EN
paradise-eco patch stock.bin -o qol.bin --profile safe-max-v3 --keep-langs EN --qol-balanced
paradise-eco patch stock.bin -o custom.bin --profile safe-max-v3 --qol-auto-sitter --qol-day-pass --qol-wake-shift --qol-alert-volume
paradise-eco patch stock.bin -o max.bin --max-compaction

paradise-eco ports
paradise-eco dump --port /dev/cu.usbserial-0001 -o my_backup.bin
paradise-eco flash --port /dev/cu.usbserial-0001 compact.bin
```

## Build From Source

```bash
cargo test --locked --release -p paradise-core -p paradise-cli
cargo build --locked --release -p paradise-cli
cargo build --locked --release -p paradise-eco-desktop
node scripts/build_single_html.mjs
bash firmware/build_payload.sh
```

The payload build requires Clang and the Rust toolchain's linker.

## License & Clean-Room Notice

Licensed under **GNU General Public License v3.0 or later** ([`LICENSE`](LICENSE)).  
This repository contains **zero Bandai ROMs, sprites, fonts, or audio assets**. See [`NOTICE.md`](NOTICE.md) for upstream GPL-3.0 attribution (`flashapp.bin` and PAU1/PDLO protocol from [Paramix Studio](https://github.com/mameise/Paramix-Studio)).
