# Eco Studio v1.9.0 hardware audit

## RC6 checks on Neon

The 155,496-byte payload passed the local alignment and relocation checks. In Capybara we used a disposable copy of a device save, seeded the active sitter byte during startup, then drove the buttons. The scene changed from sitter (0x44) to Settings (0x3A). The test opened Programs, checked that ParaFocus remained visible across draws and backed out with C. It returned to 0x44 with care active and never entered the Lab (0x2A).

Stock firmware clears the framebuffer between draws. ParaFocus now repaints before Eco computes panel changes. ParaMedia rebuilds delta frames from a keyframe every four frames in new clips. ParaScreen uses an eight-color cache per 8 × 8 tile. The ARM tests clear the framebuffer before repeating draws. The device-side tests use simulated peripherals. The bundled ParaDocks and ParaKnob host scripts send demonstration data.

The six-cartridge run used the same save and a synthetic vault. GPIO and the stock accumulator drove launcher and vault selection through direct calls to the two update functions. A separate single-cart test initializes the released dial state without relying on launcher scrolling. Orbit passed the RGB565 and input check. The supplied Celeste cart ran 125 ticks. A separate 80-input run completed 1,920 simulation windows. Planet dimmed and entered sleep. These checks leave physical animation stability, UART behavior and panel timing open.

## RC5 checks on Neon

The linked ARM probe booted a disposable six-cart build with a private copy of a device save. It drove both directions on P2.0 and P2.1 through the dial hook and the Neon stock accumulator. Direct calls to the launcher and vault settings handlers verified ten moves in each list. Account data was synthetic. This checks the input path without reproducing human timing or natural navigation into both menus.

The probe checked FPS, frame skip, reversed turns and short holds. It also forced a displaced VM header and checked that play stopped. The FPS screenshot uses an injected value of 26 for readability. The display test disabled the simulated TE signal during a dirty bypass frame and verified return. Normal late frames now omit a redundant wait. DMA completion still depends on hardware. A lost DMA completion or a physical power problem remains outside these results.

The private save reached dim and sleep. A separate run completed 80 A/B/C inputs in 1,920 emulator instruction windows. Neither proves a physical crash is resolved.

## Earlier measurements

The original measurements cover the build before cartridge mapping. See [cartridge controls](cartridge-controls.md) for the newer build and test results.

**Software candidate for Neon Planets. Physical validation is open.** No device was connected or written. This audit used a private recovered Wave 3 image with a local save snapshot, the 44,596-byte ARM payload and the local Capybara release library. The emulator source was at a1551e1 with local CPU, battery ADC and display changes. Results apply to this setup. The measurements below refer to the earlier payload.


## v1.9.0-rc.4

- The browser fault test drops all five immediate read replies at 0xCB000. Reopening the same simulated port, negotiating down from 2 Mbps, matching the sector, checking the intermediate image by block CRC and hashing all protected regions let the original plan finish without a duplicate write. A changed save stopped the second run before the next write. This recovery needs a live tab and a responsive RAM flasher. It cannot resume a previously terminated operation. Desktop uses the speed selector and delays but lacks the browser port recovery.
- On the inspected Neon revision, stock code at 0x1000695A consumes the dial delta and clears it. The launcher and vault now sample the resulting position modulo 24. Capybara passed directed tests for both wrap directions, a six-cartridge list and account rename.
- Directed tests covered the 324 timeout configurations. Movement retained active pacing through the first dimmed frame at all three speeds. In a separate button-driven test the Planet screen dimmed at counter 120, requested sleep at 160 and reached the sleep scene.
- The Neon battery getter returns a cached value. The RAM flasher independently applies the conversion and signed filter at 0x10004DAA, using a fresh 128-sample window after one discarded conversion. The host test compared every 10-bit input against the stock integer math and exercised stale completion and timeout. Physical load, ADC behavior and sample history can still produce differences. Shutdown thresholds are unchanged.
- No physical UART, voltage, dial or crash-reproduction test was possible. The web walkthrough covered a patched-file upgrade, both editors, 320 px and desktop layouts, saved bytes and seven compression examples.

## v1.9.0-rc.3

**The intermittent physical crash remains unconfirmed.** These checks used a private Neon image in Capybara. There was no hardware flash, physical Download transfer or measurement of battery drain.

- With normal button input and no forced register state, the Planet screen entered panel idle at counter 120, requested sleep at 160 and reached the sleep scene. The older English build also slept in this scenario. The test cannot explain every report of missed sleep.
- Directed ARM checks covered 324 timing configurations and all three active rates. During sustained motion the bright screen stayed at the active rate for up to two seconds. The remaining idle interval rounded up by less than one 10 FPS frame. A pending sleep request took priority. The probe also tested an unexpected PWM increase during dimming and restoration on wake.
- A six-cart build passed dial rollover, both scroll limits, two input maps and test-account rename, rejection and readback. The launcher and vault screenshots came from direct calls to the compiled scene renderer with synthetic state. An extended direct runtime test of the supplied cartridge produced 947 distinct frame hashes in 1,000 ticks with an intact memory guard. The only black interval, ticks 53 through 82 inclusive, coincided with the 30-tick transition in the cartridge source. Full game compatibility remains open.
- Each of three runs exercised 80 button inputs over 1,920 emulator instruction budgets with no writes outside the save area. These runs covered the earlier English build, a full Deflate build and a still-image Deflate build. An instruction budget can end midway through an ARM instruction sequence. The direct-call harness now clears the interrupted Thumb IT state on entry and restores it on return. An earlier test failure came from skipping the first instruction of the injected function.
- For the same Smallest color setting and all languages, still-image Deflate produced a 9,768,296-byte archive versus 8,705,792 bytes for full Deflate. The C decoder agreed with zlib on 612 and 20,542 encoded frames respectively. The still-image run had zero Deflate frames in multi-frame sprites. Ordinary LZ4 calls no longer allocate the Deflate decoder's Huffman tables.
- The browser and CLI produced identical images with all eight care options, the vault, six cartridges, Smallest colors and still-image Deflate. The save region matched the source. All 141 preview frames matched the separate CLI builds at each of four color settings. On the reference image the Connection preview matched the stock 128 × 128 panel at RGB565 precision. Two emulator captures at the same input step showed 1,451 changed pixels on the Planet screen and zero in Connection.
- Chromium tested the GitHub-built offline file at widths of 320, 390 and 1,280 pixels. The walkthrough covered upgrading a backup, exporting a copy, changing cartridge controls, selecting compression and switching previews. GitHub and local builds used different PNG encodings for the Orbit sample. Its decoded pixels, source and compiled bytecode matched. The remaining HTML and scripts matched byte for byte.
- Boot tracing still found 42 unknown MMIO addresses and four reads at one off-map address. See the hardware limitations below. Panel brightness, DMA completion under a real fault, real sleep current and repeated physical wake cycles require a device.

With a default-timing adult Neon test image, run `CHECK_PLANET_IDLE=1 bash scripts/run_chipset_probe.sh "$OUT"` to observe dimming through sleep. For local scene captures, set `CAPTURE_DIR` to an existing private directory when running the six-cart probe. Files contain 128 × 128 little-endian RGB565 pixels. Run `python3 scripts/test_inflate.py "$STATIC" "$FULL"` on builds made with the two Deflate flags described in the README.

## v1.9.0-rc.2

The ARM probe checked a two-second panel-dim grace window while preserving the stock frame-pacing flag and inactivity counter. A pending sleep request took priority, and the panel completed two dim and wake cycles. The same probe verified that the paid sitter pass clears at midnight with a four-hour wake shift, and automatic booking resets at shifted midnight. A separate probe verified that the pass survives Travel Freeze on the same day and expires across December 31 to January 1.

The on-device vault rejected an all-space rename without changing its flash sector, then saved a trimmed name and preserved both accounts' other data. The six-cart launcher stopped at each end of the list, kept the selection in view, and handled dial counter rollover. The uploaded private cartridge rendered changing frames in 125 direct VM ticks. The 23:00 Download walkthrough again reached the connection screen and returned to the planet after canceling.

Chromium tests exercised the redesigned Studio at desktop, 390 px and 320 px widths. They covered connecting the serial chooser, firmware pairing, save export, cartridge controls, account-name editing, and switching compression previews. Reverse tabbing exposed a setting hidden under the sticky menu. The corrected layout kept that focus visible. The exported backup matched all 2,977,792 save bytes. The browser and CLI agreed on 141 image frames in each of the four compression modes, with transparency preserved.

## v1.9.0-rc.1

The new payload passed the same 324 timeout configurations and dirty-strip checks. Directed tests kept the inactivity counter unchanged during sustained motion. A pending sleep request took priority over motion, and the panel recovered over two dim and wake cycles. The simulated dial crossed its counter boundary while browsing six cartridges. The list held its viewport when scrolling back and stopped at the ends. The vault renamed an account, reloaded it, and preserved the other account data. The simulated nighttime menu reached Download and returned to the planet after canceling.

The virtual serial tests injected incomplete and late frames, a wrong reply length, interruptions, and a missing or rejected finish reply. On resume, the planner skipped the sector already written and kept the newer save bytes. A successful readback now has its own result if the device's final reply is missing. The RAM flasher sends its finish reply before drawing Done. During a write, reaching the last flash address no longer draws Done.

Flash Tool and ECO Settings now use the same display estimate for a given voltage. Flash Tool still samples the battery ADC directly, while ECO Settings uses the stock voltage routine. Those sources need a matched-load comparison with an external meter. The release candidate still needs physical checks for UART finish and C exit, actual bedtime transfer, LCD brightness and wake, gameplay timing, and sound. The emulator results below record the earlier audit and its boundaries.

## Release checks

The final 45,068-byte payload passed the mapped ARM probe. The boot trace recorded 124 register addresses, including 42 unknown addresses and one outside the map. See the [control tests and release checksums](cartridge-controls.md).

1. The bedtime test supplied 23:00 at the original sleep check on a recovered adult Neon save. Stock firmware opened the refusal screen (0x1B). The patched menu opened Connection (0x77), then Download (0x7B). C returned to the planet screen (0x1D). The test checked all nine row flags across both menus. It did not establish physical sleep persistence or complete a serial transfer.
2. The browser and CLI agreed on all 141 full-size frames in each of four color modes. Before the fix, 64, 198 and 237 pixels changed transparency in high quality, balanced and smallest modes. All four modes now preserve transparency on those frames.
3. The browser rebuilt a modified backup with a matching original. The exported save matched all 2,977,792 bytes. The desktop file test refused an existing name. The serial simulator preserved a newer live save and rejected a stale plan.
4. The private cartridge test showed black frames at samples 60, 70 and 80. Samples 90 through 120 showed changing images with 11 colors. This test used direct calls to the runtime. It did not establish level completion or sound support.

Run the following checks with the local files described under Reproduction. The bedtime sequence depends on the adult save and its starting screen.

```sh
CHECK_DOWNLOAD=1 BASELINE="$BASE" bash scripts/run_chipset_probe.sh "$OUT"
CHECK_DOWNLOAD=1 bash scripts/run_chipset_probe.sh "$OUT"
node scripts/test_upgrade.mjs "$BASE" "$OUT"
node scripts/test_previews.mjs "$BASE" "$LOSSLESS" "$HIFI" "$BALANCED" "$EXTREME"
```

The four comparison files use the CLI space-compactor profile with all languages and the corresponding color setting. Use a separate output file for each.

## What changed

- Orbit's old PNG carried valid data in nearly uniform navy pixels. The [generator](../scripts/build_orbit.mjs) now packages the original [Lua sample](../examples/Orbit.p8) with a visible label. Every one of the 32,800 encoded bytes matched the earlier PNG. The Studio thumbnail uses the cover, with a Lua indicator for text carts without sprites.
- Both patchers reject Programs outside the supported Wave 3 layout. PICO-8 requires the detected staging address 0x180013D0. The vault requires the flash entry points, RTC routine and clock buffer. The build synchronizes both patchers' hook offsets and web payload integrity checks.
- LCD command readiness has a shared 65,536-failed-poll budget across three waits. The transmit word stays in persistent scratch RAM. A failed wake command schedules another attempt. The budget bounds polling iterations, not elapsed time or blocking inside a stock routine.
- The vault starts empty. A failed read, bad checksum or failed write no longer falls back to sample credentials or reports a successful save. The code restores the caller's interrupt mask and checks all 512 written bytes. Both patchers check the 4 KiB sector at 0xD20000 even without preloaded accounts. PIN and time zone settings alone no longer seed a replacement vault. Preloading accounts can replace a live vault.
- Invalid dates and out-of-range UTC results show a clock error. A plausible but stale clock can still yield an incorrect code. The four-digit PIN provides limited local access control. Keep a separate recovery method and keep images containing accounts private.

## What Capybara skips or simplifies

The [register comparison](chipset-mmio.csv) records reads, writes and the first instruction address for every unknown or off-map address in the boot window. Both runs used 216 frame budgets of 400,000 instructions, pressing B at 120 and releasing at 126. This gives comparable instruction budgets, not equal wall time or identical frame progress. The baseline touched 132 distinct MMIO addresses, including 47 unknown. The candidate touched 124, including 42 unknown. All 42 were also present in the baseline. Five debug UART0 addresses disappeared, consistent with reclaiming UART0 scratch space. Both made four off-map reads at 0x00010004 from PC 0x486A. The purpose of those reads remains unresolved. The register counts exclude the later directed probes.

| Area | Local source and observed behavior | Remaining physical check |
| --- | --- | --- |
| Display SPI and panel | In emulator/mmu/mod.rs, unknown reads default to zero. The display status address 0x4000E00C had 65,789 baseline reads and 250 candidate reads. Writes to 0x4000E01C feed the panel model directly. peripherals/display.rs tracks 0x38/0x39 as a flag and records RGB565 pixels. | Check the real panel after cold boot, dim and wake. Compare busy, data/command, transfer end and tearing-effect timing. Counts alone do not measure power or latency. |
| Timer and backlight | 0x40002000 and 0x40003000 pages include unmodeled timer accesses. The generic timer dispatch starts at 0x40040000. The payload calls stock timer configuration and apply functions. Its CT2 macro definitions alone do not perform I/O. | Sweep all 16 levels and dim floors under bright and low ambient light. Measure duty, flicker and restoration after sleep. A correct framebuffer cannot establish panel brightness. |
| DMA, CPU and interrupts | peripherals/dma.rs finishes transfers immediately. cpu/thumb16.rs consumes WFI as a one-step hint in the tested path. cpu/thumb32.rs consumes barrier hints without cache or ordering effects. A separate idle telemetry helper exists. | Confirm interrupt wake, DMA completion and bus contention under audio and full-screen updates. A permanently busy DMA, stopped tick or blocked stock TE wait can hang. Reusing an in-flight framebuffer is unsafe without a proven hardware abort sequence. |
| Flash and XIP | peripherals/flashctl.rs clears command and DMA busy state immediately. mmu/mod.rs copies bytes directly. peripherals/xip.rs translates addresses. These paths cannot establish NOR erase completion, program timing, wear, brownout behavior or XIP stalls during writes. | Check the actual flash part, erase granularity, latency, XIP resumption, watchdog margin, and full readback on a backed-up test unit. A single-sector erase followed by a write is vulnerable to power loss. |
| Battery ADC and power | The page named WDT routes 0x4003A004 to peripherals/adc_pile.rs. It clears the start bit on read, schedules IRQ 9 and uses a configurable sample with a 20,000-cycle cadence. This is distinct from the general ADC. The clock-switch routine is stubbed with PLL retained. | Measure battery thresholds, first sample after suspension, conversion delay, low-voltage behavior and current draw. No battery-life estimate follows from these tests. |
| Clock and sleep | peripherals/snsys.rs moves the comparator on early button wake. Machine::reveil_materiel resets the emulated core. In rc.2 the panel-grace decision uses the stock frame counter and leaves the sleep-pacing flag alone. | Check real RTC drift, early button wake, midnight rollover, deep sleep, long idle in Programs and wake during sound. |
| GPIO, audio and UART | The boot trace includes unknown accesses on pages 0x40008000, 0x40009000, 0x4000F000 and GPIO 0x40018000–0x4001A000. GPIO samples and buzzer register changes do not reproduce contact bounce, speaker load or serial noise. | Test dial reversals, simultaneous buttons, audio at every level, current transients and UART1 transfers. The separate MyLab card interception in Machine::step is outside this Neon test. |
| SRAM and game workload | The VM uses a shared 16 KiB decompression area. A compile-time size check and 32 bytes immediately beyond the region passed the Orbit run. The framebuffer was at 0x18013AAA. | Stress concurrent asset loads, interrupts, stack high-water marks, repeated launcher transitions and complex carts. The probe cannot establish exclusive ownership of shared RAM in every scene. |

## Checks on this build

- The ARM payload linked identically at two bases and passed the alignment scan. The native CLI, web engine and scripts embedded in the standalone HTML produced the same 16 MiB image. All seven ROM safety flags passed. The embedded scripts ran in Node. A live browser interaction and a full menu walkthrough on this exact revision remain open.
- The [ARM probe](../scripts/chipset_probe.rs) booted the firmware and then called linked routines directly. The original Orbit sample's yellow ball, playfield and background matched in SRAM and panel VRAM over five input frames. The probe checked 324 timeout combinations, 32 dirty strips, motion hold, two panel idle cycles, ADC suspension and restart, and all three SPI waits with injected stalls. DMA completed after release from 100,000 injected busy responses.
- Directed vault tests covered an erased vault, failed read, failed erase, failed write, false-success readback, save and reload, damaged CRC, unchanged interrupt mask and unchanged flash outside the sector. The probe uses temporary SRAM for a test vault after Orbit. It does not simulate a power cut or the UI allocator.
- The calendar test compared 149,136 cases with Python UTC conversion, then exercised invalid dates and the final representable 32-bit second. All 17 Rust tests and the web flash mock suite passed. The earlier compacted and lossy builds were not rerun in this audit.

## Reproduction

Use local private files. Set CAPY_KEY to the key file path and DEPS to the release dependency directory for the matching Capybara build. BASE points to a clean Neon image with a blank vault sector. OUT is a new private path. These commands do not access a serial device.

```sh
export PATH="$HOME/.rustup/toolchains/1.90.0-aarch64-apple-darwin/bin:$PATH"
bash firmware/build_payload.sh
node scripts/build_single_html.mjs
cargo build --offline --release -p paradise-cli
cargo test --offline --release -p paradise-core -p paradise-cli
node scripts/test_web_flash.mjs
python3 scripts/test_vault_clock.py
./target/release/paradise-eco patch "$BASE" -o "$OUT" --profile safe-max-v3 --no-compact --qol-balanced --qol-no-sitter-penalty --app-totp --app-pico8 --p8-cart dist/Orbit.p8.png --json
node scripts/test_programs.mjs "$BASE" "$OUT"
BASELINE="$BASE" bash scripts/run_chipset_probe.sh "$OUT"
bash scripts/run_chipset_probe.sh "$OUT"
```

Payload SHA-256 `13c6c842723fabc85eea0594e3d222b6c90b594b91b75604069098d8dea1b100`. Standalone HTML SHA-256 `db72d9a1e4c8897d18dcb9266bc2829fda88ef8d9e002a1e84b0e94c15be8a74`. The private test output SHA-256 was `e249c4d3421a7d18d7a6bdeb1fff796589fd5a37a347530cec02a3bd5fc0fda7` and depends on the input save.
