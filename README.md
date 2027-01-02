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

## Open your file

[Open Studio](https://jerryj6.github.io/paradise-eco/) or [download the desktop app or standalone HTML](https://github.com/jerryj6/paradise-eco/releases).

1. Open your own 16 MiB Paradise or MyLab file. **Read from Tama** copies a connected Paradise over a 3.3 V USB-UART adapter. Browser transfers require Chrome or Edge with Web Serial.
2. If you already use Eco, open your latest full backup first. Select **Choose original .bin** and open the original firmware from the same Tama. Studio checks the edition, boot data and device data. It copies the backup’s save into a new working copy. You need to select your settings and cartridges again.
3. Choose **Save new firmware** to export a separate file for Paramix Studio or ParaLab. The desktop app refuses to overwrite an existing file. Use a new filename when your browser asks where to save.
4. Choose **Prepare device update** to write to a supported Paradise. Studio keeps the current save on the device, even when the input file contains an older save. Studio supports file export only for MyLab.

Keep both original files. Studio needs original firmware because a previous build may have removed graphics or languages. It cannot recover them from a modified backup alone. Two-factor accounts occupy a separate region. Keep a separate recovery method.

## Choose settings

Studio starts with the original graphics and languages. The first three presets enable graphics compression.

| Preset | Effect |
|---|---|
| Power and ECO | Adds power saving, fine controls and the ECO menu. Available controls depend on the firmware. |
| Original display | Keeps the original display timing and brightness policy. It enables power saving and resets colors to lossless. |
| Storage only | Compresses the resource archive. It turns off power saving and the ECO menu. |
| All care options | Enables power saving, the ECO menu and all eight care options. It keeps the original graphics, fonts and languages. |

Disabling the ECO menu also disables Programs and the care options that require it.

### Download at bedtime

Enable **Power saving** and **ECO menu and fine controls** on the supported Neon Planets revision. Look for the nighttime Download note under the second option. After installation, press A on the Planet screen. Choose **Connection → Download**. Confirm **Download**. Press C to go back.

The patch uses the original bedtime check. It leaves the other Connection choices disabled while the pet sleeps. The emulator reached Download at a simulated 11 p.m. Physical sleep and data transfers still need testing. The first installation uses your existing firmware’s rules.

### Open Settings during sitter care

On the supported Neon Planets revision, enable **Power saving** and **ECO menu and fine controls**. While the sitter is active, hold the dial until Settings opens. Select **Programs** to launch an installed app. Back out of the app and its menu, then press C at the top of Settings to return directly to the sitter. A short dial click still requests pickup.

### Install programs

In **Programs**, turn on the apps you want. The 13 additional switches default to off. ParaFocus runs a timer, TamAnki reviews flashcards, Paracade offers 36 games and ParaMedia plays short clips. TamaBeat and ParaMorse use the speaker. BattLab, ThermoDrift, ParaChirp and TamaMine are experimental hardware tools. ParaKnob, ParaScreen and ParaDocks have [computer companions](host/). ParaScreen keeps eight colors per 8 × 8 tile to fit the device memory.

Use [the deck importer](host/tamanki_import.py) for TAD1 files and [the clip packer](host/paramedia_pack.py) for PMV1 files. Select the resulting file under its program in Studio. These files share space with cartridges. The larger program runtime reduces available cartridge space even with the switches off. Flashcard progress and arcade scores are temporary. Both extra flash save addresses stay disabled.

For a local CLI build, use `paradise-eco patch original.bin -o new.bin --profile safe-max-v3 --app-v2-suite`. Add `--app-totp --app-pico8 --p8-cart dist/Orbit.p8.png` for the full sitter test configuration. With a local device key and Capybara release dependencies, run `CHECK_SITTER=1 bash scripts/run_chipset_probe.sh new.bin`. This test seeds the sitter flag in emulated memory during startup and uses button input after the sitter appears. Physical operation remains unverified.

### Compare graphics

In **Storage**, enable **Compress graphics** and choose a color setting. Studio checks 12 full 128 × 128 gameplay captures from Capybara on the supported Neon revision. Each pair shows the same moment in the original and selected builds. Studio decodes the recordings with your local graphics and omits frames that fail their reference checksum.

Select a thumbnail to compare up to three of the largest changes across different scenes, followed by everyday gameplay and menus. The ranking uses the sum of squared RGB differences. The count above the images tells you how many pixels changed.

For smooth playback, leave **Extra lossless compression** off. If you need space, try it on still images first (`--deflate-static-only`). **Include animations and fonts** (`--deflate-sprites`) saves more space but can slow down some scenes. Both options preserve the colors selected above.

Keep character compression off for playdates. Solo compression can repack bodies, mouths and eyes. Physical playdate and breeding compatibility still need testing. If you remove languages, omitted slots use the primary retained language. Removing unused letters can hide names, visitor text and downloaded content.

## Programs in v1.9.0

Programs require a supported Wave 3 Neon Planets firmware layout and the native ECO menu. Other editions retain their existing patch options.

- **Experimental PICO-8 runtime.** Import your own local .p8 or .p8.png files, or try Orbit and Button Check. Set [individual cartridge controls](docs/cartridge-controls.md) for the dial, buttons, A+B and dial hold. Press C for the pause menu. Switch layouts, show FPS, skip draws, reverse the dial or shorten its hold. A successful import does not guarantee complete game, audio or timing support.
- **Optional TOTP vault.** Enable it in Studio. Set your time zone, PIN and accounts on the device. Select an account, press B and select Rename. Turn the dial to choose a character, press B to set it and click the dial to save. Keep a separate recovery method. PIN protection is limited, and a power interruption during a save can erase the vault. Preloading accounts with the CLI can replace existing ones. Never share a backup or firmware image containing personal accounts.
- **Power and display.** In ECO, set DIM earlier than SLEEP. SKIP means the selected dim time falls at or after sleep. A FLOOR setting of OFF leaves the backlight unchanged. On Neon, sustained motion or sound can keep the display bright for up to two extra seconds while the sleep countdown continues. LCD command polling is bounded. See the [hardware audit](docs/chipset-audit.md) for remaining DMA, flash and physical-device risks.

Back up the unit before flashing. These Programs features have emulator coverage and still need physical testing.

## Pet care on Paradise Waves 1–3

The automatic sitter requires the morning fix. Studio enables both together. When using the CLI, pair `--qol-auto-sitter` with `--qol-wake-fix`. The **Use seven options** preset and `--qol-balanced` include both. Menu-backed options are adjusted directly on the device inside Bandai's native **`SETTINGS -> ECO`** menu and persist across battery pulls and reboots.

| Feature | CLI flag | Device menu (`SETTINGS -> ECO`) | Effect |
|---|---|---|---|
| **Morning fix** | `--qol-wake-fix` | Automatic | Blocks Bandai's `EM_REQ_WAKE` retroactive `06:00` catch-up care-miss spike on wakeup. |
| **Automatic sitter** | `--qol-auto-sitter` | `SITTER` (`OFF` / `300G` / `FREE`) | Automatically calls Tama Sitter if morning care is missed before care errors stack up. |
| **Sitter day pass** | `--qol-day-pass` | Automatic | Caps Tama Sitter fees at `300 GP` once per calendar day so canceling and re-booking later costs `0G`. |
| **Later bedtime and wake time** | `--qol-wake-shift` | `WAKE` (`STOCK` / `+1H..+4H`) | Shifts the pet's daytime wake/sleep schedule later without changing the real-time clock. |
| **Skip the late pickup penalty** | `--qol-no-sitter-penalty` | Automatic | Removes the `-5` happiness penalty when Tama Sitter times out at `19:00`. |
| **Care alert volume** | `--qol-alert-volume` | `ALERT` (`OFF`, `10%..100%`) | 11-step care-call volume matching Fine Sound (`fine_vol_lut[11]`), independent of main `SOUND` volume. |
| **Battery and care details** | `--qol-telemetry-hud` | `BATT`, `MISS`, `FUEL` | Read-only live battery (% and voltage), care-miss count, and bio-fuel level inside `SETTINGS -> ECO`. |
| **Pause care while traveling** | `--qol-travel-freeze` | `FREEZE` (`OFF` / `ON`) | Pauses all pet stat decay when needed without removing batteries. |

<p align="center">
  <img src="docs/screenshots/app-main.png" width="760" alt="Studio file selection and power settings">
</p>

## Update your Tama

- Normal direct flashing compares the image's boot and loader regions with the connected device, then excludes those sectors from the write plan. Use your own device's dump as the input.
- Keep Saves excludes sectors from `0xD29000` on Paradise and `0xCA0000` on MyLab through the end of flash. On Paradise it also requires a recognized, matching edition family.
- Choose **Prepare device update**. Run **Back up and check**. Save the full 16 MiB backup. In the browser, reopen the backup in step 2. Studio checks its SHA-256. If live data has changed, take a fresh dump and rebuild.
- Check the sector counts before choosing **Write firmware**. Moving from a compressed build to original graphics can change asset sectors. Studio rereads the whole chip before writing, checks each changed sector immediately, verifies protected regions and compares the full final image. Keep power and USB connected throughout.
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

## Build from source

```bash
bash firmware/build_payload.sh
node scripts/build_single_html.mjs
cargo test --locked --release -p paradise-core -p paradise-cli
cargo build --locked --release -p paradise-cli
cargo build --locked --release -p paradise-eco-desktop
```

The payload build requires Clang and the Rust toolchain's linker.

## License and attribution

Licensed under **GNU General Public License v3.0 or later** ([`LICENSE`](LICENSE)).  
This repository contains **zero Bandai ROMs, sprites, fonts, or audio assets**. See [`NOTICE.md`](NOTICE.md) for upstream GPL-3.0 attribution (`flashapp.bin` and PAU1/PDLO protocol from [Paramix Studio](https://github.com/mameise/Paramix-Studio)).
