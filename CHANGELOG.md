# Changelog

All notable changes to **Paradise Eco** are documented in this file.

## [1.0.0] - 2026-12-02

### Added
- **Universal Zero-Brick Safe-Max-Save v3 Power Engine** across **Wave 1** (`Pink Land`, `Blue Water`, `Purple Sky`), **Wave 2** (`Jade Forest`, `Tropical`, `White Glacier`), and **Wave 3** (`Neon Planets`):
  - ARMv7-M Normal-Sleep `WFI` clock-gating across frame pacing, SPI DMA wait, and TE Loop-1 sync (`CPU 100% -> 19.7–26.2%`).
  - 32-strip dirty-bounding-box partial ST7735S LCD blits (`-76.7%` SPI0 DMA traffic) with full-window DMA guard.
  - True hardware SAR ADC power-gating (`93.3%` ADC hardware OFF duty cycle).
  - Direct P2.0/P2.1 single-LDR 1 kHz dial SysTick fast-path + MUTE `CT32B7` hard-stop audio SysTick.
  - Unused debug `UART0` shutdown (reclaiming 256 B SRAM scratch while keeping top-prong `UART1` 100% intact).
  - 32-byte `stmia.w` framebuffer clear burst acceleration and 1-DMA boot/wake LCD clear.
  - Dynamic auto-dim floor, ST7735S Hardware Idle Mode (`IDMON 0x39` / `IDMOFF 0x38`), and faster `<1 uA` DPD sleep tail.
- **Stock-Matched Fine Controls & Native ECO Menu:**
  - 16-step fine brightness (`4..316` wave-calibrated PWM duty), 11-step perceptual volume (`0..100%`), and native 4th `ECO` entry in `SETTINGS` with 5-row scrollable menu (`DIM`, `SLEEP`, `FLOOR`, `IDLE`, `FPS`).
- **Selective 1–9 Language & Zero-Index-Shift Font Pruner + Lossless ARC2 Compactor:**
  - Keep any non-empty subset of `JP, EN, FR, DE, PT, ES, IT, ZH, KO`; dropped slots are crash-safely aliased to the primary kept language (`0` extra bytes), and unreferenced font frames alias Frame 0 (`0` glyph-index shift).
  - Wave-3-safe DP-RLE8 sprite repacking + duplicate sprite deduplication + provably-zero `sec0` table stripping (`+1.16 to +1.37 MiB` reclaimed on Wave 2/3, giving `2.05–2.33 MiB` free before saves for Paramix Studio emulators and mods).
- **Tamagotchi MyLab (`128x160` Companion) Support:**
  - Auto-detects two-stage MyLab ROMs (`0x051000` boot ARC2 + `0x211000` 24-section main ARC2), losslessly compacts sprites/tables and prunes languages/fonts while preserving all 21 nested DLC packs (`sec[3..23]`), Bootloader, XIP, SD Loader, and saves (`0xCA0000+`) verbatim.
- **Triple Delivery Targets with 100% Byte-for-Byte Parity:**
  - Native desktop app (Tauri v2 / Rust) with native USB-UART (`460800` baud PDLO + PAU1, Delta Flash + Keep Saves).
  - Standalone CLI (`paradise-eco inspect / patch / ports / dump / flash`).
  - Zero-install Web App (GitHub Pages + 235 KB offline single-file `ParadiseEco-v1.0.0.html`) with Web Serial flashing.
