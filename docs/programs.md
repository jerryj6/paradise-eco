# Programs on Neon Planets

Enable **Power saving** and **ECO menu and fine controls** in Studio on the supported Neon Planets revision. Select the apps you want, update the Tama, then open **Settings → Programs**. Hold the dial during Tama Sitter to reach Settings. Press C at the top of Settings to return to sitter care.

| Program | First use | Data and limits |
|---|---|---|
| 2FA Vault | Add accounts on the Tama and compare a code against an existing authenticator. Match the clock and UTC offset first. | Up to eight accounts. The PIN locks the app’s UI. Keep independent recovery codes and treat full device backups as sensitive. |
| PICO-8 | Add a local `.p8` or `.p8.png` file. Set the controls for that cart. Press C during play to reach video and input settings. | Up to 16 carts and subject to code space. Cartridge audio, parts of Lua and some PICO-8 APIs are unavailable. The FPS display measures the device loop. |
| ParaFocus | Turn the dial to adjust the interval before starting. A starts or pauses, B changes the preset or advances the active phase. | The countdown lasts for the session. |
| TamAnki | Use the starter deck or import a TAD1 file. Turn the dial or press a button to reveal the answer and grade it with A or B. | Session progress. Exit and reboot do not save reviews. |
| Paracade | Pick a game with the dial and follow its on-device controls. | 36 entries. Scores last for the session. |
| ParaMedia | Use a demo or select a PMV1 clip. Press A to pause, B for speed, and turn the dial to seek. | Silent video. Clip size shares code space with carts and decks. |
| TamaBeat | Turn the dial to pick a step. A toggles the step, dial click changes tracks, and B changes the preset. | 16 steps and four tracks. The pattern lasts for the session. |
| ParaMorse | Press B to change between free keying and practice. Tap or hold A in free keying. | Uses the Tama speaker. |
| BattLab | Press A to run a sweep and B to change views. | Uses the stock voltage reading. Resistance depends on the entered load. Probe readings need a calibrated meter for comparison. |
| ThermoDrift | Press B to set a new baseline. A switches the optional warm-up load. | Measures oscillator drift. Temperature estimates require reference calibration. |
| ParaChirp | Turn the dial to choose a packet, press A to send it and record the sound. | Decode a mono 16-bit PCM WAV with `host/parachirp_rx.py`. Match its `--sym-ms` setting to the selected speed. |
| ParaScreen | Start the screen streaming companion and press B to toggle the HUD. | 128 × 128 with up to eight RGB565 colors per 8 × 8 tile on the Tama. Actual frame rate depends on image changes and the connection. |
| ParaDocks | Start the dashboard companion. Use `--music` for Music metadata on macOS. | Live CPU, memory, time and host battery when available. Optional album art comes from a local file. |
| ParaKnob | Start the macOS volume companion. Use `--control-volume` to enable dial adjustment and click to mute. | Defaults to read-only. The host sends volume and mute state. The meter needs a host that supplies audio levels. |
| TamaMine | Turn to the test view and press A for the known vector. Use mock mode first when pairing a computer. | The host verifies candidates before reporting them. Pool acceptance requires a Stratum host response. |

## Prepare decks and clips

Run the commands from the repository directory, then select the output beside the program in Studio.

```sh
python3 host/tamanki_import.py deck.tsv -o my-deck.tad1
python3 host/paramedia_pack.py clip.gif -o my-clip.pmv1 --fps 10
```

Programs use guarded allocations from the stock heap. The per-app compile-time budget is 16 KiB before guards. The largest free heap block varies as the stock firmware runs. Studio lists the exact installed bank sizes under **Build → Storage breakdown**. The vault has its own reserved sector. Resource archive space and executable space have separate limits.

## Connect a computer

Use a 3.3 V TTL UART adapter. Match the Paradise pads as in the [flashing guide](../README.md#update-your-tama). Connect ground to ground, cross adapter TX to Tama RX and adapter RX to Tama TX, and leave the adapter’s power pin disconnected. Close Studio’s serial connection first. Launch the program on the Tama and replace the example port with your adapter’s port.

```sh
python3 -m venv .host-venv
source .host-venv/bin/activate
python3 -m pip install pyserial Pillow psutil mss

python3 host/parascreen_host.py --port /dev/cu.usbserial-0001 --mode region --region 0,0,320,320
python3 host/paradocks_host.py --port /dev/cu.usbserial-0001
python3 host/paraknob_host.py --port /dev/cu.usbserial-0001
python3 host/tamamine_bridge.py --port /dev/cu.usbserial-0001 --mode mock
```

Launch one companion at a time. Start with 460,800 baud if your adapter or wiring is unreliable. ParaScreen opens at 460,800 and negotiates higher rates. Grant screen capture permission if requested. ParaDocks accepts `--demo` for explicitly labeled example data and `--album-art cover.png` for a user-selected image. ParaKnob accepts `--step` from 1 through 20 when volume control is enabled. TamaMine has separate mock, Stratum and regtest modes. Use the mock link for commissioning and check `--help` before supplying any service credentials.
