<div align="center">
  <img src="web/assets/logo.svg" width="84" height="84" alt="Paradise Eco logo">
  <h1>Paradise Eco</h1>
  <p><strong>Power optimizer, selective multi-language space compactor &amp; USB-UART flasher for Tamagotchi Paradise (Wave 1, 2, 3) and Tamagotchi MyLab.</strong></p>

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

The default Space Compactor leaves the power code and stock font glyphs in place. Dropped language slots use the primary kept language. Studio estimates available flash space for the loaded dump and settings.

| Profile | Behavior |
|---|---|
| **Space Compactor** | Compacts the resource archive and leaves firmware code in place. |
| **Stock Visuals** | Enables the Power Engine with stock visual timing and brightness policy. |
| **Safe-Max v3** | Enables the Power Engine, fine brightness and volume, and on-device ECO controls. Available ECO controls depend on the hardware wave. |

**Connection Fidelity** preserves the encoded character assets identified in the ROM. Start from your stock dump if the input was already compressed with Max. **Max Compaction** can also repack character bodies and mouths. Both modes preserve encoded eye assets. Full Playdate and breeding compatibility remains unverified.

**Prune Fonts** is optional. It removes glyph frames based on static text in the retained languages. Keep stock glyphs for coverage of player names, visitors, and DLC.

## Flashing and Saves

- Normal direct flashing compares the image's boot and loader regions with the connected device, then excludes those sectors from the write plan. Use your own device's dump as the input.
- Keep Saves excludes sectors from `0xD29000` on Paradise and `0xCA0000` on MyLab through the end of flash. On Paradise it also requires a recognized, matching edition family.
- Delta flashing compares sector CRCs. After writing, the flasher verifies the scanned region in blocks up to 64 KiB. Keep the device powered and connected until verification finishes.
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
