# Third-Party Notices & Attribution

`paradise-eco` is released under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** and contains **zero Bandai copyrighted ROMs, firmware dumps, sprites, fonts, or audio assets**.

## Upstream GPL-3.0 Components

- **`firmware/flashapp.bin` (`firmware/flashapp_src/`) and PAU1 / PDLO UART Flasher Protocol**
  - Upstream project: [mameise/Paramix-Studio](https://github.com/mameise/Paramix-Studio) v1.7.7 (`flash/src/`, `src/flash.js`)
  - Author: mameise (modified for Paradise Eco: English on-device UI graphics & `.` decimal voltage formatting; full corresponding C/Python source included in `firmware/flashapp_src/` and `firmware/build_flashapp.sh`)
  - License: GNU General Public License v3.0 or later (`GPL-3.0-or-later`)
  - Role in Paradise Eco: Loaded solely into volatile device PRAM via the Tamagotchi Paradise `CONNECTION → DOWNLOAD` screen to dump 16 MiB SPI flash images and perform CRC-verified delta sector writes without risking Boot Header or Save corruption.

## Clean-Room Components (Original)

- `firmware/eco_payload.c` and `firmware/eco_payload.bin` — 100% original position-independent ARMv7-M Thumb-2 power-management and stock-matched UI firmware payload (0 absolute relocations).
- `crates/paradise-core` & `web/engine-web.js` — Clean-room dynamic ARMv7-M signature resolver, Wave-3-safe DP-RLE8 ARC2 compactor, zero-index-shift 1–9 language/font pruner, and zero-brick invariant auditor.
- `web/` & `src-tauri/` — Original Bandai-inspired Gingham Pill Studio web/desktop GUI and vector logo (`web/assets/logo.svg`).

## Disclaimer

Tamagotchi and Tamagotchi Paradise are trademarks of Bandai Co., Ltd. This project is an independent, non-commercial community preservation and battery-optimization tool and is not affiliated with or endorsed by Bandai. Users must supply their own legally dumped firmware images.
