# Changelog

All notable changes to **Paradise Eco** are documented in this file.

## [2.0.0]

- Remember a matching original ROM locally. Studio reopens it on startup and pairs it automatically when opening a backup from the same device.
- Check the device and install in two actions. Studio verifies a full local recovery copy and offers a download.
- Refresh changed blocks when making recovery copies. Desktop verifies the snapshot against live flash before writing.
- Preserve live pet progress and the device’s 2FA vault during repeat updates. An export uses the save from the source file shown in Studio.
- Recover from stalled final readback in the browser by reconnecting at compatibility speed and repeating verification.

## [1.9.0-rc.6]

- Hold the dial during sitter care on supported Neon firmware to open Settings. Press C at the top level to return to care.
- Install 13 optional programs from Studio or the CLI. Both builders validate TAD1 and PMV1 imports. Extra flash saves stay disabled.
- Redraw the timer, clips and streamed tiles after the native framebuffer clears.
- Compare matched gameplay captures at four color settings. Studio checks each frame against its captured checksum.

## [1.9.0-rc.5]

- Studio enables the vault with one switch. Enter accounts, time zone and PIN on the Tama.
- Compare complete Neon scenes and the Connection menu. Studio ranks color changes after drawing the foreground.
- Orbit has two lanes, stars and a score. Press C in PICO-8 for an FPS counter, frame skipping and dial options.
- Late frames skip a redundant display wait. Neon bypass scenes have a timeout for the display sync signal. The cartridge runtime stops on exhausted execution budgets or a displaced VM header. Physical crashes remain under investigation.

## [1.9.0-rc.4]

- Studio starts at 460,800 baud. You can choose a faster limit before connecting. The browser displays serial errors and recovered reads.
- After an acknowledged sector write, Studio waits 25 ms before checking the bytes. The browser can recover an exhausted read by reopening the same port, confirming 460,800 baud and checking the whole intermediate image and protected data before proceeding. A disconnected adapter, changed data or failed recovery stops the update.
- Studio has separate cartridge and vault editors. Switch games without losing their controls. You can rename accounts and match the device offset to the computer’s current whole-hour UTC offset.
- The Neon launcher and vault now read the dial position across turns. Sustained motion can run at the selected speed after dimming. Flash Tool uses Neon’s battery conversion and smoothing.

## [1.9.0-rc.3]

This prerelease targets the reported animation slowdowns and missed dimming. The intermittent crash on physical hardware remains open. Keep a full backup and a separate recovery method for 2FA.

- Bright animations keep the active frame rate during the short dimming delay. The sleep timer keeps counting.
- The cartridge list, pause menu and vault use menu lettering from your own firmware when space permits. The launcher keeps the selection visible, and you can edit account names on the Tama.
- Storage shows the Neon Connection menu, three of the largest color changes and three everyday backgrounds side by side with the original. Use the thumbnails to switch examples.
- Extra compression starts with still images. Include animations and fonts only if you need more space. The CLI offers `--deflate-static-only` alongside the existing `--deflate-sprites`.

## [1.9.0-rc.2]

- Studio uses a Paradise-inspired menu frame, selection states, and progress panels throughout the desktop and mobile workflows. The new Studio emblem also appears in the desktop app icons.
- Keyboard focus stays visible while tabbing back through settings under the sticky menu.
- Motion can delay the panel dim by up to two seconds while the sleep countdown continues at its usual pace.
- Account names entered on the Tama are trimmed. An empty rename keeps the saved account and leaves the editor open.
- A prepaid sitter pass expires at calendar midnight. Automatic booking continues to follow the shifted care schedule.

## [1.9.0-rc.1]

- Studio has a new layout for firmware, settings, and the build, with access to the build from narrow screens.
- The browser, desktop, and CLI distinguish flash verification from the device’s finish reply. Readback retries read again without erasing the sector. A fresh backup check can skip sectors that already match after an interruption.
- Dial scrolling stops at the ends of lists, and the cartridge browser keeps rows in view as you move back. Edit account names on the Tama or in Studio. The vault saves a time zone change after confirmation.
- Motion can briefly delay auto-dim while the stock inactivity counter keeps running. Flash Tool and ECO Settings share a battery percentage estimate. Their voltage measurements still use their own hardware paths.
- Studio pairs your latest Eco backup with the matching original firmware. A device update keeps your current save.
- The tested Neon Planets revision supports Connection → Download at bedtime through the ECO menu patch. Physical testing remains open.
- Storage compares original and compressed graphics. Solid colors now stay separate from the transparent palette entry.
- Programs adds per-cartridge controls, two sample cartridges and optional two-factor codes. The hardware audit lists remaining emulator limits.

## [1.6.0] Web Studio

- Added Max Mods with all eight Paradise options and the ECO menu. Existing archives can remain byte-identical, including previously compressed assets.
- Updated wake and sitter handling, clock rollover behavior and the settings controls.
- Added a fresh live backup for every preflight, browser file verification, stale device checks, payload-first writes, immediate sector checks and full readback.
- Added synthetic UART fault tests. Physical boot, sleep, multiplayer and save behavior still require device testing.

## [1.5.1]

- **Critical Real-Hardware Fix (Alignment HardFault):** Removed the `stmia.w` 32-byte framebuffer clear burst (`fb_clear_rgb` / `fb_layer0` / `fb_layer1`). Bandai's framebuffer pointer on Wave 2 (`0x1801438A`) and Wave 3 (`0x18013AAA`) is 2-byte aligned (`addr % 4 == 2`), where real ARMv7-M Cortex-M3 silicon unconditionally raises an alignment `UsageFault -> HardFault` on `STM.W` (first triggered at the end of the boot logo fade-out). Bandai's native unaligned-safe `str` loops are now preserved untouched, and `build_payload.sh` enforces a zero-`LDM`/`STM` gate on `eco_payload.bin`.
- **Critical Web Studio Fix:** Removed a stale `qolDefaultsWord(opts)` reference in `createSpaceAnalyzer().compute()` in `web/engine-web.js` that threw a `ReferenceError` during live UART dumps.
- **Testmode Recovery Fix:** Tightened `setup_bl_mov3_sites` in both Rust and JS to only patch `movs r0, #3` immediately preceding `bl fn_bl_set` (`co - 2`), preventing corruption of `PSID_TESTMODE` (`0x1006318c`) where `r0 = 3` is spilled to the stack for an SPI flash read.
- **Real-Silicon Hardening:** Disabled unverified 12 MHz IHRC Data-SRAM clock switching (`eco_sram_clk_switch`) and `AHBCLKEN` bit 12 register gating in `eco_payload.c` until verified on physical hardware; retains Bandai's verified `REG_SAR_ADC_CMD` (`0x4003A004`) bit 15 hardware power-gating and stock 96 MHz PLL.

## [1.5.0]

- Add a modular Paradise Quality-of-Life suite (`eco_payload.c` v9) with individual pre-flash toggles in Web Studio and the CLI (`--qol-*`), backed by dynamic Wave 1/2/3 symbol resolution across Rust and JS:
  - **Wake Catch-Up Fix**: prevents the one-shot morning care-miss spike triggered on wakeup.
  - **Auto Tama Sitter (`SETTINGS -> ECO`)**: adds on-device `SITTER (OFF / 300G / FREE)` control, optional **Same-Day Sitter Day-Pass** (`0G` re-booking on the same day after the first paid booking), and optional **No Sitter Happiness Penalty** toggle.
  - **Sleep-In Wake Shift (`SETTINGS -> ECO`)**: adds on-device `WAKE (STOCK / +1H..+4H)` shifting daytime wake/sleep schedule without altering the RTC clock.
  - **Care-Call Alert Volume (`SETTINGS -> ECO`)**: adds on-device `ALERT (OFF / 10%..100%)` matching regular Fine Sound's 11-step `fine_vol_lut[11]` curve independently of main `SOUND` volume.
  - **Travel Freeze & Care/Battery HUD (`SETTINGS -> ECO`)**: adds on-device `FREEZE (OFF / ON)` plus read-only `BATT`, `MISS`, and `FUEL` telemetry inside Bandai's native `SETTINGS -> ECO` menu.
- Rewrite plain-English explanations across Sections 2 and 3 of Web Studio and refresh `--qol-*` CLI documentation.

## [1.4.0]

- Derive the save boundary from the live device and input image. Reject unknown or mismatched layouts in normal mode and compare protected boot and loader bytes before writing. The CLI provides explicit recovery mode.
- Check applet reply status throughout flashing. Request the Web Serial port on click and keep the active UART dialog open through verification.
- Update the RAM-only flasher applet to Paramix Studio v1.7.7 and implement its fast protocol in the browser and native paths: 921600 baud negotiation with 460800 baud fallback, batched 64 KiB reads, 16-sector CRC comparisons, and single-exchange sector writes when supported.
- Use composite-frame records to identify and preserve encoded eye assets. Default to Connection Fidelity and require an untouched dump to recover character assets from a previously Max-compressed archive.
- Make font pruning opt-in. Combine the glyph sets of shared fonts and preserve assets with untracked uses.
- Keep slow-clock timing on a failed clock restore and cleanly suspend and restart an interrupted ADC sample.
- Preserve stock visual policy in Stock Visuals, require the Power Engine for fine controls, and show the ECO controls supported on Wave 1.
- Default to Space Compactor with stock glyphs and power code. Studio keeps MyLab export-only.

## [1.1.0] - 2026-12-02

### Added
- **Full Tamagotchi MyLab (`128×160` Companion) Safe-Max-Save v3 Power Engine & Fine UI:**
  - Dynamic ARMv7-M signature resolver (`resolve_mylab_symbols` in both Rust `paradise-core` and JS `web/engine-web.js`) for MyLab Main XIP (`0x111000..0x211000`, mapped to VA `0x10000000`).
  - Universal PIC payload (`eco_payload.bin` v4, 5,028 B, 0 relocations) extended with `FEAT_MYLAB`: `128×160` 32×5-row dirty-strip partial LCD blits, `60 Hz` native tick pacing (`20/15/12 FPS` active + `10 FPS` idle, bypass bit `0x04`), `0..100` hardware-calibrated 16-step brightness LUT, 11-step perceptual volume (`CT32B7` MUTE hard-stop), 93.3%-OFF SAR ADC hardware power-gating, TE Loop-1 `WFI`, 1-DMA boot/wake clear, 40 KB `stmia.w` clear bursts, debug `UART0` shutdown, dynamic auto-dim floor + ST7735S `IDMON 0x39`, and a native 5th Settings entry (`DISPLAY`) showing all 5 ECO rows (`DIM / SLEEP / FLOOR / IDLE / FPS`) simultaneously without scrolling on `128×160`.
  - Collision-free save persistence using unused flash-backed save word `save_base + 0x34` (`0x180006A8`) while preserving live flags in `save_base + 0x0C[6:5]`.
  - Strict MyLab Zero-Brick Audit verifying 0 bytes modified in Stage-1 Bootloader + Boot ARC2 (`0x000000..0x111000`), secondary 4 KB block (`0x198000..0x199000`), 60 KB SD Loader / `.tamastate` module (`0x1AE000..0x1BD000`), stock BL LUT, and Save Area (`0xCA0000+`).
  - Verified 21/21 byte-for-byte Rust CLI == JS Web Engine SHA-256 parity across all 7 real ROMs (`Land`, `Water`, `Sky`, `Tropical`, `Glacier`, `Neon Planets`, and `MyLab`).

### Fixed
- Corrected register order (`r0 = pixel32, r1 = fb_ptr`) in `build_fill_fb_helper` (`stmia.w r1!, {r2-r9}`) and `build_layer0_trampoline` across Paradise Wave 1/2/3 and MyLab.
- Corrected `cbz r0` target offset (`0x08 0xB1`) in `build_dma_lcd_clear_helper` so DMA completion lands cleanly on `pop {r7, pc}`.
- Ensured `web/engine-web.js` always clones input via `new Uint8Array(origRom)` so Node.js `Buffer` callers never share memory with the output buffer.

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
