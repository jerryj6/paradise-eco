#!/bin/bash
set -eu
: "${CAPY_KEY:?Set CAPY_KEY to the local device key file}"
: "${DEPS:?Set DEPS to the Capybara release deps directory}"
export PATH="$HOME/.rustup/toolchains/1.90.0-aarch64-apple-darwin/bin:$PATH"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=$(find "$DEPS" -name 'libcapybara-*.rlib' | head -1)
if [ "${CHECK_SITTER:-}" = 1 ]; then
    rustc -C panic=abort --edition=2021 -O -L dependency="$DEPS" --extern capybara="$lib" scripts/sitter_probe.rs -o "$tmp/probe"
    "$tmp/probe" "$1"
    exit
fi
rustc -C panic=abort --edition=2021 -O -L dependency="$DEPS" --extern capybara="$lib" scripts/chipset_probe.rs -o "$tmp/probe"
offsets=$(python3 - <<'PY'
import json
m=json.load(open('firmware/eco_payload_meta.json'))
s={**m['exports'],**m['audit_offsets']}
print(*(s[k] for k in 'v2_send_lcd_cmd v2_dirty_sync_and_blit totp_vault_load totp_vault_save_flash p8_vm_load_cart p8_vm_tick_and_draw v2_apply_idle_timeouts v2_idle_dim_hook v2_adc_power_gate_hook p8_load_controls p8_map_input pico8_app_update totp_app_update v2_qol_tick_hook v2_bl_set v2_settings_draw_hook v2_dial_systick_hook eco_app_launch eco_app_sync v2_settings_switch_tail'.split()))
PY
)
"$tmp/probe" "$1" $offsets
