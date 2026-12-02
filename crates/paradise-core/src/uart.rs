use std::collections::VecDeque;
use std::io::{Read, Write};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant};

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

use crate::arc2::parse_arc2;
use crate::rom::{
    validate_sonix_rom, EcoError, Result, ARC2_MAIN_OFFSET, DPD_END, DPD_START,
    MYLAB_BOOT_ARC2_OFFSET, MYLAB_MAIN_ARC2_OFFSET, MYLAB_SAVE_AREA_START,
    MYLAB_XIP_FILE_START, PRAM_END, ROM_SIZE, SAVE_AREA_START,
};

/// GPL-3.0-or-later RAM-only flasher applet (`flashapp.bin`, originally from Paramix Studio).
/// Executed in device PRAM via the Paradise download screen; never written to flash unless requested.
pub const FLASHAPP_BIN: &[u8] = include_bytes!("../../../firmware/flashapp.bin");

pub const UART_BAUD: u32 = 460_800;
pub const UART_FAST_BAUD: u32 = 921_600;
const UART_FAST_BAUD_DIV: u32 = 13;
const SECTOR: usize = 0x1000;
const BLOCK64: usize = 0x10000;
const IMAGE_SIZE: usize = 0x10000;
const CHUNK: usize = 0x1000;

// PAU1 command codes
const CMD_HELLO: u8 = 1;
const CMD_READ: u8 = 5;
const CMD_CRC: u8 = 6;
const CMD_WRITE_TEST: u8 = 8;
const CMD_WRITE_BEGIN: u8 = 9;
const CMD_WRITE_DATA: u8 = 10;
const CMD_WRITE_COMMIT: u8 = 11;
const CMD_WRITE_FINISH: u8 = 12;
const CMD_WRITE_STATE: u8 = 13;
const CMD_WRITE_SECTOR: u8 = 18;
const CMD_COMPARE_SECTORS: u8 = 19;
const CMD_SET_BAUD: u8 = 20;
const CMD_BATCH_READ: u8 = 26;
const CAP_FAST_WRITE: u32 = 64;
const CAP_SET_BAUD: u32 = 128;
const CAP_BATCH_READ: u32 = 2048;

// Download protocol link constants (PDLO framing & SHA-256 chunk keystream)
const LV_A: [u8; 22] = [
    3, 175, 246, 44, 204, 25, 45, 199, 29, 242, 14, 63, 238, 148, 219, 113, 91, 21, 50, 246, 127,
    248,
];
const LV_B: [u8; 22] = [
    11, 238, 128, 40, 225, 137, 250, 116, 146, 111, 247, 251, 126, 100, 255, 4, 18, 238, 64, 95,
    162, 62,
];

fn derive_link_values() -> ([u8; 32], [u8; 8], u32) {
    let mut lv = [0u8; 44];
    let mut s: u32 = 0x2C1B_3C6D;
    for (i, out) in lv.iter_mut().enumerate() {
        s = s.wrapping_mul(1_103_515_245).wrapping_add(12_345) & 0x7FFF_FFFF;
        let src = if (i & 1) != 0 { LV_B[i >> 1] } else { LV_A[i >> 1] };
        *out = src ^ ((s >> 16) as u8);
    }
    let mut key = [0u8; 32];
    key.copy_from_slice(&lv[0..32]);
    let mut token = [0u8; 8];
    token.copy_from_slice(&lv[32..40]);
    let xor = u32::from_le_bytes([lv[40], lv[41], lv[42], lv[43]]);
    (key, token, xor)
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SerialPortEntry {
    pub name: String,
    pub description: String,
    pub is_usb: bool,
    pub usb_vid: Option<u16>,
    pub usb_pid: Option<u16>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct UartProgress {
    pub phase: String,
    pub done: usize,
    pub total: usize,
    pub message: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DeviceInfo {
    pub edition_id: u8,
    pub edition_name: String,
    pub wave: u8,
    pub max_block: u16,
    pub jedec_id: u32,
    pub capacity: u32,
    pub flash_error: u32,
    pub capabilities: u32,
    pub app_loaded: bool,
    pub baud_rate: u32,
}

#[derive(Debug, Clone, Copy, Serialize, Deserialize)]
pub struct FlashOptions {
    pub only_changed: bool,
    pub keep_saves: bool,
    pub verify_after: bool,
}

impl Default for FlashOptions {
    fn default() -> Self {
        Self {
            only_changed: true,
            keep_saves: true,
            verify_after: true,
        }
    }
}

/// Chosen by the caller, never taken from serialized studio options.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FlashMode {
    Normal,
    Studio,
    Recovery,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum FlashLayout {
    Paradise,
    MyLab,
}

impl FlashLayout {
    fn detect(header: &[u8], paradise: &[u8], mylab_boot: &[u8], mylab: &[u8]) -> Option<Self> {
        if header != b"SONIXDEV" {
            return None;
        }
        match (paradise == b"ARC2", mylab_boot == b"ARC2", mylab == b"ARC2") {
            (true, false, false) => Some(Self::Paradise),
            (false, true, true) => Some(Self::MyLab),
            _ => None,
        }
    }

    fn save_start(self) -> usize {
        match self {
            Self::Paradise => SAVE_AREA_START,
            Self::MyLab => MYLAB_SAVE_AREA_START,
        }
    }

    fn archive_start(self) -> usize {
        match self {
            Self::Paradise => ARC2_MAIN_OFFSET,
            Self::MyLab => MYLAB_MAIN_ARC2_OFFSET,
        }
    }

    fn protected(self) -> &'static [(usize, usize)] {
        match self {
            Self::Paradise => &[(0, PRAM_END), (DPD_START, DPD_END)],
            Self::MyLab => &[
                (0, MYLAB_XIP_FILE_START),
                (0x198000, 0x199000),
                (0x1AE000, 0x1BD000),
            ],
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FlashReport {
    pub device: DeviceInfo,
    pub sectors_written: usize,
    pub sectors_skipped: usize,
    pub sectors_kept_saves: usize,
    pub verified_blocks: usize,
    pub elapsed_ms: u64,
}

pub fn list_serial_ports() -> Result<Vec<SerialPortEntry>> {
    let ports = serialport::available_ports().map_err(|e| EcoError::Uart(e.to_string()))?;
    let mut out = Vec::new();
    for p in ports {
        // On macOS prefer /dev/cu.* callout devices over blocking /dev/tty.* devices
        #[cfg(target_os = "macos")]
        if p.port_name.starts_with("/dev/tty.") {
            continue;
        }
        let (description, is_usb, usb_vid, usb_pid) = match p.port_type {
            serialport::SerialPortType::UsbPort(u) => {
                let prod = u.product.unwrap_or_else(|| "USB-UART Adapter".to_string());
                let mfg = u.manufacturer.unwrap_or_default();
                let desc = if mfg.is_empty() {
                    format!("{prod} ({:04X}:{:04X})", u.vid, u.pid)
                } else {
                    format!("{mfg} {prod} ({:04X}:{:04X})", u.vid, u.pid)
                };
                (desc, true, Some(u.vid), Some(u.pid))
            }
            serialport::SerialPortType::BluetoothPort => ("Bluetooth Serial".into(), false, None, None),
            serialport::SerialPortType::PciPort => ("PCI Serial".into(), false, None, None),
            serialport::SerialPortType::Unknown => ("Serial Port".into(), false, None, None),
        };
        out.push(SerialPortEntry {
            name: p.port_name,
            description,
            is_usb,
            usb_vid,
            usb_pid,
        });
    }
    // Sort USB adapters first
    out.sort_by(|a, b| b.is_usb.cmp(&a.is_usb).then_with(|| a.name.cmp(&b.name)));
    Ok(out)
}

/* ---- Framing & Checksums ---- */

pub fn crc32_slice(data: &[u8]) -> u32 {
    crc32fast::hash(data)
}

pub fn crc16_modbus(data: &[u8]) -> u16 {
    let mut c: u16 = 0;
    for &b in data {
        c ^= b as u16;
        for _ in 0..8 {
            if (c & 1) != 0 {
                c = (c >> 1) ^ 0xA001;
            } else {
                c >>= 1;
            }
        }
    }
    c
}

pub fn cobs_encode(src: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(src.len() + src.len() / 254 + 4);
    out.push(0); // leading delimiter
    let mut code_idx = out.len();
    out.push(0);
    let mut code: u8 = 1;
    for &b in src {
        if b != 0 {
            out.push(b);
            code += 1;
            if code == 255 {
                out[code_idx] = code;
                code_idx = out.len();
                out.push(0);
                code = 1;
            }
        } else {
            out[code_idx] = code;
            code_idx = out.len();
            out.push(0);
            code = 1;
        }
    }
    out[code_idx] = code;
    out.push(0); // trailing delimiter
    out
}

pub fn cobs_decode(src: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(src.len());
    let mut i = 0;
    while i < src.len() {
        let code = src[i] as usize;
        i += 1;
        if code == 0 {
            continue;
        }
        for _ in 1..code {
            if i >= src.len() {
                break;
            }
            out.push(src[i]);
            i += 1;
        }
        if code != 255 && i < src.len() {
            out.push(0);
        }
    }
    out
}

pub fn build_pdlo(img: &[u8]) -> Vec<u8> {
    let (_, token, xor_mask) = derive_link_values();
    let mut out = vec![0u8; 16 + IMAGE_SIZE];
    out[0..4].copy_from_slice(b"PDLO");
    out[4..8].copy_from_slice(&((IMAGE_SIZE / 4) as u32).to_le_bytes());
    out[8..16].copy_from_slice(&token);
    let n = img.len().min(IMAGE_SIZE);
    out[16..16 + n].copy_from_slice(&img[..n]);
    for chunk in out.chunks_exact_mut(4) {
        let w = u32::from_le_bytes([chunk[0], chunk[1], chunk[2], chunk[3]]) ^ xor_mask;
        chunk.copy_from_slice(&w.to_le_bytes());
    }
    out
}

pub fn build_pdlo_chunk(idx: u8, payload: &[u8]) -> Vec<u8> {
    let (link_key, _, _) = derive_link_values();
    let nonce = [1u8, 0, 0, 0];
    let mut h = Sha256::new();
    h.update(nonce);
    h.update(link_key);
    let mut ks: [u8; 32] = h.finalize().into();

    let mut body = vec![0u8; 12 + payload.len()];
    body[4..7].copy_from_slice(b"TCP");
    body[7] = 3;
    body[8] = idx;
    body[9] = 255u8.wrapping_sub(idx);
    let c = crc16_modbus(payload);
    body[10..12].copy_from_slice(&c.to_le_bytes());
    body[12..].copy_from_slice(payload);

    for (i, b) in body.iter_mut().enumerate() {
        let j = i & 31;
        *b ^= ks[j];
        ks[j] = ks[j].wrapping_mul(2).wrapping_add(1);
    }

    let mut out = Vec::with_capacity(4 + body.len());
    out.extend_from_slice(&nonce);
    out.extend_from_slice(&body);
    out
}

/* ---- Serial Link Layer ---- */

#[derive(Debug, Clone)]
pub struct PauFrame {
    pub cmd: u8,
    pub seq: u32,
    pub off: u32,
    pub status: u16,
    pub payload: Vec<u8>,
}

pub fn encode_pau_frame(session: u32, cmd: u8, seq: u32, off: u32, payload: &[u8]) -> Vec<u8> {
    let mut raw = vec![0u8; 28 + payload.len()];
    raw[0..8].copy_from_slice(&[0x50, 0x41, 0x55, 0x31, 1, 1, cmd, 0]);
    raw[8..12].copy_from_slice(&session.to_le_bytes());
    raw[12..16].copy_from_slice(&seq.to_le_bytes());
    raw[16..20].copy_from_slice(&off.to_le_bytes());
    raw[20..22].copy_from_slice(&(payload.len() as u16).to_le_bytes());
    raw[24..24 + payload.len()].copy_from_slice(payload);
    let crc = crc32_slice(&raw[..24 + payload.len()]);
    raw[24 + payload.len()..28 + payload.len()].copy_from_slice(&crc.to_le_bytes());
    cobs_encode(&raw)
}

pub fn parse_pau_frame(raw: &[u8]) -> Option<PauFrame> {
    if raw.len() < 28 || &raw[..6] != b"PAU1\x01\x01" {
        return None;
    }
    let plen = u16::from_le_bytes([raw[20], raw[21]]) as usize;
    if raw.len() != 28 + plen {
        return None;
    }
    let want_crc = u32::from_le_bytes([
        raw[24 + plen],
        raw[25 + plen],
        raw[26 + plen],
        raw[27 + plen],
    ]);
    if crc32_slice(&raw[..24 + plen]) != want_crc {
        return None;
    }
    Some(PauFrame {
        cmd: raw[6],
        seq: u32::from_le_bytes([raw[12], raw[13], raw[14], raw[15]]),
        off: u32::from_le_bytes([raw[16], raw[17], raw[18], raw[19]]),
        status: u16::from_le_bytes([raw[22], raw[23]]),
        payload: raw[24..24 + plen].to_vec(),
    })
}

struct SerialLink {
    port: Box<dyn serialport::SerialPort>,
    session: u32,
    seq: u32,
    asm: Vec<u8>,
    line_buf: Vec<u8>,
    lines: VecDeque<String>,
    frames: VecDeque<PauFrame>,
    baud: u32,
    rx_bytes: usize,
    rx_head: Vec<u8>,
}

impl SerialLink {
    fn open(port_name: &str) -> Result<Self> {
        let port = serialport::new(port_name, UART_BAUD)
            .data_bits(serialport::DataBits::Eight)
            .parity(serialport::Parity::None)
            .stop_bits(serialport::StopBits::One)
            .timeout(Duration::from_millis(40))
            .open()
            .map_err(|e| EcoError::Uart(format!("Failed to open {port_name}: {e}")))?;

        let now_seed = Instant::now().elapsed().subsec_nanos() ^ 0x51A7_9E13;
        Ok(Self {
            port,
            session: (now_seed & 0x7FFF_FFFF).max(1),
            seq: 0,
            asm: Vec::with_capacity(0x10000),
            line_buf: Vec::with_capacity(256),
            lines: VecDeque::new(),
            frames: VecDeque::new(),
            baud: UART_BAUD,
            rx_bytes: 0,
            rx_head: Vec::with_capacity(16),
        })
    }

    fn clear(&mut self) {
        self.asm.clear();
        self.line_buf.clear();
        self.lines.clear();
        self.frames.clear();
    }

    fn write_all(&mut self, data: &[u8]) -> Result<()> {
        self.port
            .write_all(data)
            .map_err(|e| EcoError::Uart(format!("UART write failed: {e}")))?;
        let _ = self.port.flush();
        Ok(())
    }

    fn write_line(&mut self, s: &str) -> Result<()> {
        let mut buf = s.as_bytes().to_vec();
        buf.extend_from_slice(b"\r\n");
        self.write_all(&buf)
    }

    fn set_baud(&mut self, baud: u32) -> Result<()> {
        if self.baud == baud {
            return Ok(());
        }
        self.port
            .set_baud_rate(baud)
            .map_err(|e| EcoError::Uart(format!("UART baud switch to {baud} failed: {e}")))?;
        let _ = self.port.clear(serialport::ClearBuffer::All);
        self.baud = baud;
        Ok(())
    }

    fn feed(&mut self, bytes: &[u8]) {
        self.rx_bytes += bytes.len();
        for &b in bytes {
            if self.rx_head.len() < 16 {
                self.rx_head.push(b);
            }
            if b == 0 {
                if !self.asm.is_empty() {
                    let dec = cobs_decode(&self.asm);
                    if let Some(f) = parse_pau_frame(&dec) {
                        self.frames.push_back(f);
                    }
                    self.asm.clear();
                }
            } else if self.asm.len() < 0x10000 {
                self.asm.push(b);
            } else {
                self.asm.clear();
            }

            if b == b'\n' {
                let s = String::from_utf8_lossy(&self.line_buf).trim().to_string();
                self.line_buf.clear();
                if !s.is_empty() && self.lines.len() < 32 {
                    self.lines.push_back(s);
                }
            } else if b != b'\r' {
                if self.line_buf.len() < 200 && (32..127).contains(&b) {
                    self.line_buf.push(b);
                } else {
                    self.line_buf.clear();
                }
            }
        }
    }

    fn pump_once(&mut self) -> Result<()> {
        let mut buf = [0u8; 4096];
        match self.port.read(&mut buf) {
            Ok(n) if n > 0 => {
                self.feed(&buf[..n]);
                Ok(())
            }
            Ok(_) => Ok(()),
            Err(ref e) if e.kind() == std::io::ErrorKind::TimedOut => Ok(()),
            Err(e) => Err(EcoError::Uart(format!("UART read failed: {e}"))),
        }
    }

    fn wait_line(&mut self, timeout: Duration) -> Result<Option<String>> {
        let deadline = Instant::now() + timeout;
        loop {
            if let Some(l) = self.lines.pop_front() {
                return Ok(Some(l));
            }
            if Instant::now() >= deadline {
                return Ok(None);
            }
            self.pump_once()?;
        }
    }

    fn request(
        &mut self,
        cmd: u8,
        off: u32,
        payload: &[u8],
        timeout: Duration,
    ) -> Result<Option<PauFrame>> {
        self.seq = self.seq.wrapping_add(1);
        let seq = self.seq;
        let wire = encode_pau_frame(self.session, cmd, seq, off, payload);
        self.write_all(&wire)?;
        let deadline = Instant::now() + timeout;
        loop {
            while let Some(f) = self.frames.pop_front() {
                if f.cmd == cmd && f.seq == seq && f.off == off {
                    if f.status != 0 {
                        return Err(EcoError::Uart(format!(
                            "Flasher rejected command {cmd} at 0x{off:06X} (status {}).",
                            f.status
                        )));
                    }
                    return Ok(Some(f));
                }
            }
            if Instant::now() >= deadline {
                return Ok(None);
            }
            self.pump_once()?;
        }
    }

    fn request_batch<F>(
        &mut self,
        cmd: u8,
        off: u32,
        timeout: Duration,
        mut take: F,
    ) -> Result<Option<PauFrame>>
    where
        F: FnMut(&PauFrame),
    {
        self.seq = self.seq.wrapping_add(1);
        let seq = self.seq;
        let wire = encode_pau_frame(self.session, cmd, seq, off, &[]);
        self.write_all(&wire)?;
        let deadline = Instant::now() + timeout;
        loop {
            let mut end = None;
            while let Some(f) = self.frames.pop_front() {
                if f.cmd != cmd || f.seq != seq {
                    continue;
                }
                if f.off == off && f.payload.is_empty() {
                    end = Some(f);
                } else {
                    take(&f);
                }
            }
            if end.is_some() {
                return Ok(end);
            }
            if Instant::now() >= deadline {
                return Ok(None);
            }
            self.pump_once()?;
        }
    }

    fn require_reply(&mut self, cmd: u8, payload: &[u8], secs: u64) -> Result<PauFrame> {
        self.request(cmd, 0, payload, Duration::from_secs(secs))?
            .ok_or_else(|| EcoError::Uart(format!("Flasher did not acknowledge command {cmd}.")))
    }

    fn diag_no_answer(&self) -> EcoError {
        if self.rx_bytes == 0 {
            EcoError::Uart(
                "No data received from UART adapter. Put the Paradise on the CONNECTION download screen and verify TX/RX/GND wiring."
                    .into(),
            )
        } else {
            let hex: Vec<String> = self.rx_head.iter().map(|b| format!("{b:02X}")).collect();
            EcoError::Uart(format!(
                "Received {} unreadable bytes ({}). Check TX/RX swap, GND wire, and adapter driver.",
                self.rx_bytes,
                hex.join(" ")
            ))
        }
    }
}

/* ---- Device Session ---- */

fn edition_name(id: u8) -> &'static str {
    match id {
        1 => "Land",
        2 => "Water",
        3 => "Sky",
        4 => "Jade Forest",
        5 => "Tropical",
        6 => "Glacier",
        7 => "Tropical/Glacier",
        8 => "Neon Planets",
        _ => "Tamagotchi Paradise",
    }
}

fn edition_family(id: u8) -> u8 {
    match id {
        1 | 2 | 3 => 1,
        4 => 2,
        5 | 6 | 7 => 3,
        8 => 4,
        _ => 0,
    }
}

fn detect_rom_edition_id(rom: &[u8]) -> Option<u8> {
    let rd = |off: usize| -> u32 {
        u32::from_le_bytes([rom[off], rom[off + 1], rom[off + 2], rom[off + 3]])
    };
    let check_neon = |p: usize| -> bool {
        if rd(p) != 7 {
            return false;
        }
        let k = rd(p + 0xFF8);
        let inv = rd(p + 0xFFC);
        k.wrapping_add(7) == 0x9943_1749 && inv == !k
    };
    if check_neon(0xD85000) || check_neon(0xEFD000) {
        return Some(8);
    }
    const C: [u32; 7] = [
        0,
        0x7016_9E2C,
        0x7016_9E2C,
        0x7016_9E2C,
        0x8496_33DB,
        0x96CB_83B8,
        0x96CB_83B8,
    ];
    let check_at = |p: usize, ids: &[u32]| -> Option<u8> {
        let v = rd(p);
        if !ids.contains(&v) {
            return None;
        }
        let k = rd(p + 0xFF8);
        let inv = rd(p + 0xFFC);
        let ft = |cc: u32| k.wrapping_add(v) == cc && inv == !k;
        if v == 4 && p != 0xD49000 && ft(C[5]) {
            return Some(7);
        }
        if ft(C[v as usize]) {
            return Some(v as u8);
        }
        None
    };
    check_at(0xD29000, &[5, 6, 4])
        .or_else(|| check_at(0xD49000, &[1, 2, 3, 4]))
        .or_else(|| check_at(0xEFD000, &[1, 2, 3, 4, 5, 6]))
}

pub struct ParadiseDevice {
    link: SerialLink,
    pub info: DeviceInfo,
}

impl ParadiseDevice {
    fn chunk_size(&self) -> usize {
        match self.info.max_block {
            1024 | 2048 | 4096 => self.info.max_block as usize,
            _ => 1024,
        }
    }

    fn negotiate_fast_baud(&mut self) -> Result<bool> {
        if self.link.baud == UART_FAST_BAUD || (self.info.capabilities & CAP_SET_BAUD) == 0 {
            return Ok(false);
        }
        let Ok(Some(_)) = self.link.request(
            CMD_SET_BAUD,
            0,
            &UART_FAST_BAUD_DIV.to_le_bytes(),
            Duration::from_millis(1500),
        ) else {
            return Ok(false);
        };

        std::thread::sleep(Duration::from_millis(30));
        let switched = self.link.set_baud(UART_FAST_BAUD).is_ok();
        self.link.clear();
        if switched {
            for _ in 0..2 {
                if Self::try_hello(&mut self.link, Duration::from_millis(1200), self.info.app_loaded)?
                    .is_some()
                {
                    self.info.baud_rate = UART_FAST_BAUD;
                    return Ok(true);
                }
            }
            let _ = self.link.set_baud(UART_BAUD);
            self.link.clear();
        } else {
            let _ = self.link.set_baud(UART_BAUD);
        }

        let deadline = Instant::now() + Duration::from_secs(12);
        loop {
            if Self::try_hello(&mut self.link, Duration::from_millis(1800), self.info.app_loaded)?
                .is_some()
            {
                self.info.baud_rate = UART_BAUD;
                return Ok(false);
            }
            if Instant::now() >= deadline {
                return Err(EcoError::Uart(
                    "Flasher did not answer after fast-baud fallback. Power-cycle and retry.".into(),
                ));
            }
        }
    }

    fn finalize_connection(&mut self) -> Result<()> {
        self.negotiate_fast_baud()?;
        self.detect_live_edition();
        Ok(())
    }

    pub fn connect<F>(port_name: &str, cancel: &AtomicBool, mut on_progress: F) -> Result<Self>
    where
        F: FnMut(UartProgress),
    {
        let mut link = SerialLink::open(port_name)?;
        on_progress(UartProgress {
            phase: "connect".into(),
            done: 0,
            total: 1,
            message: format!("Probing {port_name} at {UART_BAUD} baud..."),
        });

        // 1. Check if flashapp.bin is already running in PRAM
        if let Some(info) = Self::try_hello(&mut link, Duration::from_millis(2000), false)? {
            let mut dev = Self { link, info };
            dev.finalize_connection()?;
            return Ok(dev);
        }

        // The applet can still be at the faster rate from an earlier session.
        if link.set_baud(UART_FAST_BAUD).is_ok() {
            link.clear();
            if let Some(info) = Self::try_hello(&mut link, Duration::from_millis(1500), false)? {
                let mut dev = Self { link, info };
                dev.info.baud_rate = UART_FAST_BAUD;
                dev.detect_live_edition();
                return Ok(dev);
            }
            let _ = link.set_baud(UART_BAUD);
            link.clear();
        }

        // 2. Probe Paradise download screen ("CONNECTION")
        let mut answered = false;
        for _ in 0..3 {
            if cancel.load(Ordering::Relaxed) {
                return Err(EcoError::Uart("Cancelled".into()));
            }
            link.write_all(b"\r\n")?;
            std::thread::sleep(Duration::from_millis(150));
            link.clear();
            link.write_line("ECHO REQ")?;
            let end = Instant::now() + Duration::from_millis(2000);
            while Instant::now() < end {
                let left = end.saturating_duration_since(Instant::now());
                if let Some(line) = link.wait_line(left)? {
                    if line.contains("ECHO REP") {
                        answered = true;
                        break;
                    }
                }
            }
            if answered {
                break;
            }
        }
        if !answered {
            return Err(link.diag_no_answer());
        }

        // 3. Load RAM-only flashapp.bin over PDLO
        let pdlo = build_pdlo(FLASHAPP_BIN);
        link.clear();
        link.write_line(&format!("PKT {}", pdlo.len()))?;
        let ack = link.wait_line(Duration::from_secs(4))?.unwrap_or_default();
        if !ack.starts_with("ACK") {
            return Err(EcoError::Uart(
                "Device did not ACK PKT header — ensure it is on the CONNECTION download screen."
                    .into(),
            ));
        }

        let mut idx: usize = 0;
        let mut guard: usize = 0;
        while idx * CHUNK < pdlo.len() {
            if cancel.load(Ordering::Relaxed) {
                return Err(EcoError::Uart("Cancelled".into()));
            }
            guard += 1;
            if guard > 200 {
                return Err(EcoError::Uart(
                    "Too many PDLO retries while loading flasher applet".into(),
                ));
            }
            let off = idx * CHUNK;
            let n = CHUNK.min(pdlo.len() - off);
            let pkt = build_pdlo_chunk(idx as u8, &pdlo[off..off + n]);
            link.write_all(&pkt)?;
            let resp = link
                .wait_line(Duration::from_secs(6))?
                .ok_or_else(|| EcoError::Uart("Timeout waiting for PDLO chunk ACK".into()))?;
            if resp.starts_with("ACK") {
                idx += 1;
                on_progress(UartProgress {
                    phase: "load".into(),
                    done: (idx * CHUNK).min(pdlo.len()),
                    total: pdlo.len(),
                    message: format!("Loading RAM flasher ({idx}/17)..."),
                });
            } else if let Some(rest) = resp.strip_prefix("ENQ") {
                if let Ok(req_idx) = rest.trim().parse::<usize>() {
                    idx = req_idx;
                }
            } else if resp.starts_with("NAK") {
                // Retry same chunk
            } else if resp.starts_with("CAN") {
                return Err(EcoError::Uart("Device cancelled PDLO load".into()));
            } else {
                return Err(EcoError::Uart(format!("Unexpected PDLO reply: {resp}")));
            }
        }

        std::thread::sleep(Duration::from_millis(1200));
        link.clear();

        for _ in 0..4 {
            if let Some(info) = Self::try_hello(&mut link, Duration::from_secs(4), true)? {
                let mut dev = Self { link, info };
                dev.finalize_connection()?;
                return Ok(dev);
            }
        }
        Err(EcoError::Uart(
            "Flasher applet was sent to RAM but did not reply to HELLO. Power-cycle and try again."
                .into(),
        ))
    }

    fn try_hello(
        link: &mut SerialLink,
        timeout: Duration,
        app_loaded: bool,
    ) -> Result<Option<DeviceInfo>> {
        let Some(resp) = link.request(CMD_HELLO, 0, &[], timeout)? else {
            return Ok(None);
        };
        let p = &resp.payload;
        if p.len() != 44 {
            return Err(EcoError::Uart(format!(
                "Unexpected PAU1 HELLO payload length ({})",
                p.len()
            )));
        }
        let ed = p[8];
        let info = DeviceInfo {
            edition_id: ed,
            edition_name: edition_name(ed).to_string(),
            wave: p[9],
            max_block: u16::from_le_bytes([p[10], p[11]]),
            jedec_id: u32::from_le_bytes([p[24], p[25], p[26], p[27]]),
            capacity: u32::from_le_bytes([p[32], p[33], p[34], p[35]]),
            flash_error: u32::from_le_bytes([p[36], p[37], p[38], p[39]]),
            capabilities: u32::from_le_bytes([p[40], p[41], p[42], p[43]]),
            app_loaded,
            baud_rate: link.baud,
        };
        Ok(Some(info))
    }

    fn detect_live_edition(&mut self) {
        let rd_u32 = |dev: &mut Self, off: usize| -> Option<u32> {
            let b = dev.read_bytes(off, 4).ok()?;
            Some(u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
        };
        let check_neon = |dev: &mut Self, p: usize| -> bool {
            if rd_u32(dev, p) != Some(7) {
                return false;
            }
            let Ok(f) = dev.read_bytes(p + 0xFF8, 8) else {
                return false;
            };
            let k = u32::from_le_bytes([f[0], f[1], f[2], f[3]]);
            let inv = u32::from_le_bytes([f[4], f[5], f[6], f[7]]);
            k.wrapping_add(7) == 0x9943_1749 && inv == !k
        };
        if check_neon(self, 0xD85000) || check_neon(self, 0xEFD000) {
            self.info.edition_id = 8;
            self.info.edition_name = edition_name(8).to_string();
            return;
        }
        const C: [u32; 7] = [
            0,
            0x7016_9E2C,
            0x7016_9E2C,
            0x7016_9E2C,
            0x8496_33DB,
            0x96CB_83B8,
            0x96CB_83B8,
        ];
        let check_at = |dev: &mut Self, p: usize, ids: &[u32]| -> Option<u8> {
            let v = rd_u32(dev, p)?;
            if !ids.contains(&v) {
                return None;
            }
            let f = dev.read_bytes(p + 0xFF8, 8).ok()?;
            let k = u32::from_le_bytes([f[0], f[1], f[2], f[3]]);
            let inv = u32::from_le_bytes([f[4], f[5], f[6], f[7]]);
            let ft = |cc: u32| k.wrapping_add(v) == cc && inv == !k;
            if v == 4 && p != 0xD49000 && ft(C[5]) {
                return Some(7);
            }
            if ft(C[v as usize]) {
                return Some(v as u8);
            }
            None
        };
        if let Some(ed) = check_at(self, 0xD29000, &[5, 6, 4])
            .or_else(|| check_at(self, 0xD49000, &[1, 2, 3, 4]))
            .or_else(|| check_at(self, 0xEFD000, &[1, 2, 3, 4, 5, 6]))
        {
            self.info.edition_id = ed;
            self.info.edition_name = edition_name(ed).to_string();
        }
    }

    fn ensure_ready(&self) -> Result<()> {
        if self.info.capacity != ROM_SIZE as u32 || self.info.flash_error != 0 {
            return Err(EcoError::Uart(format!(
                "Flash chip not ready (capacity={}, err={})",
                self.info.capacity, self.info.flash_error
            )));
        }
        Ok(())
    }

    fn read_block_batch(&mut self, off: usize) -> Result<Option<Vec<u8>>> {
        if (self.info.capabilities & CAP_BATCH_READ) == 0 || (off & (BLOCK64 - 1)) != 0 {
            return Ok(None);
        }
        let mut out = vec![0u8; BLOCK64];
        let mut got = 0u32;
        let end = self.link.request_batch(
            CMD_BATCH_READ,
            off as u32,
            Duration::from_secs(20),
            |f| {
                if f.status != 0 || f.payload.len() != SECTOR {
                    return;
                }
                let pos = f.off as usize;
                if pos < off || (pos - off) % SECTOR != 0 {
                    return;
                }
                let idx = (pos - off) / SECTOR;
                if idx < 16 {
                    out[idx * SECTOR..(idx + 1) * SECTOR].copy_from_slice(&f.payload);
                    got |= 1u32 << idx;
                }
            },
        )?;
        let Some(end) = end else {
            std::thread::sleep(Duration::from_millis(300));
            self.link.clear();
            return Ok(None);
        };
        if end.status != 0 || got != 0xFFFF {
            return Ok(None);
        }
        Ok(Some(out))
    }

    pub fn read_bytes(&mut self, off: usize, len: usize) -> Result<Vec<u8>> {
        let mut out = vec![0u8; len];
        let blk = self.chunk_size();
        let mut o = 0;
        while o < len {
            if len - o >= BLOCK64 && ((off + o) & (BLOCK64 - 1)) == 0 {
                if let Some(batch) = self.read_block_batch(off + o)? {
                    out[o..o + BLOCK64].copy_from_slice(&batch);
                    o += BLOCK64;
                    continue;
                }
            }
            let take = blk.min(len - o);
            let mut got = None;
            for _ in 0..5 {
                if let Some(f) = self.link.request(
                    CMD_READ,
                    (off + o) as u32,
                    &(take as u32).to_le_bytes(),
                    Duration::from_secs(6),
                )? {
                    if f.payload.len() == take && f.status == 0 {
                        got = Some(f.payload);
                        break;
                    }
                }
            }
            let payload = got.ok_or_else(|| {
                EcoError::Uart(format!("Flash read failed at 0x{:06X}", off + o))
            })?;
            out[o..o + take].copy_from_slice(&payload[..take]);
            o += take;
        }
        Ok(out)
    }

    pub fn crc(&mut self, off: usize, len: usize) -> Result<u32> {
        for _ in 0..4 {
            if let Some(f) = self.link.request(
                CMD_CRC,
                off as u32,
                &(len as u32).to_le_bytes(),
                Duration::from_secs(15),
            )? {
                if f.payload.len() == 4 && f.status == 0 {
                    return Ok(u32::from_le_bytes([
                        f.payload[0],
                        f.payload[1],
                        f.payload[2],
                        f.payload[3],
                    ]));
                }
            }
        }
        Err(EcoError::Uart(format!("No CRC reply at 0x{off:06X}")))
    }

    fn compare_sectors(&mut self, image: &[u8], image_off: usize, device_off: usize) -> Result<u16> {
        let mut want = [0u8; 64];
        for i in 0..16 {
            let start = image_off + i * SECTOR;
            want[i * 4..(i + 1) * 4]
                .copy_from_slice(&crc32_slice(&image[start..start + SECTOR]).to_le_bytes());
        }
        for _ in 0..4 {
            if let Some(f) = self.link.request(
                CMD_COMPARE_SECTORS,
                device_off as u32,
                &want,
                Duration::from_secs(15),
            )? {
                if f.payload.len() == 2 && f.status == 0 {
                    return Ok(u16::from_le_bytes([f.payload[0], f.payload[1]]));
                }
            }
        }
        Err(EcoError::Uart(format!(
            "No sector comparison reply at 0x{device_off:06X}"
        )))
    }

    pub fn dump<F>(&mut self, cancel: &AtomicBool, mut on_progress: F) -> Result<Vec<u8>>
    where
        F: FnMut(UartProgress),
    {
        self.ensure_ready()?;
        let mut img = vec![0u8; ROM_SIZE];
        let fast_empty_skip = (self.info.capabilities & CAP_FAST_WRITE) != 0;
        let empty = vec![0xFFu8; BLOCK64];
        for off in (0..ROM_SIZE).step_by(BLOCK64) {
            if cancel.load(Ordering::Relaxed) {
                return Err(EcoError::Uart("Dump cancelled".into()));
            }
            if fast_empty_skip {
                let mask = self.compare_sectors(&empty, 0, off)?;
                img[off..off + BLOCK64].fill(0xFF);
                let batch = if mask == 0xFFFF {
                    self.read_block_batch(off)?
                } else {
                    None
                };
                if let Some(batch) = batch {
                    img[off..off + BLOCK64].copy_from_slice(&batch);
                } else {
                    for i in 0..16 {
                        if (mask & (1u16 << i)) != 0 {
                            let sector_off = off + i * SECTOR;
                            let sector = self.read_bytes(sector_off, SECTOR)?;
                            img[sector_off..sector_off + SECTOR].copy_from_slice(&sector);
                        }
                    }
                }
            } else {
                let blk = self.read_bytes(off, BLOCK64)?;
                img[off..off + BLOCK64].copy_from_slice(&blk);
            }
            on_progress(UartProgress {
                phase: "read".into(),
                done: off + BLOCK64,
                total: ROM_SIZE,
                message: format!(
                    "Dumping flash {:.1} / 16.0 MiB...",
                    (off + BLOCK64) as f64 / (1024.0 * 1024.0)
                ),
            });
        }
        Ok(img)
    }

    fn write_state(&mut self) -> Result<PauFrame> {
        for _ in 0..3 {
            if let Some(f) =
                self.link
                    .request(CMD_WRITE_STATE, 0, &[], Duration::from_secs(6))?
            {
                return Ok(f);
            }
            let _ = self.link.request(CMD_HELLO, 0, &[], Duration::from_secs(3));
        }
        Err(EcoError::Uart(
            "Device stopped answering before write began (nothing written). Power-cycle and retry."
                .into(),
        ))
    }

    fn put_sector(&mut self, addr: usize, data: &[u8], fast: bool) -> Result<()> {
        let blk = self.chunk_size();
        let want = crc32_slice(&data[..SECTOR]);
        if fast && (self.info.capabilities & CAP_FAST_WRITE) != 0 && addr != 0 {
            for _retry in 0..3 {
                if let Some(c) = self.link.request(
                    CMD_WRITE_SECTOR,
                    addr as u32,
                    &data[..SECTOR],
                    Duration::from_secs(15),
                )? {
                    if c.payload.len() != 8 {
                        return Err(EcoError::Uart(format!(
                            "Sector 0x{addr:06X} rejected by flasher."
                        )));
                    }
                    let dev_crc = u32::from_le_bytes([c.payload[0], c.payload[1], c.payload[2], c.payload[3]]);
                    let st = u32::from_le_bytes([c.payload[4], c.payload[5], c.payload[6], c.payload[7]]);
                    if st == 0 && dev_crc == want {
                        return Ok(());
                    }
                    return Err(EcoError::Uart(format!(
                        "Sector 0x{addr:06X} verification mismatch (status={st}). Keep device powered on and retry."
                    )));
                }
            }
            return Err(EcoError::Uart(format!(
                "Sector 0x{addr:06X} fast write timed out. Keep device powered on and retry."
            )));
        }
        for _attempt in 0..3 {
            for o in (0..SECTOR).step_by(blk) {
                let mut ok = false;
                for _retry in 0..3 {
                    if self
                        .link
                        .request(
                            CMD_WRITE_DATA,
                            (addr + o) as u32,
                            &data[o..o + blk],
                            Duration::from_secs(5),
                        )?
                        .is_some()
                    {
                        ok = true;
                        break;
                    }
                }
                if !ok {
                    return Err(EcoError::Uart(format!(
                        "Timeout sending sector data at 0x{:06X}. Keep device powered on and retry.",
                        addr + o
                    )));
                }
            }
            let mut commit_reply = None;
            for _retry in 0..3 {
                if let Some(f) = self.link.request(
                    CMD_WRITE_COMMIT,
                    addr as u32,
                    &want.to_le_bytes(),
                    Duration::from_secs(15),
                )? {
                    commit_reply = Some(f);
                    break;
                }
            }
            let c = commit_reply.ok_or_else(|| {
                EcoError::Uart(format!(
                    "Sector 0x{addr:06X} commit timed out. Keep device powered on and retry."
                ))
            })?;
            if c.payload.len() != 8 {
                return Err(EcoError::Uart(format!(
                    "Sector 0x{addr:06X} rejected by flasher."
                )));
            }
            let dev_crc = u32::from_le_bytes([c.payload[0], c.payload[1], c.payload[2], c.payload[3]]);
            let st = u32::from_le_bytes([c.payload[4], c.payload[5], c.payload[6], c.payload[7]]);
            if st == 2 {
                // Device RAM buffer mismatch before erase: resend cleanly
                continue;
            }
            if st != 0 || dev_crc != want {
                return Err(EcoError::Uart(format!(
                    "Sector 0x{addr:06X} verification mismatch (status={st}). Keep device powered on and retry."
                )));
            }
            return Ok(());
        }
        Err(EcoError::Uart(format!(
            "Sector 0x{addr:06X} failed after 3 retries. Keep device powered on and retry."
        )))
    }

    pub fn flash<F>(
        &mut self,
        rom: &[u8],
        opts: FlashOptions,
        cancel: &AtomicBool,
        on_progress: F,
    ) -> Result<FlashReport>
    where
        F: FnMut(UartProgress),
    {
        self.flash_in_mode(rom, opts, FlashMode::Normal, cancel, on_progress)
    }

    pub fn flash_in_mode<F>(
        &mut self,
        rom: &[u8],
        opts: FlashOptions,
        mode: FlashMode,
        cancel: &AtomicBool,
        mut on_progress: F,
    ) -> Result<FlashReport>
    where
        F: FnMut(UartProgress),
    {
        validate_sonix_rom(rom)?;
        self.ensure_ready()?;
        let t0 = Instant::now();

        let image = rom;
        let image_layout = FlashLayout::detect(
            &image[..8],
            &image[ARC2_MAIN_OFFSET..ARC2_MAIN_OFFSET + 4],
            &image[MYLAB_BOOT_ARC2_OFFSET..MYLAB_BOOT_ARC2_OFFSET + 4],
            &image[MYLAB_MAIN_ARC2_OFFSET..MYLAB_MAIN_ARC2_OFFSET + 4],
        );
        let (scan_end, protected) = if mode == FlashMode::Recovery && !opts.keep_saves {
            (ROM_SIZE, &[][..])
        } else {
            let layout = image_layout.ok_or_else(|| EcoError::Uart("Unknown image layout.".into()))?;
            let live_layout = FlashLayout::detect(
                &self.read_bytes(0, 8)?,
                &self.read_bytes(ARC2_MAIN_OFFSET, 4)?,
                &self.read_bytes(MYLAB_BOOT_ARC2_OFFSET, 4)?,
                &self.read_bytes(MYLAB_MAIN_ARC2_OFFSET, 4)?,
            );
            if live_layout != Some(layout) {
                return Err(EcoError::Uart("Connected device has an unknown or different flash layout.".into()));
            }
            if mode == FlashMode::Studio && layout == FlashLayout::MyLab {
                return Err(EcoError::Uart("Direct MyLab flashing is disabled in Studio.".into()));
            }
            let archive = parse_arc2(&image[..layout.save_start()], layout.archive_start())?;
            if !archive.checksum_ok() || archive.sections.len() < 3 {
                return Err(EcoError::Uart("The image resource archive is invalid.".into()));
            }
            if opts.keep_saves && layout == FlashLayout::Paradise {
                let dev_family = edition_family(self.info.edition_id);
                let image_family = detect_rom_edition_id(image).map_or(0, edition_family);
                if image_family == 0 || dev_family == 0 || dev_family != image_family {
                    return Err(EcoError::Uart(
                        "Keep Saves requires matching, recognized Paradise edition families.".into(),
                    ));
                }
            }
            let protected = if mode == FlashMode::Recovery { &[][..] } else { layout.protected() };
            for &(start, end) in protected {
                for off in (start..end).step_by(BLOCK64) {
                    if cancel.load(Ordering::Relaxed) {
                        return Err(EcoError::Uart("Cancelled before writing".into()));
                    }
                    let len = BLOCK64.min(end - off);
                    if self.read_bytes(off, len)? != image[off..off + len] {
                        return Err(EcoError::Uart(format!(
                            "Live boot or loader bytes differ near 0x{off:06X}. Use a dump from this device."
                        )));
                    }
                }
            }
            (if opts.keep_saves { layout.save_start() } else { ROM_SIZE }, protected)
        };
        let sectors_kept_saves = (ROM_SIZE - scan_end) / SECTOR;
        let first_user = image_layout.map_or(ARC2_MAIN_OFFSET, FlashLayout::archive_start);

        let mut changed_sectors = Vec::new();
        for off in (0..scan_end).step_by(BLOCK64) {
            if cancel.load(Ordering::Relaxed) {
                return Err(EcoError::Uart("Cancelled before writing".into()));
            }
            let block_len = BLOCK64.min(scan_end - off);
            let want_block = crc32_slice(&image[off..off + block_len]);
            if !opts.only_changed {
                for s in (off..off + block_len).step_by(SECTOR) {
                    if !protected.iter().any(|&(start, end)| (start..end).contains(&s)) {
                        changed_sectors.push(s);
                    }
                }
            } else if self.crc(off, block_len)? != want_block {
                if (self.info.capabilities & CAP_FAST_WRITE) != 0 && block_len == BLOCK64 {
                    let mask = self.compare_sectors(image, off, off)?;
                    for i in 0..16 {
                        let sector_off = off + i * SECTOR;
                        if (mask & (1u16 << i)) != 0
                            && !protected.iter().any(|&(start, end)| (start..end).contains(&sector_off))
                        {
                            changed_sectors.push(sector_off);
                        }
                    }
                } else {
                    for s in (off..off + block_len).step_by(SECTOR) {
                        if protected.iter().any(|&(start, end)| (start..end).contains(&s)) {
                            continue;
                        }
                        if self.crc(s, SECTOR)? != crc32_slice(&image[s..s + SECTOR]) {
                            changed_sectors.push(s);
                        }
                    }
                }
            }
            on_progress(UartProgress {
                phase: "compare".into(),
                done: off + block_len,
                total: scan_end,
                message: format!(
                    "Comparing flash CRCs ({}/{})...",
                    (off + block_len) / BLOCK64,
                    scan_end / BLOCK64
                ),
            });
        }

        // Order sectors safely: user data (>= 0x111000) first, then 0x1000..0x111000, sector 0 last
        let mut order: Vec<usize> = Vec::with_capacity(changed_sectors.len());
        order.extend(changed_sectors.iter().copied().filter(|&s| s >= first_user));
        order.extend(
            changed_sectors
                .iter()
                .copied()
                .filter(|&s| s >= SECTOR && s < first_user),
        );
        if changed_sectors.contains(&0) {
            order.push(0);
        }

        let total_sectors = scan_end / SECTOR;
        let sectors_skipped = total_sectors.saturating_sub(order.len());

        if order.is_empty() {
            self.link.require_reply(CMD_WRITE_FINISH, &[], 10)?;
            return Ok(FlashReport {
                device: self.info.clone(),
                sectors_written: 0,
                sectors_skipped,
                sectors_kept_saves,
                verified_blocks: 0,
                elapsed_ms: t0.elapsed().as_millis() as u64,
            });
        }

        // Prepare writer state
        let st = self.write_state()?;
        let tested = st.payload.len() >= 16
            && u32::from_le_bytes([st.payload[12], st.payload[13], st.payload[14], st.payload[15]])
                != 0;
        if !tested {
            on_progress(UartProgress {
                phase: "prepare".into(),
                done: 0,
                total: 1,
                message: "Preparing flash controller...".into(),
            });
            let reply = self.link.require_reply(CMD_WRITE_TEST, &[], 15)?;
            if reply.payload != 0u32.to_le_bytes() {
                return Err(EcoError::Uart("Applet flash self-test failed.".into()));
            }
        }

        // The applet receives the input image fingerprint for the write session.
        let mut begin = [0u8; 36];
        let digest = Sha256::digest(&image);
        begin[0..32].copy_from_slice(&digest);
        begin[32..36].copy_from_slice(&crc32_slice(&image).to_le_bytes());
        self.link.require_reply(CMD_WRITE_BEGIN, &begin, 15)?;

        let total_write = order.len();
        for (i, &s) in order.iter().enumerate() {
            if cancel.load(Ordering::Relaxed) {
                return Err(EcoError::Uart(
                    "Write cancelled! Keep device powered on and flash again.".into(),
                ));
            }
            self.put_sector(s, &image[s..s + SECTOR], true)?;
            on_progress(UartProgress {
                phase: "write".into(),
                done: i + 1,
                total: total_write,
                message: format!(
                    "Flashing sector {}/{} (0x{:06X})...",
                    i + 1,
                    total_write,
                    s
                ),
            });
        }

        let mut verified_blocks = 0usize;
        if opts.verify_after {
            for off in (0..scan_end).step_by(BLOCK64) {
                let block_len = BLOCK64.min(scan_end - off);
                if (self.info.capabilities & CAP_FAST_WRITE) != 0 && block_len == BLOCK64 {
                    let mask = self.compare_sectors(image, off, off)?;
                    if mask != 0 {
                        let bad = (0..16)
                            .find(|i| (mask & (1u16 << i)) != 0)
                            .map(|i| off + i * SECTOR)
                            .unwrap_or(off);
                        return Err(EcoError::Uart(format!(
                            "Post-flash CRC verification failed at 0x{bad:06X}! Keep device powered on and retry."
                        )));
                    }
                } else {
                    let want = crc32_slice(&image[off..off + block_len]);
                    let got = self.crc(off, block_len)?;
                    if got != want {
                        return Err(EcoError::Uart(format!(
                            "Post-flash CRC verification failed at 0x{off:06X}! Keep device powered on and retry."
                        )));
                    }
                }
                verified_blocks += 1;
                on_progress(UartProgress {
                    phase: "verify".into(),
                    done: off + block_len,
                    total: scan_end,
                    message: format!(
                        "Verifying CRCs ({}/{})...",
                        verified_blocks,
                        scan_end / BLOCK64
                    ),
                });
            }
        }

        self.link.require_reply(CMD_WRITE_FINISH, &[], 15)?;

        Ok(FlashReport {
            device: self.info.clone(),
            sectors_written: total_write,
            sectors_skipped,
            sectors_kept_saves,
            verified_blocks,
            elapsed_ms: t0.elapsed().as_millis() as u64,
        })
    }
}

/// Convenience helper: connect and dump full 16 MiB ROM.
pub fn dump_from_port<F>(
    port_name: &str,
    cancel: &AtomicBool,
    mut on_progress: F,
) -> Result<(Vec<u8>, DeviceInfo)>
where
    F: FnMut(UartProgress),
{
    let mut dev = ParadiseDevice::connect(port_name, cancel, &mut on_progress)?;
    let rom = dev.dump(cancel, &mut on_progress)?;
    Ok((rom, dev.info))
}

/// Convenience helper: connect and flash 16 MiB ROM (delta-only + Keep Saves by default).
pub fn flash_to_port<F>(
    port_name: &str,
    rom: &[u8],
    opts: FlashOptions,
    cancel: &AtomicBool,
    on_progress: F,
) -> Result<FlashReport>
where
    F: FnMut(UartProgress),
{
    flash_to_port_in_mode(port_name, rom, opts, FlashMode::Normal, cancel, on_progress)
}

pub fn flash_to_port_in_mode<F>(
    port_name: &str,
    rom: &[u8],
    opts: FlashOptions,
    mode: FlashMode,
    cancel: &AtomicBool,
    mut on_progress: F,
) -> Result<FlashReport>
where
    F: FnMut(UartProgress),
{
    let mut dev = ParadiseDevice::connect(port_name, cancel, &mut on_progress)?;
    dev.flash_in_mode(rom, opts, mode, cancel, &mut on_progress)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cobs_roundtrip_with_zeros() {
        let data = [0u8, 1, 2, 0, 0, 255, 42, 0];
        let enc = cobs_encode(&data);
        assert_eq!(enc[0], 0);
        assert_eq!(*enc.last().unwrap(), 0);
        assert!(!enc[1..enc.len() - 1].contains(&0));
        let dec = cobs_decode(&enc[1..enc.len() - 1]);
        assert_eq!(dec, data);
    }

    #[test]
    fn pau1_frame_roundtrip() {
        let payload = [0xDE, 0xAD, 0xBE, 0xEF];
        let wire = encode_pau_frame(0x1234_5678, CMD_READ, 7, 0x0011_1000, &payload);
        let dec = cobs_decode(&wire[1..wire.len() - 1]);
        let f = parse_pau_frame(&dec).expect("valid PAU1 frame");
        assert_eq!(f.cmd, CMD_READ);
        assert_eq!(f.seq, 7);
        assert_eq!(f.off, 0x0011_1000);
        assert_eq!(f.payload, payload);
    }

    #[test]
    fn pau1_requires_known_version_and_exact_frame_length() {
        let wire = encode_pau_frame(42, CMD_WRITE_BEGIN, 7, 0, &[]);
        let frame = cobs_decode(&wire[1..wire.len() - 1]);
        let mut wrong_version = frame.clone();
        wrong_version[5] = 2;
        let crc = crc32_slice(&wrong_version[..24]);
        wrong_version[24..].copy_from_slice(&crc.to_le_bytes());
        assert!(parse_pau_frame(&wrong_version).is_none());
        assert!(parse_pau_frame(&[frame, vec![0]].concat()).is_none());
    }

    #[test]
    fn flash_layouts_have_distinct_partition_boundaries() {
        let paradise = FlashLayout::detect(b"SONIXDEV", b"ARC2", b"----", b"----").unwrap();
        let mylab = FlashLayout::detect(b"SONIXDEV", b"----", b"ARC2", b"ARC2").unwrap();
        assert_eq!(paradise.save_start(), 0xD29000);
        assert_eq!(mylab.save_start(), 0xCA0000);
        assert_eq!((paradise.save_start() - mylab.save_start()) / SECTOR, 137);
        assert!(FlashLayout::detect(b"SONIXDEV", b"ARC2", b"ARC2", b"ARC2").is_none());
        assert!(FlashLayout::detect(b"SONIXDEV", b"----", b"ARC2", b"----").is_none());
    }

    #[test]
    fn pdlo_header_and_flashapp_embedded() {
        assert_eq!(FLASHAPP_BIN.len(), 33_240);
        let pdlo = build_pdlo(FLASHAPP_BIN);
        assert_eq!(pdlo.len(), 16 + IMAGE_SIZE);
        let (_, _, xor_mask) = derive_link_values();
        let w0 = u32::from_le_bytes([pdlo[0], pdlo[1], pdlo[2], pdlo[3]]) ^ xor_mask;
        assert_eq!(&w0.to_le_bytes(), b"PDLO");
    }
}
