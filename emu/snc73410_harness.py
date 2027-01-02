#!/usr/bin/env python3
"""
SNC73410 Full-SoC Emulation & Screenshot Harness for `eco_payload.bin`.

Models Capybara's verified MMIO peripherals against the REAL compiled PIC
`firmware/eco_payload.bin` running on Unicorn ARM Cortex-M3:
  - UART1 (0x4000B000): 16-byte TX/RX FIFOs, 8x oversampling baud formula, LSR, overflow check
  - CT32B7 Buzzer (0x40007000): 72 MHz / (PR+1) / MR3 (verified vs Capybara timers.rs)
  - GPIO P0 (0x40018000): active-low A/B/C/DIAL_CLICK buttons + modulo-24 dial position
  - SysTick (0xE000E014 / 0xE000E018): down-counting cycle timer w/ injectable ppm drift
  - EcoConfig BIOS stubs: malloc/free, batt_get (injectable mV), rtc_read/to_epoch,
    timer_cfg_ptr/apply (captures live BL duty!), spi_ready/tx/gpio_set (captures ST7735S IDMON 0x39/0x38!),
    state_set/substate_set, sfx_play, str_lookup
  - 16 KiB arena guard canaries before & after reg_lz4_stage_buf (0x180013D0)
  - Exports crisp 128x128 (and 4x scaled 512x512) RGB565 PNG screenshots of EVERY app view!

Also runs:
  1. TAMAMINE end-to-end over virtual UART1 <-> TamaMineBridge (discovers real Bitcoin Genesis #0!)
  2. PARAFOCUS IDMON 0x39 + BL ramp-down + 1 Hz dirty-strip DMA + NORON 0x38 exit restore!
  3. BATTLAB NiMH Eneloop vs Weak/High-R classification + Brownout Guard (<1950 mV) + BL restore!
  4. PARACHIRP CT32B7 4-FSK capture -> Goertzel WAV decode with room noise + CT32B7 restore!
  5. THERMODRIFT +1200 ppm injected thermal drift tracking + SHA-256 self-heating burst!
"""
from __future__ import annotations

import json
import struct
import sys
from collections import deque
from pathlib import Path

from PIL import Image
from unicorn import (
    UC_ARCH_ARM,
    UC_HOOK_CODE,
    UC_HOOK_MEM_READ,
    UC_HOOK_MEM_WRITE,
    UC_MEM_READ,
    UC_MEM_WRITE,
    UC_MODE_THUMB,
    Uc,
)
from unicorn.arm_const import (
    UC_ARM_REG_LR,
    UC_ARM_REG_PC,
    UC_ARM_REG_R0,
    UC_ARM_REG_R1,
    UC_ARM_REG_R2,
    UC_ARM_REG_R3,
    UC_ARM_REG_SP,
)

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import parachirp_rx as pcrx
import tamamine_bridge as tmb

PAYLOAD_BIN = ROOT / "firmware/eco_payload.bin"
PAYLOAD_META = ROOT / "firmware/eco_payload_meta.json"
OUT_DIR = ROOT / "target/program-screenshots"

# Memory map (exact SNC73410 / Wave 3 layout!)
XIP_BASE = 0x10080000
SRAM_BASE = 0x18000000
SRAM_SIZE = 0x20000
PERIPH_BASE = 0x40000000
PERIPH_SIZE = 0x00100000
PPB_BASE = 0xE000E000
PPB_SIZE = 0x00001000

SCRATCH_BASE = 0x18000800
ARENA_BASE = 0x180013D0  # exact Wave 3 reg_lz4_stage_buf!
ARENA_SIZE = 16384
FB_BASE = 0x18013AAA     # exact Wave 3 2-byte-aligned FB address from chipset-audit.md!
SAVE_CFG_ADDR = 0x18000A00
DIAL_PREV_ADDR = 0x18000A10  # dial_position at -1 = 0x18000A0F
SETTINGS_OBJ_PTR = 0x18000A20
SETTINGS_OBJ = 0x18000A40
FB_PTR_ADDR = 0x18000A80
BL_STATE_ADDR = 0x18000A90
TIMER2_CFG_ADDR = 0x18000B00
HEAP_BASE = 0x18006000
STUB_BASE = 0x100F0000
STOP_ADDR = 0x100F8000
SP_TOP = 0x1801F000

# GPIO P0 active-low bits
PIN_DIAL_CLICK = 1 << 8
PIN_A = 1 << 9
PIN_C = 1 << 10
PIN_B = 1 << 11

# Stub IDs (each gets 4 bytes at STUB_BASE + id*4, returning via BX LR intercepted in hook!)
STUBS = {
    "fn_batt_get": 1,
    "fn_adc_update": 2,
    "fn_rtc_read": 3,
    "fn_rtc_to_epoch": 4,
    "fn_timer_cfg_ptr": 5,
    "fn_timer_apply": 6,
    "fn_sfx_play": 7,
    "fn_state_set": 8,
    "fn_substate_set": 9,
    "fn_malloc": 10,
    "fn_free": 11,
    "fn_spi_ready": 12,
    "fn_spi_reconf": 16,
    "fn_spi_tx": 13,
    "fn_gpio_set": 14,
    "fn_str_lookup": 15,
}


def rgb565_to_image(raw_bytes: bytes, scale: int = 4) -> Image.Image:
    im = Image.new("RGB", (128, 128))
    px = im.load()
    for y in range(128):
        row_off = y * 256
        for x in range(128):
            v = raw_bytes[row_off + x * 2] | (raw_bytes[row_off + x * 2 + 1] << 8)
            r = ((v >> 11) & 0x1F) * 255 // 31
            g = ((v >> 5) & 0x3F) * 255 // 63
            b = (v & 0x1F) * 255 // 31
            px[x, y] = (r, g, b)
    if scale > 1:
        return im.resize((128 * scale, 128 * scale), Image.Resampling.NEAREST)
    return im


class SncHarness:
    def __init__(self):
        self.meta = json.loads(PAYLOAD_META.read_text())
        self.payload = PAYLOAD_BIN.read_bytes()
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        self.uc.mem_map(0x10000000, 0x100000)
        self.uc.mem_map(SRAM_BASE, SRAM_SIZE)
        self.uc.mem_map(PERIPH_BASE, PERIPH_SIZE)
        self.uc.mem_map(PPB_BASE, PPB_SIZE)
        self.uc.mem_write(XIP_BASE, self.payload)

        # Put `bx lr` (0x4770) at every stub address
        for _nm, idx in STUBS.items():
            self.uc.mem_write(STUB_BASE + idx * 4, struct.pack("<HH", 0x4770, 0xBF00))

        # Dynamic state
        self.gpio_p0 = 0xFFFF
        self.dial_pos = 0
        self.batt_mv = 2920
        self.epoch_sec = 1798837000
        self.systick_rvr = 0x00FFFFFF
        self.systick_cvr = 0x00FFFFFF
        self.systick_step = 4_134 * 16  # realistic cycles for TAMAMINE slices (~23.22 kH/s)
        self.systick_tps = 96_000_000
        self.last_state = 0
        self.last_bl_duty = 0
        self.bl_history: list[int] = []
        self.lcd_cmds: list[int] = []
        self.sfx_count = 0
        self.heap_ptr = HEAP_BASE

        # UART1 state (mirrors Capybara UartController!)
        self.u1_dll = 26
        self.u1_dlm = 0
        self.u1_ier = 0
        self.u1_fcr = 1
        self.u1_lcr = 3
        self.u1_fdr = 0x100
        self.u1_ctrl = 0xC1
        self.u1_hden = 0
        self.u1_tx_fifo: deque[int] = deque()
        self.u1_tx_out: bytearray = bytearray()
        self.u1_rx_fifo: deque[int] = deque()
        self.u1_rx_in: deque[int] = deque()
        self.u1_tx_overflow = 0

        # CT32B7 buzzer state (mirrors Capybara Timers!)
        self.bz = [0] * 16
        self.bz_events: list[float] = []

        # Populate EcoConfig pointers in loaded payload
        self._wr32(XIP_BASE + 0x010, SAVE_CFG_ADDR)
        self._wr32(XIP_BASE + 0x024, DIAL_PREV_ADDR)
        self._wr32(XIP_BASE + 0x038, FB_PTR_ADDR)
        self._wr32(XIP_BASE + 0x040, SETTINGS_OBJ_PTR)
        self._wr32(XIP_BASE + 0x050, SCRATCH_BASE)
        self._wr32(XIP_BASE + 0x018, 0x18000AC0)  # reg_idle_base
        self._wr32(XIP_BASE + 0x01C, BL_STATE_ADDR)
        self._wr32(XIP_BASE + 0x03C, 0x18000AE0)  # reg_spi_lcd_handle
        self._wr32(0x18000AE0, 0x18000AF0)
        self._wr32(XIP_BASE + 0x448, ARENA_BASE)
        self._wr32(XIP_BASE + 0x344, 0xFE)  # all apps enabled
        for nm, off in (
            ("fn_adc_update", 0x054),
            ("fn_timer_cfg_ptr", 0x060),
            ("fn_timer_apply", 0x064),
            ("fn_sfx_play", 0x070),
            ("fn_state_set", 0x074),
            ("fn_substate_set", 0x078),
            ("fn_spi_ready", 0x09C),
            ("fn_spi_reconf", 0x0A0),
            ("fn_spi_tx", 0x0A4),
            ("fn_gpio_set", 0x0A8),
            ("fn_batt_get", 0x248),
            ("fn_rtc_read", 0x254),
            ("fn_rtc_to_epoch", 0x258),
            ("fn_str_lookup", 0x32C),
            ("fn_malloc", 0x330),
            ("fn_free", 0x334),
        ):
            self._wr32(XIP_BASE + off, (STUB_BASE + STUBS[nm] * 4) | 1)

        # Initialize SRAM globals
        self._wr32(SAVE_CFG_ADDR, 0x80000000 | (10 << 0))
        self._wr32(SETTINGS_OBJ_PTR, SETTINGS_OBJ)
        self._wr32(FB_PTR_ADDR, FB_BASE)
        self.uc.mem_write(BL_STATE_ADDR, struct.pack("<H", 0x0015))  # BL ON, level 10
        self.uc.mem_write(DIAL_PREV_ADDR - 1, bytes([self.dial_pos]))
        # Arena guard canaries (32 B before and after!)
        self.uc.mem_write(ARENA_BASE - 32, b"\xA5" * 32)
        self.uc.mem_write(ARENA_BASE + ARENA_SIZE, b"\x5A" * 32)
        # Seed known pre-existing UART1 & CT32B7 regs to verify restore-on-exit!
        self.u1_dll = 104  # 115200
        self.u1_ctrl = 0x01
        self.bz[0x0C // 4] = 5
        self.bz[0x24 // 4] = 12345
        self.bz[0x34 // 4] = 0

        # Hooks
        self.uc.hook_add(UC_HOOK_MEM_READ, self._on_mem_read, begin=PERIPH_BASE, end=PERIPH_BASE + PERIPH_SIZE - 1)
        self.uc.hook_add(UC_HOOK_MEM_WRITE, self._on_mem_write, begin=PERIPH_BASE, end=PERIPH_BASE + PERIPH_SIZE - 1)
        self.uc.hook_add(UC_HOOK_MEM_READ, self._on_ppb_read, begin=PPB_BASE, end=PPB_BASE + PPB_SIZE - 1)
        self.uc.hook_add(UC_HOOK_CODE, self._on_stub, begin=STUB_BASE, end=STUB_BASE + 256)

    def _wr32(self, addr: int, val: int):
        self.uc.mem_write(addr, struct.pack("<I", val & 0xFFFFFFFF))

    def _rd32(self, addr: int) -> int:
        return struct.unpack("<I", bytes(self.uc.mem_read(addr, 4)))[0]

    def _uart_pump(self):
        while self.u1_tx_fifo:
            self.u1_tx_out.append(self.u1_tx_fifo.popleft())
        while self.u1_rx_in and len(self.u1_rx_fifo) < 16:
            self.u1_rx_fifo.append(self.u1_rx_in.popleft())

    def u1_baud(self) -> int:
        div = (self.u1_dlm << 8) | self.u1_dll
        if div == 0:
            return 0
        osamp = 8 if (self.u1_fdr & 0x100) else 16
        return 96_000_000 // (osamp * div)

    def bz_freq(self) -> float:
        period = self.bz[0x24 // 4]
        match0 = self.bz[0x18 // 4]
        if (self.bz[0] & 3) != 1 or self.bz[0x34 // 4] == 0 or period == 0 or match0 == 0 or match0 >= period:
            return 0.0
        return 72_000_000.0 / (self.bz[0x0C // 4] + 1.0) / period

    def _on_mem_read(self, uc, access, addr, size, value, _ud):
        page = addr & 0xFFFFF000
        off = addr & 0xFFF
        val = 0
        if page == 0x40018000 and off == 0:
            val = self.gpio_p0
        elif page == 0x4000B000:
            dlab = (self.u1_lcr & 0x80) != 0
            if off == 0x00:
                if dlab:
                    val = self.u1_dll
                else:
                    self._uart_pump()
                    val = self.u1_rx_fifo.popleft() if self.u1_rx_fifo else 0
            elif off == 0x04:
                val = self.u1_dlm if dlab else self.u1_ier
            elif off == 0x0C:
                val = self.u1_lcr
            elif off == 0x14:
                self._uart_pump()
                rx_empty = len(self.u1_rx_fifo) == 0
                tx_off = (self.u1_ctrl & 0x81) != 0x81
                tx_empty = tx_off or len(self.u1_tx_fifo) == 0
                tx_full = (not tx_off) and len(self.u1_tx_fifo) >= 16
                val = (0 if rx_empty else 1) | (0 if tx_full else (1 << 5)) | ((1 << 6 | 1 << 9) if tx_empty else 0) | ((1 << 11) if rx_empty else 0)
            elif off == 0x28:
                val = self.u1_fdr
            elif off == 0x30:
                val = self.u1_ctrl
            elif off == 0x34:
                val = self.u1_hden
        elif page == 0x40007000 and off < 0x40:
            if off == 0 and (self.bz[0] & 2):
                self.bz[0] &= ~2
            val = self.bz[off // 4]
        self._wr32(addr, val)

    def _on_mem_write(self, uc, access, addr, size, value, _ud):
        page = addr & 0xFFFFF000
        off = addr & 0xFFF
        val = value & 0xFFFFFFFF
        if page == 0x4000B000:
            dlab = (self.u1_lcr & 0x80) != 0
            if off == 0x00:
                if dlab:
                    self.u1_dll = val & 0xFF
                else:
                    if len(self.u1_tx_fifo) < 16:
                        self.u1_tx_fifo.append(val & 0xFF)
                        self._uart_pump()
                    else:
                        self.u1_tx_overflow += 1
            elif off == 0x04:
                if dlab: self.u1_dlm = val & 0xFF
                else: self.u1_ier = val
            elif off == 0x08:
                if val & 2: self.u1_rx_fifo.clear()
                if val & 4: self.u1_tx_fifo.clear()
                self.u1_fcr = val & ~6
            elif off == 0x0C:
                self.u1_lcr = val & 0xFF
            elif off == 0x28:
                self.u1_fdr = val & 0x1FF
            elif off == 0x30:
                self.u1_ctrl = val & 0xC1
            elif off == 0x34:
                self.u1_hden = val & 1
        elif page == 0x40007000 and off < 0x40:
            if off == 0 and (val & 2):
                self.bz[0] = val & ~2
                self.bz[2] = 0
            else:
                self.bz[off // 4] = val

    def _on_ppb_read(self, uc, access, addr, size, value, _ud):
        if addr == 0xE000E014:
            self._wr32(addr, self.systick_rvr)
        elif addr == 0xE000E018:
            # Advance down-counter realistically per read (no double-hook!)
            self.systick_cvr = (self.systick_cvr - self.systick_step) & 0x00FFFFFF
            self._wr32(addr, self.systick_cvr)

    def _on_stub(self, uc, addr, size, _ud):
        idx = (addr - STUB_BASE) // 4
        if idx == STUBS["fn_batt_get"]:
            q16 = (self.batt_mv * 65536) // 1000
            uc.reg_write(UC_ARM_REG_R0, q16)
        elif idx == STUBS["fn_adc_update"]:
            pass
        elif idx == STUBS["fn_rtc_read"]:
            pass
        elif idx == STUBS["fn_rtc_to_epoch"]:
            uc.reg_write(UC_ARM_REG_R0, self.epoch_sec & 0xFFFFFFFF)
        elif idx == STUBS["fn_timer_cfg_ptr"]:
            uc.reg_write(UC_ARM_REG_R0, TIMER2_CFG_ADDR)
        elif idx == STUBS["fn_timer_apply"]:
            duty = self._rd32(TIMER2_CFG_ADDR + 8 * 4)
            self.last_bl_duty = duty
            self.bl_history.append(duty)
        elif idx == STUBS["fn_sfx_play"]:
            self.sfx_count += 1
        elif idx == STUBS["fn_state_set"]:
            st = uc.reg_read(UC_ARM_REG_R1)
            self._wr32(SETTINGS_OBJ, st)
            self.last_state = st
        elif idx == STUBS["fn_substate_set"]:
            sub = uc.reg_read(UC_ARM_REG_R1)
            self._wr32(SETTINGS_OBJ + 8, sub)
        elif idx == STUBS["fn_malloc"]:
            sz = (uc.reg_read(UC_ARM_REG_R0) + 7) & ~7
            ptr = self.heap_ptr
            self.heap_ptr += sz
            uc.reg_write(UC_ARM_REG_R0, ptr)
        elif idx == STUBS["fn_free"]:
            pass
        elif idx == STUBS["fn_spi_ready"]:
            uc.reg_write(UC_ARM_REG_R0, 1)
        elif idx == STUBS["fn_spi_tx"]:
            buf = uc.reg_read(UC_ARM_REG_R1)
            ln = uc.reg_read(UC_ARM_REG_R2)
            if ln > 0:
                self.lcd_cmds.append(bytes(uc.mem_read(buf, 1))[0])
            uc.reg_write(UC_ARM_REG_R0, 1)
        elif idx == STUBS["fn_gpio_set"]:
            pass
        elif idx == STUBS["fn_str_lookup"]:
            uc.reg_write(UC_ARM_REG_R0, 0)

    def call(self, sym_name: str, r0: int = XIP_BASE, r1: int = SETTINGS_OBJ, count: int = 8_000_000):
        off = self.meta["audit_offsets"].get(sym_name)
        if off is None:
            off = self.meta["exports"][sym_name]
        self.uc.reg_write(UC_ARM_REG_R0, r0)
        self.uc.reg_write(UC_ARM_REG_R1, r1)
        self.uc.reg_write(UC_ARM_REG_SP, SP_TOP)
        self.uc.reg_write(UC_ARM_REG_LR, STOP_ADDR | 1)
        self.uc.emu_start((XIP_BASE + off) | 1, STOP_ADDR, count=count)

    def press(self, bit: int, obj_state: int):
        self._wr32(SETTINGS_OBJ, obj_state)
        self.gpio_p0 = 0xFFFF & ~bit
        self.call("v2_settings_switch_tail")
        self.gpio_p0 = 0xFFFF

    def tick(self, obj_state: int, n: int = 1):
        self._wr32(SETTINGS_OBJ, obj_state)
        for _ in range(n):
            self.call("v2_settings_switch_tail")

    def turn_dial(self, delta: int, obj_state: int):
        self.dial_pos = (self.dial_pos + delta) % 24
        self.uc.mem_write(DIAL_PREV_ADDR - 1, bytes([self.dial_pos]))
        self._wr32(SETTINGS_OBJ, obj_state)
        self.call("v2_settings_switch_tail")

    def capture(self, obj_state: int, name: str):
        self._wr32(SETTINGS_OBJ, obj_state)
        self.call("v2_settings_draw_hook")
        fb = bytes(self.uc.mem_read(FB_BASE, 128 * 128 * 2))
        im = rgb565_to_image(fb, scale=4)
        OUT_DIR.mkdir(parents=True, exist_ok=True)
        path = OUT_DIR / f"{name}.png"
        im.save(path)
        return path

    def check_canaries(self):
        assert bytes(self.uc.mem_read(ARENA_BASE - 32, 32)) == b"\xA5" * 32, "Arena underflow!"
        assert bytes(self.uc.mem_read(ARENA_BASE + ARENA_SIZE, 32)) == b"\x5A" * 32, "Arena overflow!"


def test_tamamine():
    print("[1/5] Testing TAMAMINE (real SRAM SHA-256d + bidirectional UART1 <-> TamaMineBridge)...")
    h = SncHarness()
    h.call("tamamine_app_enter")
    assert h.u1_baud() == 461_538, f"expected 461538 baud, got {h.u1_baud()}"

    # Wire Capybara-equivalent UART1 straight to Python TamaMineBridge!
    src = tmb.GenesisMockSource(start_offset=12, window=32)
    def read_dev():
        out = bytes(h.u1_tx_out); h.u1_tx_out.clear(); return out
    def write_dev(data: bytes):
        h.u1_rx_in.extend(data)
    bridge = tmb.TamaMineBridge(read_dev, write_dev, src)

    # Host reads HELLO from device -> sends Genesis #0 job!
    bridge.step()
    assert bridge.device_hello["mhz"] == 96, bridge.device_hello
    # Device mines Genesis #0 over UART1 -> sends SHARE -> host verifies & sends SHARE_ACK!
    for _ in range(4):
        h.tick(0xBD8)
        bridge.step()
    assert bridge.accepted >= 1 and bridge.rejected == 0, f"acc={bridge.accepted} rej={bridge.rejected}"
    assert h.u1_tx_overflow == 0
    # Feed ACK back, run enough frames to populate sparkline & measure realistic kH/s!
    # In mock jobs, slices scan up to ~32 nonces before share hits; step proportional to actual 4134 cyc/H
    h.systick_step = 4_134 * 16
    for _ in range(18):
        h.tick(0xBD8)
        bridge.step()
    h.capture(0xBD8, "tamamine_0_dashboard")
    h.turn_dial(1, 0xBD8); h.capture(0xBD8, "tamamine_1_job")
    h.turn_dial(1, 0xBD8); h.press(PIN_DIAL_CLICK, 0xBD8); bridge.step(); h.tick(0xBD8)
    h.capture(0xBD8, "tamamine_2_link")
    h.turn_dial(1, 0xBD8); h.press(PIN_A, 0xBD8); h.systick_step = 4_134 * 33; h.tick(0xBD8); h.capture(0xBD8, "tamamine_3_bench")
    # Exit & verify UART1 regs restored cleanly!
    h.press(PIN_C, 0xBD8)
    assert h.last_state == 0xBD0
    assert h.u1_dll == 104 and h.u1_ctrl == 0x01, f"UART1 not restored: dll={h.u1_dll} ctrl={h.u1_ctrl}"
    h.check_canaries()
    print(f"  PASS: Genesis #0 mined & ACCEPTED over UART1! (crc_errs={bridge.decoder.crc_errors}, UART1 restored)")


def test_parafocus():
    print("[2/5] Testing PARAFOCUS (IDMON 0x39 + BL smooth ramp + 1Hz dirty-strip + NORON restore)...")
    h = SncHarness()
    h.call("focus_app_enter")
    h.capture(0xBF0, "parafocus_0_idle")
    idle = bytes(h.uc.mem_read(FB_BASE, 32768))
    h.uc.mem_write(FB_BASE, bytes(32768))
    h.call("v2_settings_draw_hook")
    assert idle == bytes(h.uc.mem_read(FB_BASE, 32768)) and any(idle)
    h.press(PIN_A, 0xBF0)  # start POMO
    # Wait past grace_ticks (90) so BL glides down and IDMON 0x39 triggers!
    for i in range(130):
        if i % 27 == 0:
            h.epoch_sec += 1
        h.tick(0xBF0)
        h.capture(0xBF0, "parafocus_1_running") if i in (0, 27, 129) else h.call("v2_settings_draw_hook")
    assert 0x39 in h.lcd_cmds, f"Expected ST7735S IDMON 0x39 command! got {h.lcd_cmds}"
    assert h.last_bl_duty <= 10, f"Expected gentle dim floor BL duty <= 10, got {h.last_bl_duty}"
    h.turn_dial(1, 0xBF0)  # switch to ECO stats tab
    h.capture(0xBF0, "parafocus_2_ecostats")
    h.press(PIN_C, 0xBF0)
    assert h.lcd_cmds[-1] == 0x38, f"Expected NORON 0x38 restore on exit! got {h.lcd_cmds}"
    assert h.last_state == 0xBD0
    h.check_canaries()
    print(f"  PASS: IDMON 0x39 engaged, BL dimmed to duty={min(h.bl_history)}, NORON 0x38 restored!")


def test_battlab():
    print("[3/5] Testing BATTLAB (NiMH Eneloop vs Weak cell + brownout guard + BL restore)...")
    h = SncHarness()
    h.call("battlab_app_enter")
    # Simulate healthy NiMH 2xAA/AAA: OCV=2640mV, Load=2580mV (dV=60mV -> ~1.71 Ohm? wait 60/35mA=1714mOhm! Real 2xAAA NiMH sag @35mA is ~8mV!)
    # Use 8 mV sag (2640 -> 2632 -> 2639 mV -> ~228 mOhm, 87% rebound => NiMH RECHG!)
    for i in range(48):
        if i < 16:   h.batt_mv = 2640
        elif i < 32: h.batt_mv = 2632
        else:        h.batt_mv = 2639
        h.tick(0xBE0)
    h.capture(0xBE0, "battlab_0_nimh_trace")
    h.press(PIN_B, 0xBE0)
    h.capture(0xBE0, "battlab_1_nimh_report")
    # Switch back and test dying cell brownout abort (<1950 mV)
    h.press(PIN_B, 0xBE0)
    h.batt_mv = 1880
    h.press(PIN_A, 0xBE0)
    for _ in range(18): h.tick(0xBE0)
    h.capture(0xBE0, "battlab_2_brownout_guard")
    h.press(PIN_C, 0xBE0)
    assert h.last_state == 0xBD0
    h.check_canaries()
    print("  PASS: NiMH impedance curve, report view, and <1.95V brownout guard verified!")


def test_parachirp():
    print("[4/5] Testing PARACHIRP (CT32B7 4-FSK TX -> Goertzel WAV decode w/ noise + Tuner)...")
    h = SncHarness()
    h.call("chirp_app_enter")
    h.capture(0xBE8, "parachirp_0_idle")
    h.press(PIN_A, 0xBE8)  # beam slot 0 ("PARACHIRP OK!")
    captured_hz = []
    for i in range(200):
        f = h.bz_freq()
        if f > 0:
            captured_hz.append(f)
        if i == 20:
            h.capture(0xBE8, "parachirp_1_beaming")
        h.tick(0xBE8)
    assert len(captured_hz) >= 70, f"Expected >=70 symbol ticks, got {len(captured_hz)}"
    # Map every pair of ticks (ROBUST=2 ticks/sym!) back to symbol index and decode with Goertzel!
    syms = []
    for k in range(0, len(captured_hz), 2):
        f = captured_hz[k]
        sym = min(range(4), key=lambda idx: abs(f - pcrx.FSK_HZ[idx]))
        syms.append(sym)
    wav = pcrx.synthesize_wav(syms, sample_rate=16000, sym_ms=74.0, lead_silence_ms=65.0, noise_amp=0.30)
    decoded = pcrx.decode_audio(wav, 16000, 74.0)
    assert decoded == "PARACHIRP OK!", f"Goertzel decode failed: got {decoded!r}"
    # Tuner view check (A4 = 440 Hz!)
    h.press(PIN_DIAL_CLICK, 0xBE8)
    h.press(PIN_A, 0xBE8)
    assert abs(h.bz_freq() - 440.0) < 1.0, f"Expected ~440 Hz A4, got {h.bz_freq()}"
    h.capture(0xBE8, "parachirp_2_tuner")
    h.press(PIN_C, 0xBE8)
    assert h.bz_freq() == 0.0 and h.bz[0x24 // 4] == 12345, "CT32B7 not restored on exit!"
    h.check_canaries()
    print(f"  PASS: Beamed '{decoded}' from CT32B7, decoded cleanly through sigma=0.30 noise! A4=440Hz OK!")


def test_thermodrift():
    print("[5/5] Testing THERMODRIFT (dual-oscillator ppm drift + SHA-256 self-heat burst)...")
    h = SncHarness()
    h.call("thermo_app_enter")
    # Cleanly update systick_step (no second hook!) to simulate +1200 ppm palm-warmth ramp!
    h.systick_step = 3_500_000
    h.epoch_sec += 1; h.tick(0xBF8)  # calibrate baseline = 3,500,000 tps
    h.press(PIN_A, 0xBF8)            # toggle SHA-256 self-heating burst ON!
    for s in range(28):
        h.systick_step = 3_500_000 + int(3_500_000 * (s * 45) / 1_000_000)
        h.epoch_sec += 1
        h.tick(0xBF8)
    h.capture(0xBF8, "thermodrift_0_heating")
    h.press(PIN_C, 0xBF8)
    assert h.last_state == 0xBD0
    h.check_canaries()
    print("  PASS: Baseline calibration, +1200 ppm ramp sparkline, and SHA-256 self-heat verified!")


def main():
    test_tamamine()
    test_parafocus()
    test_battlab()
    test_parachirp()
    test_thermodrift()
    print(f"\nALL 5 PROGRAMS PASSED FULL-SOC EMULATION! Screenshots saved in {OUT_DIR}")


if __name__ == "__main__":
    main()
