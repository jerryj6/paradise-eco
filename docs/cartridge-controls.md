# Cartridge controls in Eco Studio

Open **Programs → PICO-8**, import a local cartridge or choose a sample, and expand **Controls** under its title. Choose a preset or change individual fields. Each cartridge has its own settings. Build again after changing a mapping. The maps travel with the resulting firmware image. The editor keeps them in memory until the page is closed or reloaded.

| Preset | Dial left / right | A | B | Click | A + B | Dial hold |
| --- | --- | --- | --- | --- | --- | --- |
| Platform | Left / Right | Up | O | X | Both actions | 6 frames |
| D-pad | Left / Right | Down | Up | O | Both actions | 6 frames |
| Six buttons | Left / Right | Up | O | X | Down | 4 frames |
| Swap O / X | Left / Right | Up | X | O | Both actions | 6 frames |

Each input can select a direction, O or X. Choosing Off disables that input. A+B can send the two ordinary actions together or substitute one action while both buttons are down. For games that need Up and O together, keep **Both actions**. Dial hold lasts 1–12 input updates including the initial turn. A new turn replaces the previous direction. C always opens pause. Select the current layout and press B to cycle through the cart map, Platform and D-pad. Relaunching restores the cart map.

## During play

Press C, turn the dial and press B or click to change the highlighted setting. C resumes play. The options last for the session.

- **FPS ON** shows the last frame rate estimate from the firmware timer. It can cover the top right of a game.
- **SKIP 1** runs two updates per draw in carts with an update function. Games may run faster. Turn it off for timing-sensitive play.
- **DIAL REV** swaps the two gameplay directions. **TAP DIAL** sends one input update per turn.
- **RESET CART** restarts the current game. **CART LIST** returns to the launcher.

In Orbit, collect the yellow star. Turn to change speed. Use O (B on Platform) to change lanes.

The editor flags unassigned buttons found in simple literal btn and btnp calls. Computed indices and other Lua constructs can escape detection. A successful compile does not establish gameplay compatibility.

## Verified configuration

The two original samples ran in the local Wave 3 Capybara probe. Orbit was assigned reversed turns and a two-frame hold. Button check used Six buttons. The probe called the linked control loader and mapper with simulated dial changes and GPIO masks, then verified six individual light responses in emulated panel memory. The editor test used simulated DOM elements. A Chromium test changed a sample mapping and exported the resulting firmware. A separate private cartridge ran for 125 simulated updates. Physical button timing and full gameplay remain unverified.

The CLI accepts one --p8-controls value per --p8-cart in order. The seven fields are the two dial directions, A, B, dial click, A+B and hold frames. Values 1 through 6 mean Left, Right, Up, Down, O and X. Zero means Off or Both actions for the chord. Omitting all maps retains legacy behavior.

Use the [audit environment](chipset-audit.md#reproduction) with the following commands to reproduce the mapped tests.

```sh
./target/release/paradise-eco patch "$BASE" -o "$OUT" --profile safe-max-v3 --no-compact --qol-balanced --qol-no-sitter-penalty --app-totp --app-pico8 --p8-cart dist/Orbit.p8.png --p8-cart dist/Buttons.p8 --p8-controls 2,1,6,5,3,0,2 --p8-controls 1,2,3,5,6,4,4 --json
CHECK_MAPS=1 node scripts/test_programs.mjs "$BASE" "$OUT"
node scripts/test_cart_editor.mjs "$BASE" "$OUT"
CHECK_MAPS=1 bash scripts/run_chipset_probe.sh "$OUT"
```

The standalone HTML, JS patcher and CLI produced identical images for the two-cart test. Payload SHA-256 was `19d2613ec98cc78d55a59371f658809968e5ad724f5d96b8bc814fb66dd37506`. HTML SHA-256 was `0484b62fd194637a815c63ceecfec5f9f343c92606fc42d220a825483b4395aa`.
