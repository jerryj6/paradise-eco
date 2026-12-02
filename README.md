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

  <p>
    <a href="#quick-start">Quick Start</a> ·
    <a href="#verified-benchmarks">Benchmarks</a> ·
    <a href="#supported-hardware--space-savings">Space Savings</a> ·
    <a href="#pairing-with-paramix-studio--snc73410-clock--sleep">Paramix Studio &amp; Clock Scaling</a> ·
    <a href="#safety-guarantees">Safety</a> ·
    <a href="#cli-reference">CLI</a> ·
    <a href="NOTICE.md">Clean-Room Notice</a>
  </p>
</div>

---

## What It Does

**Paradise Eco** takes your own legally dumped 16 MiB Tamagotchi Paradise (or MyLab) `.bin` ROM — or dumps it live over a 3.3V USB-UART cable — and builds a verified, battery-optimized ROM that:

1. **Extends AAA battery life by ~3.5×–5× in daily care** via ARMv7-M Normal-Sleep `WFI` clock-gating, 32-strip dirty-rect partial ST7735S LCD blits (`-76.7%` SPI0 DMA), true 93.3%-OFF SAR ADC analog + `AHBCLKEN` bit 12 digital clock-gating, **SRAM-stub `12 MHz IHRC` dimmed-idle clock scaling** (PLL+XTAL off → `~1.6 mA` MCU draw with `750 Hz` `CT32B2` anti-flicker PWM rescaling), fast 1 kHz SysTick callbacks, unused debug `UART0` shutdown, dynamic auto-dim floor, and ST7735S Hardware Idle Mode (`IDMON 0x39`).
2. **Upgrades on-device settings in Bandai's native aesthetic** with **16-step fine brightness** (`4..316` wave-calibrated PWM on Paradise, `4..100` hardware-calibrated PWM on MyLab), **11-step perceptual volume** (`0..100%` with `CT32B7` hard-stop on MUTE), and a native **`ECO`** / **`DISPLAY`** power menu inside `SETTINGS` (`DIM`, `SLEEP`, `FLOOR`, `IDLE`, `FPS` — all 5 rows shown simultaneously without scrolling on MyLab's `128×160` display!).
3. **Reclaims `+1.06 to +2.42 MiB` of flash space** (leaving **`3.31 MiB` free before saves on Wave 3** via native `0x08` LZ4 packing, **`2.31 MiB` free on Wave 2**, **`6.07 MiB` free on Wave 1**, and **`3.33 MiB` free on MyLab** — ideal for installing emulators and mods in **Paramix Studio** or **ParaLab**):
   - **Live Exact Dynamic Flash Size Bar:** Inspects the dropped ROM (`Wave 1/2/3/MyLab`), warms exact per-sprite compaction metrics in the background without blocking the UI, and updates both ARC2 space (`+0 B` discrepancy vs final output) and XIP code slack live as you toggle profiles, Power/UI hooks, Wave-3 LZ4, dead fonts, or languages.
   - Keep **any 1–9 languages** (`JP, EN, FR, DE, PT, ES, IT, ZH, KO`); dropped language slots alias cleanly to your primary kept language (`0` extra bytes, crash-proof on existing saves).
   - **Zero-index-shift dead font glyph pruning** aliases unreferenced CJK/unused frames to Frame 0 (blank space) with **0 glyph-ID shifting**.
   - **Wave-3 Native `0x08` LZ4 + Lossless ARC2 Compaction:** Packs eligible Wave-3 RLE8 sprites into Bandai's native `0x08` LZ4 codec (`+1.31 MiB` on Neon Planets with eye-sprite lengths preserved verbatim for Playdate compatibility; toggleable with `--no-wave3-char-lz4`), plus DP-RLE8 packing, duplicate sprite & LZ4-frame dedup, and provably-zero `sec0` table stripping.
4. **Flashes directly via USB-UART (`460800` baud)** with **Delta-Only writes**, **Keep Saves (`0xD29000+`)**, and **post-write 64 KB CRC-32 verification** — or exports a clean 16 MiB `.bin` for **Paramix Studio** / **ParaLab**.

---

## Quick Start

Choose whichever workflow fits you best — **all three produce 100% byte-for-byte identical output (verified matching SHA-256 across Wave 1, Wave 2, Wave 3, and MyLab)**:

| Delivery | Best For | Install / Run |
|---|---|---|
| **Offline Single-File HTML** (`ParadiseEco-v1.3.0.html`) | Zero install, Chrome/Edge Web Serial flashing | Download from [Releases](https://github.com/jerryj6/paradise-eco/releases) and double-click (or use the [Live Web Studio](https://jerryj6.github.io/paradise-eco/)) |
| **Native Desktop App** (Tauri v2 / Rust) | macOS / Windows / Linux native UART flashing | Download `.dmg` / `.msi` / `.AppImage` from [Releases](https://github.com/jerryj6/paradise-eco/releases) |
| **CLI** (`paradise-eco`) | Scripting, batch patching, headless UART | `cargo build --release --bin paradise-eco` |

### 3-Step Workflow

1. **Drop** your 16 MiB `.bin` ROM (or click **Dump Live via UART** while holding `A + B` on the Paradise download screen).
2. **Pick** your profile (`Safe-Max v3`, `Stock Visuals`, or `Space Only`) and click the languages you want to keep (`EN` by default, or click `Select All` to toggle all 9 on/off).
3. **Click** **Build & Save Patched .bin** (compatible with Paramix Studio / ParaLab) or **Flash Directly to Paradise (Keep Saves)**.

<details>
<summary>View USB-UART Wiring &amp; Direct Flash Dialog</summary>
<p align="center">
  <img src="docs/screenshots/app-uart-dialog.png" width="760" alt="Paradise Eco USB-UART Connection &amp; Direct Flash Modal">
</p>
</details>

---

## Verified Benchmarks

Measured in bare-metal ARM Cortex-M4 cycle-accurate emulation (`capybara` `power_bench`) on **Wave 3 (`Neon Planets`, EN-only + Safe-Max v3)**:

| Scenario | Metric | Stock Firmware | Paradise Eco v3 | Improvement |
|---|---|---:|---:|---|
| **Cold Boot (3.0s)** | Active CPU Duty | `100.0%` | **`19.7%`** | **-80.3% CPU** (`100.00%` pixel match) |
| **Cold Boot (3.0s)** | LCD SPI DMA Frames | `50` frames | **`10`** frames | **-80.0% DMA** |
| **Active Play (10.0s)** | Active CPU Duty | `100.0%` | **`24.1%`** | **-75.9% CPU** (`99.78%` pixel match) |
| **Active Play (10.0s)** | LCD SPI0 DMA Bytes | `6,592 KB` | **`1,548 KB`** | **-76.7% SPI0 traffic** |
| **Active Play (10.0s)** | SAR ADC Hardware ON | `99.4%` (`206` IRQs) | **`6.7%`** (`7` IRQs) | **-93.3% ADC HW power** |
| **Idle → `<1 µA` DPD (36s)** | Overall CPU Duty | `86.7%` | **`8.4%`** | **-90.3% CPU** |
| **Idle → `<1 µA` DPD (36s)** | Backlight Integral | `984.6` | **`283.5`** | **-71.2% BL energy** (instant exact wake restore) |
| **120s Multi-Cycle Soak** | Faults / Halts | `0` | **`0`** (`87,888` WFIs) | **0 HardFault / 0 Undef / 0 Halt** |

---

## Supported Hardware & Space Savings

Verified across **all 7 real stock ROMs** (exact 70/70 symbol parity on Wave 3, 100% JS/Rust SHA-256 parity and exact 0-byte Space Analyzer match across all 4 hardware families):

| Hardware Family | Editions Tested | Power Engine + ECO UI | Stock Free (Before Saves) | Compacted Free (`ALL 9`) | Compacted Free (`JP + EN`) | Compacted Free (`EN Only`) |
|---|---|---:|---:|---:|---:|---:|
| **Wave 1** | Pink Land, Blue Water, Purple Sky | Full XIP-entry WFI + 32-strip + ADC + UI | `5.00 MiB` | `5.84 MiB` (`+852 KB`) | `6.06 MiB` (`+1,074 KB`) | **`6.07 MiB` (`+1,088 KB`)** |
| **Wave 2** | Tropical, White Glacier *(+ Jade Forest)* | Full Safe-Max v3 + IDMON + ECO UI | `0.96 MiB` | `2.04 MiB` (`+1,104 KB`) | `2.29 MiB` (`+1,361 KB`) | **`2.31 MiB` (`+1,378 KB`)** |
| **Wave 3** | Neon Planets | Full Safe-Max v3 + IDMON + ECO UI + `0x08` LZ4 | `0.88 MiB` | `3.00 MiB` (`+2,159 KB`) | `3.29 MiB` (`+2,456 KB`) | **`3.31 MiB` (`+2,477 KB`)** |
| **MyLab** | Tamagotchi MyLab (`128×160`) | Full Safe-Max v3 (`60 Hz` / 32×5 strips / `0..100` BL / 5-row UI) + 24-section ARC2 | `2.21 MiB` | `3.07 MiB` (`+879 KB`) | `3.31 MiB` (`+1,124 KB`) | **`3.33 MiB` (`+1,140 KB`)** |

---

## Pairing with Paramix Studio & SNC73410 Clock / Sleep

Because **Paradise Eco** reclaims **`+1.06 to +2.42 MiB`** of flash before the save partition (`3.31 MiB` free on Wave 3, `2.31 MiB` on Wave 2, `6.07 MiB` on Wave 1, `3.33 MiB` on MyLab), you can feed the output `.bin` straight into [**Paramix Studio**](https://github.com/mameise/Paramix-Studio) to install additional virtual pet firmware emulators (`TamaEmu` for Plus Color / iD L / P's / 4U, `T18Emu` for Meets / On, `T7Emu` for Tama-Go / Friends, `V1Emu`/`V3Emu` for P1/P2/Connection/Digimon) and homebrew/console emulators (Game Boy / GBC, Pokémon mini, Arduboy, DOOM, Wolfenstein 3D) alongside your optimized Paradise ROM.

### How Paradise Eco Combines `12 MHz IHRC` Dimmed-Idle, `AHBCLKEN` Gating, and `<1 µA` DPD

Hardware work in [**Paramix Studio**](https://github.com/mameise/Paramix-Studio) (`emu/src/emu/eco.h`, `emu/src/emu/hw.c`, `t7/src/app/main.c`) confirmed two SNC73410 clock/sleep regimes on real devices:
- **`12 MHz IHRC` with HXTAL+PLL OFF (`SYS_CLKCFG 0x4500000C = 0`, `OSC_CTRL` bits 15 & 4 cleared → `~1.6 mA` vs `~9–12 mA` at `96 MHz`):** Enabled in **Paradise Eco v1.2.0** during dimmed-idle in `IDLE = MAX` mode using a 104-byte zero-literal-pool routine executed from reclaimed Data SRAM (`0x1801xxxx`), paired with `SYST_RVR` rescaling (`11999` → exact `1 ms` tick), `CT32B2` `MR3/MR1` rescaling (keeps backlight PWM at flicker-free `750 Hz`), and automatic instant `96 MHz` wake on keypress, sound (`CT32B7`), link bypass, battery ADC check, or before DPD. Also gates `AHBCLKEN` (`0x45000100`) bit 12 in lockstep with SAR ADC analog power-down.
- **SRAM-Retaining Deep Sleep (`PMU_CTRL 0x45000300 |= 2`, `DSLEEP_EN` → `~0.4 mA`):** Paramix Studio's emulators use `DSLEEP_EN` because their emulated guest clocks must keep ticking with the screen off. Stock Paradise/MyLab instead enters full **`DPD` (`PMU_CTRL = 1`, `<1 µA` — 400× lower than `DSLEEP_EN`)** after `8.5s` (`6s–30s` configurable in the on-device ECO menu), and `Paradise Eco` avoids `SYS_AHBCP` scaling during active play so `CT32B7` buzzer pitch, `SPI0` LCD DMA, and `UART1` top-prong link stay 100% untouched.

---

## Safety Guarantees

Every build runs an automated post-patch **Safety Invariant Audit** before a single byte is written to disk or UART:

- **Boot Header (`0x000000..0x001000`) & MyLab Stage-1 Bootloader + Boot ARC2 (`0x000000..0x111000`)**: 0 bytes modified.
- **Encrypted 64 KB PRAM (`0x001000..0x011000`) & MyLab Secondary Block (`0x198000..0x199000`)**: 0 bytes modified — no LDO undervolting, no PLL overclocking, no `SLEEPDEEP`, no external SPI flash `0xB9` deep power-down.
- **DPD Header (`0x110000..0x111000`) & MyLab 60 KB SD Loader / `.tamastate` Module (`0x1AE000..0x1BD000`)**: 0 bytes modified.
- **Upper Flash / Pet Saves (`0xD29000..0x1000000`, MyLab `0xCA0000+`)**: 0 bytes modified.
- **Stock Backlight LUT & Top-Prong `UART1` (`0x4000B000`)**: 100% intact so USB-UART recovery and flashing always work.
- **ARC2 Byte-Sum Checksum**: Re-parsed and verified after every compaction (with all 21 MyLab nested DLC packs preserved verbatim).

---

## CLI Reference

```bash
# Inspect any 16 MiB Paradise or MyLab ROM (Wave 1/2/3/MyLab auto-detect)
paradise-eco inspect stock.bin

# Patch with Safe-Max-Save v3 + keep JP & EN only
paradise-eco patch stock.bin -o optimized.bin --profile safe-max-v3 --keep-langs JP,EN

# Patch Wave 3 keeping character sprites in RLE8 (for Wave 1/2 Playdate compatibility)
paradise-eco patch stock.bin -o optimized.bin --profile safe-max-v3 --no-wave3-char-lz4 --keep-langs EN

# Patch with Stock Visuals (no ECO UI changes) + keep ALL 9 languages
paradise-eco patch stock.bin -o stock_vis.bin --profile stock-visuals --keep-langs ALL

# Space Compactor only (0 XIP code changes) + keep EN & ZH
paradise-eco patch stock.bin -o compact.bin --profile space-compactor --keep-langs EN,ZH

# List USB-UART serial ports, dump live ROM, or delta-flash preserving saves
paradise-eco ports
paradise-eco dump --port /dev/cu.usbserial-0001 -o my_backup.bin
paradise-eco flash --port /dev/cu.usbserial-0001 optimized.bin
```

---

## Building From Source

```bash
# 1. Build & test Rust core + CLI
cargo test -p paradise-core -p paradise-cli --release
cargo build --release --bin paradise-eco

# 2. Build 281 KB standalone offline HTML bundle
node scripts/build_single_html.mjs

# 3. Build native Tauri v2 desktop binary
cargo build --release -p paradise-eco-desktop

# Optional: rebuild position-independent ARMv7-M firmware payload (requires clang + rust-lld)
./firmware/build_payload.sh
```

---

## License & Clean-Room Notice

Licensed under **GNU General Public License v3.0 or later** ([`LICENSE`](LICENSE)).  
This repository contains **zero Bandai ROMs, sprites, fonts, or audio assets**. See [`NOTICE.md`](NOTICE.md) for upstream GPL-3.0 attribution (`flashapp.bin` and PAU1/PDLO protocol from [Paramix Studio](https://github.com/mameise/Paramix-Studio)).
