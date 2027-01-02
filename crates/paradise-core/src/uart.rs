use std::collections::VecDeque;
use std::io::{Read, Write};
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant};

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

use crate::arc2::parse_arc2;
use crate::rom::{
    sha256_hex, validate_sonix_rom, EcoError, Result, ARC2_MAIN_OFFSET, DPD_END, DPD_START,
    MYLAB_BOOT_ARC2_OFFSET, MYLAB_MAIN_ARC2_OFFSET, MYLAB_SAVE_AREA_START,
    MYLAB_XIP_FILE_START, PRAM_END, ROM_SIZE, SAVE_AREA_START,
};

/// GPL-3.0-or-later RAM-only flasher applet (`flashapp.bin`, originally from Paramix Studio).
/// Executed in device PRAM via the Paradise download screen; never written to flash unless requested.
pub const FLASHAPP_BIN: &[u8] = include_bytes!("../../../firmware/flashapp.bin");

pub const UART_BAUD: u32 = 460_800;
pub const UART_FAST_BAUD: u32 = 921_600;
const UART_BAUD_TIERS: &[(u32, u32)] = &[
    (2_000_000, 6),
    (1_500_000, 8),
    (921_600, 13),
];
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

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FlashOptions {
    pub only_changed: bool,
    pub keep_saves: bool,
    pub verify_after: bool,
    #[serde(default)]
    pub expected_image_sha256: Option<String>,
    #[serde(default)]
    pub existing_backup_fingerprint: Option<String>,
    #[serde(default)]
    pub existing_backup_sha256: Option<String>,
}

impl Default for FlashOptions {
    fn default() -> Self {
        Self {
            only_changed: true,
            keep_saves: true,
            verify_after: true,
            expected_image_sha256: None,
            existing_backup_fingerprint: None,
            existing_backup_sha256: None,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ProtectedRegionHashes {
    pub boot_pram_sha256: String,
    pub dpd_sha256: String,
    pub saves_sha256: String,
    pub unit_fingerprint: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SectorRangeSummary {
    pub start: usize,
    pub end: usize,
    pub sectors: usize,
    pub region: String,
    pub label: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PreflightPlan {
    pub device: DeviceInfo,
    pub image_sha256: String,
    pub unit_fingerprint: String,
    pub backup_sha256: String,
    pub only_changed: bool,
    pub keep_saves: bool,
    pub order: Vec<usize>,
    pub written_ranges: Vec<SectorRangeSummary>,
    pub sectors_to_write: usize,
    pub sectors_skipped: usize,
    pub protected_scheduled: usize,
    pub protected_before: ProtectedRegionHashes,
}

const TOTP_VAULT_SECTOR: usize = 0xD20000;

fn splice_live_totp_vault<'a>(live: &[u8], image: &'a [u8]) -> Result<std::borrow::Cow<'a, [u8]>> {
    let range = TOTP_VAULT_SECTOR..TOTP_VAULT_SECTOR + SECTOR;
    if !live[range.clone()].starts_with(b"T2FA") {
        return Ok(std::borrow::Cow::Borrowed(image));
    }
    let archive_end = ARC2_MAIN_OFFSET
        + parse_arc2(&image[..SAVE_AREA_START], ARC2_MAIN_OFFSET)?.total_size();
    let candidate_vault = &image[range.clone()];
    if archive_end > TOTP_VAULT_SECTOR
        || !(candidate_vault.starts_with(b"T2FA") || candidate_vault.iter().all(|&b| b == 0xFF))
    {
        return Err(EcoError::Uart(
            "This build overlaps the device’s 2FA vault. Choose settings that free more space before updating.".into(),
        ));
    }
    let mut out = image.to_vec();
    out[range.clone()].copy_from_slice(&live[range]);
    Ok(std::borrow::Cow::Owned(out))
}

// Derive the Studio plan from the same full read used for the backup.
// Appended helpers must exist before a changed call site can reach them.
fn studio_order(live: &[u8], image: &[u8]) -> Vec<usize> {
    let end = live[..DPD_START].iter().rposition(|&b| b != 0xff).map_or(0, |p| p + 1);
    let appended = image[end..DPD_START].iter().any(|&b| b != 0xff);
    let mut order: Vec<_> = (PRAM_END..SAVE_AREA_START).step_by(SECTOR)
        .filter(|&s| !(DPD_START..DPD_END).contains(&s) && live[s..s+SECTOR] != image[s..s+SECTOR])
        .collect();
    order.sort_by_key(|&s| if s >= ARC2_MAIN_OFFSET { 1 } else if appended && s + SECTOR > end { 0 } else { 2 });
    order
}

pub fn format_sector_ranges(sectors: &[usize]) -> Vec<SectorRangeSummary> {
    if sectors.is_empty() {
        return Vec::new();
    }
    let mut sorted = sectors.to_vec();
    sorted.sort_unstable();
    let mut out = Vec::new();
    let mut start = sorted[0];
    let mut prev = sorted[0];
    let push_one = |out: &mut Vec<SectorRangeSummary>, s: usize, p: usize| {
        let end = p + SECTOR - 1;
        let count = (p - s) / SECTOR + 1;
        let region = if s < DPD_START {
            "XIP"
        } else if s < SAVE_AREA_START {
            "ARC2"
        } else {
            "SAVES"
        };
        out.push(SectorRangeSummary {
            start: s,
            end,
            sectors: count,
            region: region.to_string(),
            label: format!("0x{s:06X}–0x{end:06X} ({count})"),
        });
    };
    for &s in &sorted[1..] {
        if s == prev + SECTOR {
            prev = s;
        } else {
            push_one(&mut out, start, prev);
            start = s;
            prev = s;
        }
    }
    push_one(&mut out, start, prev);
    out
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

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum FlashFinalization {
    Acknowledged,
    Unconfirmed,
    Rejected,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct FlashReport {
    pub device: DeviceInfo,
    pub image_sha256: String,
    pub backup_sha256: String,
    pub sectors_written: usize,
    pub written_ranges: Vec<SectorRangeSummary>,
    pub sectors_skipped: usize,
    pub sectors_kept_saves: usize,
    pub verified_blocks: usize,
    pub verified_written_sectors: usize,
    pub protected_before: Option<ProtectedRegionHashes>,
    pub protected_after: Option<ProtectedRegionHashes>,
    pub protected_hashes_verified: bool,
    pub write_verified: bool,
    pub boot_and_save_verified: bool,
    pub finalization: FlashFinalization,
    pub finalization_detail: Option<String>,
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

trait SerialTransport: Read + Write + Send {
    fn set_baud_rate(&mut self, baud: u32) -> std::io::Result<()>;
    fn clear_all(&mut self);
}

impl SerialTransport for Box<dyn serialport::SerialPort> {
    fn set_baud_rate(&mut self, baud: u32) -> std::io::Result<()> {
        self.as_mut()
            .set_baud_rate(baud)
            .map_err(|e| std::io::Error::new(std::io::ErrorKind::Other, e.to_string()))
    }

    fn clear_all(&mut self) {
        let _ = self.as_mut().clear(serialport::ClearBuffer::All);
    }
}

struct SerialLink {
    port: Box<dyn SerialTransport>,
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
    fn from_transport(port: Box<dyn SerialTransport>) -> Self {
        let now_seed = Instant::now().elapsed().subsec_nanos() ^ 0x51A7_9E13;
        Self {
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
        }
    }

    fn open(port_name: &str) -> Result<Self> {
        let port = serialport::new(port_name, UART_BAUD)
            .data_bits(serialport::DataBits::Eight)
            .parity(serialport::Parity::None)
            .stop_bits(serialport::StopBits::One)
            .timeout(Duration::from_millis(40))
            .open()
            .map_err(|e| EcoError::Uart(format!("Failed to open {port_name}: {e}")))?;

        Ok(Self::from_transport(Box::new(port)))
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
        self.port.clear_all();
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

    fn request_reply(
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
                    return Ok(Some(f));
                }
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
        let response = self.request_reply(cmd, off, payload, timeout)?;
        if let Some(frame) = &response {
            if frame.status != 0 {
                return Err(EcoError::Uart(format!(
                    "Flasher rejected command {cmd} at 0x{off:06X} (status {}).",
                    frame.status
                )));
            }
        }
        Ok(response)
    }

    fn finish_write(&mut self) -> (FlashFinalization, Option<String>) {
        use FlashFinalization::{Acknowledged, Rejected, Unconfirmed};
        match self.request_reply(CMD_WRITE_FINISH, 0, &[], Duration::from_secs(15)) {
            Ok(Some(reply)) if reply.status != 0 => (Rejected, Some(format!("Device status {}.", reply.status))),
            Ok(Some(reply)) if reply.payload.is_empty() => (Acknowledged, None),
            Ok(Some(_)) => (Unconfirmed, Some("The finish reply was malformed.".into())),
            Ok(None) => (Unconfirmed, Some("The device did not reply to the finish command.".into())),
            Err(err) => (Unconfirmed, Some(err.to_string())),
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

    fn negotiate_fast_baud(&mut self, max_baud: u32) -> Result<bool> {
        if (self.info.capabilities & CAP_SET_BAUD) == 0 {
            return Ok(false);
        }
        for &(baud, div) in UART_BAUD_TIERS {
            if baud > max_baud { continue; }
            if self.link.baud == baud {
                self.info.baud_rate = baud;
                return Ok(true);
            }
            let Some(reply) = self.link.request_reply(
                CMD_SET_BAUD,
                0,
                &div.to_le_bytes(),
                Duration::from_millis(1500),
            )? else {
                return Err(EcoError::Uart("Speed change unconfirmed. Keep power connected and reconnect before writing.".into()));
            };
            if reply.status != 0 { continue; }

            std::thread::sleep(Duration::from_millis(30));
            let switched = self.link.set_baud(baud).is_ok();
            self.link.clear();
            if switched {
                for _ in 0..2 {
                    if Self::try_hello(&mut self.link, Duration::from_millis(900), self.info.app_loaded)?
                        .is_some()
                    {
                        self.info.baud_rate = baud;
                        return Ok(true);
                    }
                }
                let _ = self.link.set_baud(UART_BAUD);
                self.link.clear();
            } else {
                let _ = self.link.set_baud(UART_BAUD);
            }

            let deadline = Instant::now() + Duration::from_secs(8);
            let mut recovered = false;
            while Instant::now() < deadline {
                if Self::try_hello(&mut self.link, Duration::from_millis(1200), self.info.app_loaded)?
                    .is_some()
                {
                    self.info.baud_rate = UART_BAUD;
                    recovered = true;
                    break;
                }
            }
            if !recovered {
                return Err(EcoError::Uart(
                    "Flasher did not answer after fast-baud fallback. Keep power connected and check the adapter.".into(),
                ));
            }
        }
        Ok(false)
    }

    fn finalize_connection(&mut self, max_baud: u32) -> Result<()> {
        // A previous session can leave the RAM applet running above the new limit.
        if self.link.baud > max_baud {
            let unconfirmed = || EcoError::Uart("Could not confirm 460,800 baud. Keep power connected. No write started.".into());
            if self.info.capabilities & CAP_SET_BAUD == 0 { return Err(unconfirmed()); }
            self.link.request(CMD_SET_BAUD, 0, &26u32.to_le_bytes(), Duration::from_millis(1500))?
                .ok_or_else(unconfirmed)?;
            std::thread::sleep(Duration::from_millis(30));
            self.link.set_baud(UART_BAUD)?;
            self.link.clear();
            self.info = Self::try_hello(&mut self.link, Duration::from_millis(1500), self.info.app_loaded)?
                .ok_or_else(unconfirmed)?;
        }
        if self.link.baud == UART_BAUD && max_baud > UART_BAUD {
            self.negotiate_fast_baud(max_baud)?;
        }
        self.detect_live_edition();
        Ok(())
    }

    pub fn connect<F>(port_name: &str, cancel: &AtomicBool, on_progress: F) -> Result<Self>
    where
        F: FnMut(UartProgress),
    {
        Self::connect_with_limit(port_name, 2_000_000, cancel, on_progress)
    }

    pub fn connect_with_limit<F>(port_name: &str, max_baud: u32, cancel: &AtomicBool, mut on_progress: F) -> Result<Self>
    where
        F: FnMut(UartProgress),
    {
        if !matches!(max_baud, UART_BAUD | UART_FAST_BAUD | 2_000_000) {
            return Err(EcoError::Uart("Invalid serial speed.".into()));
        }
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
            dev.finalize_connection(max_baud)?;
            return Ok(dev);
        }

        // The applet can still be at a faster rate from an earlier session.
        for &(baud, _) in UART_BAUD_TIERS {
            if link.set_baud(baud).is_ok() {
                link.clear();
                if let Some(info) = Self::try_hello(&mut link, Duration::from_millis(900), false)? {
                    let mut dev = Self { link, info };
                    dev.info.baud_rate = baud;
                    dev.finalize_connection(max_baud)?;
                    return Ok(dev);
                }
            }
        }
        let _ = link.set_baud(UART_BAUD);
        link.clear();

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
                dev.finalize_connection(max_baud)?;
                return Ok(dev);
            }
        }
        Err(EcoError::Uart(
            "Flasher applet was sent to RAM but did not reply to HELLO. Keep power connected and check the adapter."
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
            let deadlines_ms = [1500, 1500, 3000, 6000, 6000];
            for (attempt, deadline) in deadlines_ms.into_iter().enumerate() {
                if attempt != 0 {
                    self.link.clear();
                    std::thread::sleep(Duration::from_millis(250));
                    self.link.clear();
                    self.link.write_all(&[0])?;
                }
                if let Some(f) = self.link.request(
                    CMD_READ,
                    (off + o) as u32,
                    &(take as u32).to_le_bytes(),
                    Duration::from_millis(deadline),
                )? {
                    if f.payload.len() == take {
                        got = Some(f.payload);
                        break;
                    }
                }
            }
            let payload = got.ok_or_else(|| {
                EcoError::Uart(format!("Flash read failed at 0x{:06X} after {} attempts.", off + o, deadlines_ms.len()))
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
            "Device stopped answering before write began (nothing written). Keep power connected and check the adapter."
                .into(),
        ))
    }

    fn write_chunked_once(&mut self, addr: usize, data: &[u8], want: u32) -> Result<Option<(u32, u32)>> {
        let blk = self.chunk_size();
        for o in (0..SECTOR).step_by(blk) {
            let mut ok = false;
            for _retry in 0..2 {
                if let Some(r) = self.link.request(
                    CMD_WRITE_DATA,
                    (addr + o) as u32,
                    &data[o..o + blk],
                    Duration::from_secs(5),
                )? {
                    if r.status != 0 {
                        return Err(EcoError::Uart(format!(
                            "CMD_WRITE_DATA rejected at 0x{:06X} (status={}).",
                            addr + o,
                            r.status
                        )));
                    }
                    ok = true;
                    break;
                }
            }
            if !ok {
                return Err(EcoError::Uart(format!(
                    "Timeout sending sector data at 0x{:06X} before commit. Stopping immediately.",
                    addr + o
                )));
            }
        }
        let Some(c) = self.link.request(
            CMD_WRITE_COMMIT,
            addr as u32,
            &want.to_le_bytes(),
            Duration::from_secs(15),
        )? else {
            return Ok(None);
        };
        if c.status != 0 || c.payload.len() != 8 {
            return Err(EcoError::Uart(format!(
                "Sector 0x{addr:06X} commit reply invalid (status={}, len={}).",
                c.status,
                c.payload.len()
            )));
        }
        let dev_crc = u32::from_le_bytes([c.payload[0], c.payload[1], c.payload[2], c.payload[3]]);
        let st = u32::from_le_bytes([c.payload[4], c.payload[5], c.payload[6], c.payload[7]]);
        Ok(Some((dev_crc, st)))
    }

    fn inspect_sector_after_timeout<F>(
        &mut self,
        addr: usize,
        data: &[u8],
        previous: Option<&[u8]>,
        phase_label: &str,
        on_progress: &mut F,
    ) -> Result<bool>
    where
        F: FnMut(UartProgress),
    {
        on_progress(UartProgress {
            phase: "recover_check".into(),
            done: 0,
            total: 1,
            message: format!(
                "Sector 0x{addr:06X} {phase_label} timed out — outcome UNKNOWN. Reading sector from flash before deciding..."
            ),
        });
        self.link.clear();
        let live = self.read_bytes(addr, SECTOR).map_err(|e| {
            EcoError::Uart(format!(
                "Write interrupted at 0x{addr:06X}: {phase_label} timed out and sector readback failed ({e}). Flash state is UNKNOWN. Keep device powered on; do NOT blindly retry."
            ))
        })?;
        if live == data[..SECTOR] {
            on_progress(UartProgress {
                phase: "recover_check".into(),
                done: 1,
                total: 1,
                message: format!(
                    "Sector 0x{addr:06X} readback matched intended bytes after ACK timeout — no redundant erase needed."
                ),
            });
            return Ok(true);
        }
        if previous != Some(live.as_slice()) {
            let message = if previous.is_some() {
                "The sector contains unexpected bytes."
            } else {
                "The original sector bytes are unavailable for a safe retry."
            };
            return Err(EcoError::Uart(format!(
                "Write interrupted at 0x{addr:06X}. {message} Keep device powered on."
            )));
        }
        on_progress(UartProgress {
            phase: "recover_check".into(),
            done: 1,
            total: 1,
            message: format!(
                "Sector 0x{addr:06X} still matches the verified recovery copy."
            ),
        });
        Ok(false)
    }

    fn put_sector<F>(&mut self, addr: usize, data: &[u8], previous: Option<&[u8]>, on_progress: &mut F) -> Result<()>
    where
        F: FnMut(UartProgress),
    {
        if data.len() < SECTOR {
            return Err(EcoError::Uart(format!("Short sector buffer at 0x{addr:06X}")));
        }
        let want = crc32_slice(&data[..SECTOR]);
        if (self.info.capabilities & CAP_FAST_WRITE) != 0 && addr != 0 {
            if let Some(c) = self.link.request(
                CMD_WRITE_SECTOR,
                addr as u32,
                &data[..SECTOR],
                Duration::from_secs(15),
            )? {
                if c.status != 0 || c.payload.len() != 8 {
                    return Err(EcoError::Uart(format!(
                        "Sector 0x{addr:06X} fast-write reply invalid (status={}, len={}).",
                        c.status,
                        c.payload.len()
                    )));
                }
                let dev_crc = u32::from_le_bytes([c.payload[0], c.payload[1], c.payload[2], c.payload[3]]);
                let st = u32::from_le_bytes([c.payload[4], c.payload[5], c.payload[6], c.payload[7]]);
                if st == 0 && dev_crc == want {
                    return Ok(());
                }
                return Err(EcoError::Uart(format!(
                    "Sector 0x{addr:06X} verification mismatch (status={st}, crc=0x{dev_crc:08X} != 0x{want:08X}). Keep device powered on and inspect before retrying."
                )));
            }
            if self.inspect_sector_after_timeout(addr, data, previous, "fast write", on_progress)? {
                return Ok(());
            }
            let Some((dev_crc, st)) = self.write_chunked_once(addr, data, want)? else {
                if self.inspect_sector_after_timeout(addr, data, previous, "retry", on_progress)? {
                    return Ok(());
                }
                return Err(EcoError::Uart(format!(
                    "Controlled retry timed out at 0x{addr:06X}. Stopping immediately (no further retries)."
                )));
            };
            if st != 0 || dev_crc != want {
                return Err(EcoError::Uart(format!(
                    "Controlled retry mismatch at 0x{addr:06X} (status={st}). Stopping immediately."
                )));
            }
            return Ok(());
        }
        for attempt in 0..2 {
            match self.write_chunked_once(addr, data, want)? {
                Some((dev_crc, st)) => {
                    if st == 2 && attempt == 0 {
                        // Applet RAM buffer CRC mismatch before erase: safe to resend RAM buffer once
                        continue;
                    }
                    if st != 0 || dev_crc != want {
                        return Err(EcoError::Uart(format!(
                            "Sector 0x{addr:06X} verification mismatch (status={st}, crc=0x{dev_crc:08X} != 0x{want:08X}). Keep device powered on."
                        )));
                    }
                    return Ok(());
                }
                None => {
                    if self.inspect_sector_after_timeout(addr, data, previous, "commit", on_progress)? {
                        return Ok(());
                    }
                    if attempt == 1 {
                        return Err(EcoError::Uart(format!(
                            "Sector 0x{addr:06X} failed after timeout + 1 controlled retry. Stopping immediately."
                        )));
                    }
                }
            }
        }
        Err(EcoError::Uart(format!(
            "Sector 0x{addr:06X} failed to verify."
        )))
    }

    pub fn hash_paradise_protected<F>(
        &mut self,
        cancel: &AtomicBool,
        label: &str,
        on_progress: &mut F,
    ) -> Result<(ProtectedRegionHashes, Vec<u8>, Vec<u8>)>
    where
        F: FnMut(UartProgress),
    {
        if cancel.load(Ordering::Relaxed) {
            return Err(EcoError::Uart("Cancelled while hashing protected regions".into()));
        }
        on_progress(UartProgress {
            phase: "protect_hash".into(),
            done: 0,
            total: 3,
            message: format!("{label}: Boot/PRAM (0x000000–0x010FFF)..."),
        });
        let boot_pram = self.read_bytes(0, PRAM_END)?;
        on_progress(UartProgress {
            phase: "protect_hash".into(),
            done: 1,
            total: 3,
            message: format!("{label}: DPD (0x110000–0x110FFF)..."),
        });
        let dpd = self.read_bytes(DPD_START, DPD_END - DPD_START)?;
        if cancel.load(Ordering::Relaxed) {
            return Err(EcoError::Uart("Cancelled while hashing protected regions".into()));
        }
        on_progress(UartProgress {
            phase: "protect_hash".into(),
            done: 2,
            total: 3,
            message: format!("{label}: Saves (0xD29000–0xFFFFFF)..."),
        });
        let saves = self.read_bytes(SAVE_AREA_START, ROM_SIZE - SAVE_AREA_START)?;
        let boot_pram_sha256 = sha256_hex(&boot_pram);
        let dpd_sha256 = sha256_hex(&dpd);
        let saves_sha256 = sha256_hex(&saves);
        let unit_fingerprint = format!("{boot_pram_sha256}:{dpd_sha256}");
        on_progress(UartProgress {
            phase: "protect_hash".into(),
            done: 3,
            total: 3,
            message: format!("{label}: SHA-256 verified."),
        });
        Ok((
            ProtectedRegionHashes {
                boot_pram_sha256,
                dpd_sha256,
                saves_sha256,
                unit_fingerprint,
            },
            boot_pram,
            dpd,
        ))
    }

    pub fn preflight_paradise<F>(
        &mut self,
        rom: &[u8],
        opts: &FlashOptions,
        mode: FlashMode,
        cancel: &AtomicBool,
        mut on_progress: F,
    ) -> Result<(PreflightPlan, Option<Vec<u8>>)>
    where
        F: FnMut(UartProgress),
    {
        validate_sonix_rom(rom)?;
        self.ensure_ready()?;
        if mode == FlashMode::Studio && (!opts.only_changed || !opts.verify_after) {
            return Err(EcoError::Uart("Delta writes and verification are mandatory in Studio.".into()));
        }
        if mode == FlashMode::Studio && !opts.keep_saves {
            return Err(EcoError::Uart(
                "Save preservation is mandatory in Studio and cannot be disabled.".into(),
            ));
        }
        let image_sha256 = sha256_hex(rom);
        if let Some(ref exp) = opts.expected_image_sha256 {
            if exp != &image_sha256 {
                return Err(EcoError::Uart(
                    "Image SHA-256 mismatch against expected build fingerprint. Rebuild before flashing.".into(),
                ));
            }
        }
        let layout = FlashLayout::detect(
            &rom[..8],
            &rom[ARC2_MAIN_OFFSET..ARC2_MAIN_OFFSET + 4],
            &rom[MYLAB_BOOT_ARC2_OFFSET..MYLAB_BOOT_ARC2_OFFSET + 4],
            &rom[MYLAB_MAIN_ARC2_OFFSET..MYLAB_MAIN_ARC2_OFFSET + 4],
        )
        .ok_or_else(|| EcoError::Uart("Unknown image layout.".into()))?;
        if layout != FlashLayout::Paradise {
            return Err(EcoError::Uart(
                "Studio preflight supports Tamagotchi Paradise (Wave 1/2/3) only.".into(),
            ));
        }
        let live_layout = FlashLayout::detect(
            &self.read_bytes(0, 8)?,
            &self.read_bytes(ARC2_MAIN_OFFSET, 4)?,
            &self.read_bytes(MYLAB_BOOT_ARC2_OFFSET, 4)?,
            &self.read_bytes(MYLAB_MAIN_ARC2_OFFSET, 4)?,
        );
        if live_layout != Some(FlashLayout::Paradise) {
            return Err(EcoError::Uart(
                "Connected device has an unknown or mismatched flash layout. Refusing to write.".into(),
            ));
        }
        let archive = parse_arc2(&rom[..SAVE_AREA_START], ARC2_MAIN_OFFSET)?;
        if !archive.checksum_ok() || archive.sections.len() < 3 {
            return Err(EcoError::Uart("The image resource archive is invalid.".into()));
        }
        let dev_family = edition_family(self.info.edition_id);
        let image_family = detect_rom_edition_id(rom).map_or(0, edition_family);
        if image_family == 0 || dev_family == 0 || dev_family != image_family {
            return Err(EcoError::Uart(
                "Refusing to write: connected device edition family does not match candidate image.".into(),
            ));
        }

        let live_boot_pram = self.read_bytes(0, PRAM_END)?;
        if live_boot_pram != rom[0..PRAM_END] {
            return Err(EcoError::Uart(
                "Live Boot/PRAM (0x000000–0x010FFF) differs from candidate image. Use a dump from this device.".into(),
            ));
        }
        let live_dpd = self.read_bytes(DPD_START, DPD_END - DPD_START)?;
        if live_dpd != rom[DPD_START..DPD_END] {
            return Err(EcoError::Uart(
                "Live DPD (0x110000–0x110FFF) differs from candidate image. Use a dump from this device.".into(),
            ));
        }
        let boot_pram_sha256 = sha256_hex(&live_boot_pram);
        let dpd_sha256 = sha256_hex(&live_dpd);
        let unit_fingerprint = format!("{boot_pram_sha256}:{dpd_sha256}");

        let (backup_sha256, backup_bytes, saves_sha256) = {
            let mut bk = rom.to_vec();
            for off in (0..ROM_SIZE).step_by(BLOCK64) {
                if cancel.load(Ordering::Relaxed) {
                    return Err(EcoError::Uart("Cancelled while preparing the recovery copy.".into()));
                }
                let block = &mut bk[off..off + BLOCK64];
                if self.crc(off, BLOCK64)? != crc32_slice(block) {
                    block.copy_from_slice(&self.read_bytes(off, BLOCK64)?);
                }
                on_progress(UartProgress {
                    phase: "backup".into(),
                    done: off + BLOCK64,
                    total: ROM_SIZE,
                    message: "Checking the device and preparing its recovery copy…".into(),
                });
            }
            validate_sonix_rom(&bk)?;
            if sha256_hex(&bk[0..PRAM_END]) != boot_pram_sha256
                || sha256_hex(&bk[DPD_START..DPD_END]) != dpd_sha256
            {
                return Err(EcoError::Uart(
                    "Mandatory pre-flash backup Boot/PRAM or DPD hash mismatched live preflight read.".into(),
                ));
            }
            let bsha = sha256_hex(&bk);
            let ssha = sha256_hex(&bk[SAVE_AREA_START..ROM_SIZE]);
            (bsha, Some(bk), ssha)
        };

        let protected = FlashLayout::Paradise.protected();
        let scan_end = SAVE_AREA_START;
        let live = backup_bytes.as_deref().expect("recovery snapshot captured");
        let target = splice_live_totp_vault(live, rom)?;
        let order = studio_order(live, &target);
        for &s in &order {
            if protected.iter().any(|&(a, b)| (a..b).contains(&s)) || s >= SAVE_AREA_START {
                return Err(EcoError::Uart(format!(
                    "Safety violation: protected sector 0x{s:06X} appeared in write schedule!"
                )));
            }
        }
        let sectors_skipped = (scan_end / SECTOR).saturating_sub(order.len());
        let written_ranges = format_sector_ranges(&order);
        let plan = PreflightPlan {
            device: self.info.clone(),
            image_sha256,
            unit_fingerprint: unit_fingerprint.clone(),
            backup_sha256,
            only_changed: opts.only_changed,
            keep_saves: true,
            sectors_to_write: order.len(),
            written_ranges,
            order,
            sectors_skipped,
            protected_scheduled: 0,
            protected_before: ProtectedRegionHashes {
                boot_pram_sha256,
                dpd_sha256,
                saves_sha256,
                unit_fingerprint,
            },
        };
        Ok((plan, backup_bytes))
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
        on_progress: F,
    ) -> Result<FlashReport>
    where
        F: FnMut(UartProgress),
    {
        self.flash_with_snapshot(rom, opts, mode, None, cancel, on_progress)
    }

    pub fn flash_with_snapshot<F>(
        &mut self,
        rom: &[u8],
        opts: FlashOptions,
        mode: FlashMode,
        snapshot: Option<&[u8]>,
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
        let image_sha256 = sha256_hex(image);

        if let Some(ref exp) = opts.expected_image_sha256 {
            if exp != &image_sha256 {
                return Err(EcoError::Uart(
                    "Stale image: candidate SHA-256 does not match preflight build fingerprint.".into(),
                ));
            }
        }
        if mode == FlashMode::Studio && (!opts.only_changed || !opts.verify_after) {
            return Err(EcoError::Uart("Delta writes and verification are mandatory in Studio.".into()));
        }
        if mode == FlashMode::Studio && !opts.keep_saves {
            return Err(EcoError::Uart(
                "Save preservation is mandatory in Studio and cannot be disabled.".into(),
            ));
        }

        let image_layout = FlashLayout::detect(
            &image[..8],
            &image[ARC2_MAIN_OFFSET..ARC2_MAIN_OFFSET + 4],
            &image[MYLAB_BOOT_ARC2_OFFSET..MYLAB_BOOT_ARC2_OFFSET + 4],
            &image[MYLAB_MAIN_ARC2_OFFSET..MYLAB_MAIN_ARC2_OFFSET + 4],
        );
        let mut protected_before: Option<ProtectedRegionHashes> = None;
        let backup_sha256 = opts.existing_backup_sha256.clone().unwrap_or_default();

        let (scan_end, protected, is_paradise_protected_audit) = if mode == FlashMode::Recovery && !opts.keep_saves {
            (ROM_SIZE, &[][..], false)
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
            if layout == FlashLayout::Paradise && mode != FlashMode::Recovery {
                let (pre_hashes, live_bp, live_dpd) =
                    self.hash_paradise_protected(cancel, "Pre-write protected check", &mut on_progress)?;
                if live_bp != image[0..PRAM_END] {
                    return Err(EcoError::Uart(
                        "Live Boot/PRAM (0x000000–0x010FFF) differs from candidate image. Use a dump from this device.".into(),
                    ));
                }
                if live_dpd != image[DPD_START..DPD_END] {
                    return Err(EcoError::Uart(
                        "Live DPD (0x110000–0x110FFF) differs from candidate image. Use a dump from this device.".into(),
                    ));
                }
                if mode == FlashMode::Studio {
                    if opts.existing_backup_fingerprint.as_deref() != Some(pre_hashes.unit_fingerprint.as_str())
                        || backup_sha256.is_empty()
                    {
                        return Err(EcoError::Uart(
                            "Studio requires a verified 16 MiB pre-flash backup matching this exact device before writing.".into(),
                        ));
                    }
                }
                protected_before = Some(pre_hashes);
            } else {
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
            }
            (
                if opts.keep_saves { layout.save_start() } else { ROM_SIZE },
                protected,
                layout == FlashLayout::Paradise && mode != FlashMode::Recovery,
            )
        };
        let sectors_kept_saves = (ROM_SIZE - scan_end) / SECTOR;
        let first_user = image_layout.map_or(ARC2_MAIN_OFFSET, FlashLayout::archive_start);

        let studio_live = if mode == FlashMode::Studio {
            let live = if let Some(snapshot) = snapshot {
                if snapshot.len() != ROM_SIZE || sha256_hex(snapshot) != backup_sha256 {
                    return Err(EcoError::Uart("Recovery snapshot does not match the device check.".into()));
                }
                for off in (0..ROM_SIZE).step_by(BLOCK64) {
                    if cancel.load(Ordering::Relaxed) {
                        return Err(EcoError::Uart("Cancelled before writing.".into()));
                    }
                    if self.crc(off, BLOCK64)? != crc32_slice(&snapshot[off..off + BLOCK64]) {
                        return Err(EcoError::Uart(format!(
                            "Device contents changed after preflight at 0x{off:06X}. No writes allowed."
                        )));
                    }
                    on_progress(UartProgress {
                        phase: "verify".into(),
                        done: off + BLOCK64,
                        total: ROM_SIZE,
                        message: "Checking the device against the recovery copy…".into(),
                    });
                }
                std::borrow::Cow::Borrowed(snapshot)
            } else {
                let live = self.dump(cancel, &mut on_progress)?;
                if sha256_hex(&live) != backup_sha256 {
                    return Err(EcoError::Uart("Device contents changed after preflight. No writes allowed.".into()));
                }
                std::borrow::Cow::Owned(live)
            };
            Some(live)
        } else {
            None
        };
        let eff_image = match &studio_live {
            Some(live) if opts.keep_saves => splice_live_totp_vault(live, image)?,
            _ => std::borrow::Cow::Borrowed(image),
        };
        let image: &[u8] = eff_image.as_ref();
        let mut changed_sectors = Vec::new();
        let compare_end = if studio_live.is_some() { 0 } else { scan_end };
        for off in (0..compare_end).step_by(BLOCK64) {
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
                    (off + block_len).div_ceil(BLOCK64),
                    scan_end.div_ceil(BLOCK64)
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

        if let Some(live) = &studio_live {
            order = studio_order(live, image);
        }

        // Final boundary assertion before ANY write begins
        for &s in &order {
            if protected.iter().any(|&(a, b)| (a..b).contains(&s)) || s >= scan_end {
                return Err(EcoError::Uart(format!(
                    "Safety violation: protected sector 0x{s:06X} cannot be scheduled."
                )));
            }
        }

        let total_sectors = scan_end / SECTOR;
        let sectors_skipped = total_sectors.saturating_sub(order.len());
        let written_ranges = format_sector_ranges(&order);

        if order.is_empty() {
            on_progress(UartProgress {
                phase: "finish".into(),
                done: 0,
                total: 1,
                message: "Waiting for the device to finish.".into(),
            });
            let (finalization, finalization_detail) = self.link.finish_write();
            return Ok(FlashReport {
                device: self.info.clone(),
                image_sha256,
                backup_sha256,
                sectors_written: 0,
                written_ranges,
                sectors_skipped,
                sectors_kept_saves,
                verified_blocks: 0,
                verified_written_sectors: 0,
                protected_after: protected_before.clone(),
                protected_before,
                protected_hashes_verified: is_paradise_protected_audit,
                write_verified: true,
                boot_and_save_verified: false,
                finalization,
                finalization_detail,
                elapsed_ms: t0.elapsed().as_millis() as u64,
            });
        }

        // Prepare writer state
        let st = self.write_state()?;
        if st.payload.len() < 16 {
            return Err(EcoError::Uart(format!(
                "Invalid CMD_WRITE_STATE payload length ({}) before write.",
                st.payload.len()
            )));
        }
        let tested = u32::from_le_bytes([st.payload[12], st.payload[13], st.payload[14], st.payload[15]]) != 0;
        if !tested {
            on_progress(UartProgress {
                phase: "prepare".into(),
                done: 0,
                total: 1,
                message: "Preparing flash controller...".into(),
            });
            let reply = self.link.require_reply(CMD_WRITE_TEST, &[], 15)?;
            if reply.payload != 0u32.to_le_bytes() {
                return Err(EcoError::Uart("Applet flash self-test failed (nothing written).".into()));
            }
        }

        let mut begin = [0u8; 36];
        let digest = Sha256::digest(image);
        begin[0..32].copy_from_slice(&digest);
        begin[32..36].copy_from_slice(&crc32_slice(image).to_le_bytes());
        self.link.require_reply(CMD_WRITE_BEGIN, &begin, 15)?;

        let total_write = order.len();
        for (i, &s) in order.iter().enumerate() {
            if cancel.load(Ordering::Relaxed) {
                return Err(EcoError::Uart(format!(
                    "Write cancelled after {i}/{total_write} sectors! Keep device powered on; inspect flash before next write."
                )));
            }
            let previous = studio_live.as_ref().map(|live| &live[s..s + SECTOR]);
            self.put_sector(s, &image[s..s + SECTOR], previous, &mut on_progress)?;
            if mode == FlashMode::Studio { std::thread::sleep(Duration::from_millis(25)); }
            if mode == FlashMode::Studio && self.read_bytes(s, SECTOR)? != image[s..s + SECTOR] {
                return Err(EcoError::Uart(format!("Immediate readback mismatch at 0x{s:06X}. Keep power on.")));
            }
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
        let mut verified_written_sectors = 0usize;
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
                            "Post-flash CRC verification failed at 0x{bad:06X}! Keep device powered on; do not boot."
                        )));
                    }
                } else {
                    let want = crc32_slice(&image[off..off + block_len]);
                    let got = self.crc(off, block_len)?;
                    if got != want {
                        return Err(EcoError::Uart(format!(
                            "Post-flash CRC verification failed at 0x{off:06X}! Keep device powered on; do not boot."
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
                        scan_end.div_ceil(BLOCK64)
                    ),
                });
            }

            // Independent full byte-for-byte readback of every written sector
            for (i, &s) in order.iter().enumerate() {
                let rb = self.read_bytes(s, SECTOR)?;
                if rb != image[s..s + SECTOR] {
                    return Err(EcoError::Uart(format!(
                        "Post-flash sector readback mismatch at 0x{s:06X}! Keep device powered on; do not boot."
                    )));
                }
                verified_written_sectors += 1;
                on_progress(UartProgress {
                    phase: "readback".into(),
                    done: i + 1,
                    total: total_write,
                    message: format!(
                        "Reading back written sectors ({}/{})...",
                        verified_written_sectors,
                        total_write
                    ),
                });
            }
        }

        let mut protected_after = None;
        let mut protected_hashes_verified = false;
        if is_paradise_protected_audit {
            let (post_hashes, _, _) =
                self.hash_paradise_protected(cancel, "Post-write protected verification", &mut on_progress)?;
            let pre = protected_before.as_ref().expect("captured before write");
            if post_hashes.boot_pram_sha256 != pre.boot_pram_sha256 {
                return Err(EcoError::Uart(
                    "CRITICAL: Post-write Boot/PRAM SHA-256 changed! Do NOT power-cycle; restore backup.".into(),
                ));
            }
            if post_hashes.dpd_sha256 != pre.dpd_sha256 {
                return Err(EcoError::Uart(
                    "CRITICAL: Post-write DPD SHA-256 changed! Do NOT power-cycle; restore backup.".into(),
                ));
            }
            if opts.keep_saves && post_hashes.saves_sha256 != pre.saves_sha256 {
                return Err(EcoError::Uart(
                    "CRITICAL: Post-write Saves (0xD29000–0xFFFFFF) SHA-256 changed! Do NOT power-cycle; restore backup.".into(),
                ));
            }
            protected_after = Some(post_hashes);
            protected_hashes_verified = true;
        }

        if let Some(live) = studio_live {
            let final_bytes = self.dump(cancel, &mut on_progress)?;
            if final_bytes[..scan_end] != image[..scan_end] || final_bytes[scan_end..] != live[scan_end..] {
                return Err(EcoError::Uart("Full readback mismatch. Keep power on.".into()));
            }
        }
        on_progress(UartProgress {
            phase: "finish".into(),
            done: 0,
            total: 1,
            message: "Waiting for the device to finish.".into(),
        });
        let (finalization, finalization_detail) = self.link.finish_write();

        Ok(FlashReport {
            device: self.info.clone(),
            image_sha256,
            backup_sha256,
            sectors_written: total_write,
            written_ranges,
            sectors_skipped,
            sectors_kept_saves,
            verified_blocks,
            verified_written_sectors,
            protected_before,
            protected_after,
            protected_hashes_verified,
            write_verified: opts.verify_after,
            boot_and_save_verified: false,
            finalization,
            finalization_detail,
            elapsed_ms: t0.elapsed().as_millis() as u64,
        })
    }
}

/// Convenience helper: connect and preflight + mandatory backup on Paradise.
pub fn preflight_from_port<F>(
    port_name: &str,
    rom: &[u8],
    opts: &FlashOptions,
    mode: FlashMode,
    cancel: &AtomicBool,
    mut on_progress: F,
) -> Result<(PreflightPlan, Option<Vec<u8>>)>
where
    F: FnMut(UartProgress),
{
    let mut dev = ParadiseDevice::connect(port_name, cancel, &mut on_progress)?;
    dev.preflight_paradise(rom, opts, mode, cancel, &mut on_progress)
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
        assert_eq!(FLASHAPP_BIN.len(), 33_092);
        let pdlo = build_pdlo(FLASHAPP_BIN);
        assert_eq!(pdlo.len(), 16 + IMAGE_SIZE);
        let (_, _, xor_mask) = derive_link_values();
        let w0 = u32::from_le_bytes([pdlo[0], pdlo[1], pdlo[2], pdlo[3]]) ^ xor_mask;
        assert_eq!(&w0.to_le_bytes(), b"PDLO");
    }

    /* ---- Hardened UART Mock Failure-Injection Tests ---- */

    #[derive(Clone)]
    struct MockFaults {
        drop_write_sector_ack_after_commit: bool,
        drop_write_sector_ack_without_commit: bool,
        disconnect_on_write_sector: bool,
        bad_ack_status: Option<u16>,
        bad_ack_payload_len: bool,
        corrupt_saves_after_write: bool,
        finish_status: u16,
    }

    impl Default for MockFaults {
        fn default() -> Self {
            Self {
                drop_write_sector_ack_after_commit: false,
                drop_write_sector_ack_without_commit: false,
                disconnect_on_write_sector: false,
                bad_ack_status: None,
                bad_ack_payload_len: false,
                corrupt_saves_after_write: false,
                finish_status: 0,
            }
        }
    }

    struct MockPauTransport {
        flash: Vec<u8>,
        rx_q: VecDeque<u8>,
        tx_asm: Vec<u8>,
        stage_buf: Vec<u8>,
        faults: MockFaults,
        fault_fired: bool,
        disconnected: bool,
        write_sector_calls: usize,
        write_commit_calls: usize,
        written_addrs: Vec<usize>,
    }

    impl MockPauTransport {
        fn new(flash: Vec<u8>, faults: MockFaults) -> Self {
            Self {
                flash,
                rx_q: VecDeque::new(),
                tx_asm: Vec::new(),
                stage_buf: vec![0xFFu8; SECTOR],
                faults,
                fault_fired: false,
                disconnected: false,
                write_sector_calls: 0,
                write_commit_calls: 0,
                written_addrs: Vec::new(),
            }
        }

        fn push_reply(&mut self, _session: u32, cmd: u8, seq: u32, off: u32, status: u16, payload: &[u8]) {
            let mut raw = vec![0u8; 28 + payload.len()];
            raw[0..8].copy_from_slice(&[0x50, 0x41, 0x55, 0x31, 1, 1, cmd, 0]);
            // Match the RAM applet: replies always write session=0.
            raw[8..12].copy_from_slice(&0u32.to_le_bytes());
            raw[12..16].copy_from_slice(&seq.to_le_bytes());
            raw[16..20].copy_from_slice(&off.to_le_bytes());
            raw[20..22].copy_from_slice(&(payload.len() as u16).to_le_bytes());
            raw[22..24].copy_from_slice(&status.to_le_bytes());
            raw[24..24 + payload.len()].copy_from_slice(payload);
            let crc = crc32_slice(&raw[..24 + payload.len()]);
            raw[24 + payload.len()..28 + payload.len()].copy_from_slice(&crc.to_le_bytes());
            for b in cobs_encode(&raw) {
                self.rx_q.push_back(b);
            }
        }

        fn handle_frame(&mut self, dec: &[u8]) {
            if self.disconnected || dec.len() < 28 || &dec[..6] != b"PAU1\x01\x01" {
                return;
            }
            let session = u32::from_le_bytes([dec[8], dec[9], dec[10], dec[11]]);
            let Some(f) = parse_pau_frame(dec) else { return; };
            let off = f.off as usize;
            match f.cmd {
                CMD_HELLO => {
                    let mut p = [0u8; 44];
                    p[8] = 8; // Neon Planets
                    p[9] = 3; // Wave 3
                    p[10..12].copy_from_slice(&4096u16.to_le_bytes());
                    p[24..28].copy_from_slice(&0x0018_405Eu32.to_le_bytes());
                    p[32..36].copy_from_slice(&(ROM_SIZE as u32).to_le_bytes());
                    p[40..44].copy_from_slice(&(CAP_FAST_WRITE | CAP_BATCH_READ).to_le_bytes());
                    self.push_reply(session, CMD_HELLO, f.seq, 0, 0, &p);
                }
                CMD_READ => {
                    let len = u32::from_le_bytes([f.payload[0], f.payload[1], f.payload[2], f.payload[3]]) as usize;
                    let slice = self.flash[off..off + len].to_vec();
                    self.push_reply(session, CMD_READ, f.seq, f.off, 0, &slice);
                }
                CMD_BATCH_READ => {
                    for i in 0..16 {
                        let s = off + i * SECTOR;
                        let slice = self.flash[s..s + SECTOR].to_vec();
                        self.push_reply(session, CMD_BATCH_READ, f.seq, s as u32, 0, &slice);
                    }
                    self.push_reply(session, CMD_BATCH_READ, f.seq, f.off, 0, &[]);
                }
                CMD_CRC => {
                    let len = u32::from_le_bytes([f.payload[0], f.payload[1], f.payload[2], f.payload[3]]) as usize;
                    let c = crc32_slice(&self.flash[off..off + len]);
                    self.push_reply(session, CMD_CRC, f.seq, f.off, 0, &c.to_le_bytes());
                }
                CMD_COMPARE_SECTORS => {
                    let mut mask = 0u16;
                    for i in 0..16 {
                        let want = u32::from_le_bytes([
                            f.payload[i * 4],
                            f.payload[i * 4 + 1],
                            f.payload[i * 4 + 2],
                            f.payload[i * 4 + 3],
                        ]);
                        let s = off + i * SECTOR;
                        if crc32_slice(&self.flash[s..s + SECTOR]) != want {
                            mask |= 1u16 << i;
                        }
                    }
                    self.push_reply(session, CMD_COMPARE_SECTORS, f.seq, f.off, 0, &mask.to_le_bytes());
                }
                CMD_WRITE_STATE => {
                    let mut p = [0u8; 16];
                    p[12..16].copy_from_slice(&1u32.to_le_bytes());
                    self.push_reply(session, CMD_WRITE_STATE, f.seq, 0, 0, &p);
                }
                CMD_WRITE_TEST => {
                    self.push_reply(session, CMD_WRITE_TEST, f.seq, 0, 0, &0u32.to_le_bytes());
                }
                CMD_WRITE_BEGIN => {
                    self.push_reply(session, f.cmd, f.seq, f.off, 0, &[]);
                }
                CMD_WRITE_FINISH => {
                    self.push_reply(session, f.cmd, f.seq, f.off, self.faults.finish_status, &[]);
                }
                CMD_WRITE_DATA => {
                    let rel = off & (SECTOR - 1);
                    self.stage_buf[rel..rel + f.payload.len()].copy_from_slice(&f.payload);
                    self.push_reply(session, CMD_WRITE_DATA, f.seq, f.off, 0, &[]);
                }
                CMD_WRITE_COMMIT => {
                    self.write_commit_calls += 1;
                    self.written_addrs.push(off);
                    self.flash[off..off + SECTOR].copy_from_slice(&self.stage_buf);
                    let c = crc32_slice(&self.flash[off..off + SECTOR]);
                    let mut p = [0u8; 8];
                    p[0..4].copy_from_slice(&c.to_le_bytes());
                    self.push_reply(session, CMD_WRITE_COMMIT, f.seq, f.off, 0, &p);
                }
                CMD_WRITE_SECTOR => {
                    self.write_sector_calls += 1;
                    if self.faults.disconnect_on_write_sector && !self.fault_fired {
                        self.fault_fired = true;
                        self.disconnected = true;
                        return;
                    }
                    if let Some(st) = self.faults.bad_ack_status {
                        self.push_reply(session, CMD_WRITE_SECTOR, f.seq, f.off, st, &[]);
                        return;
                    }
                    if self.faults.bad_ack_payload_len {
                        self.push_reply(session, CMD_WRITE_SECTOR, f.seq, f.off, 0, &[0, 0, 0, 0]);
                        return;
                    }
                    if self.faults.drop_write_sector_ack_without_commit && !self.fault_fired {
                        self.fault_fired = true;
                        return; // timeout WITHOUT writing flash
                    }
                    self.written_addrs.push(off);
                    self.flash[off..off + SECTOR].copy_from_slice(&f.payload[..SECTOR]);
                    if self.faults.corrupt_saves_after_write && !self.fault_fired {
                        self.fault_fired = true;
                        self.flash[SAVE_AREA_START + 0x10] ^= 0xFF;
                    }
                    if self.faults.drop_write_sector_ack_after_commit && !self.fault_fired {
                        self.fault_fired = true;
                        return; // timeout AFTER flash already committed!
                    }
                    let c = crc32_slice(&self.flash[off..off + SECTOR]);
                    let mut p = [0u8; 8];
                    p[0..4].copy_from_slice(&c.to_le_bytes());
                    self.push_reply(session, CMD_WRITE_SECTOR, f.seq, f.off, 0, &p);
                }
                _ => {}
            }
        }
    }

    impl Read for MockPauTransport {
        fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
            if self.rx_q.is_empty() {
                std::thread::sleep(Duration::from_millis(5));
                return Err(std::io::Error::new(std::io::ErrorKind::TimedOut, "mock timeout"));
            }
            let n = buf.len().min(self.rx_q.len());
            for slot in &mut buf[..n] {
                *slot = self.rx_q.pop_front().unwrap();
            }
            Ok(n)
        }
    }

    impl Write for MockPauTransport {
        fn write(&mut self, buf: &[u8]) -> std::io::Result<usize> {
            for &b in buf {
                if b == 0 {
                    if !self.tx_asm.is_empty() {
                        let dec = cobs_decode(&self.tx_asm);
                        self.tx_asm.clear();
                        self.handle_frame(&dec);
                    }
                } else {
                    self.tx_asm.push(b);
                }
            }
            Ok(buf.len())
        }
        fn flush(&mut self) -> std::io::Result<()> { Ok(()) }
    }

    impl SerialTransport for MockPauTransport {
        fn set_baud_rate(&mut self, _baud: u32) -> std::io::Result<()> { Ok(()) }
        fn clear_all(&mut self) { self.rx_q.clear(); }
    }

    fn synthetic_neon_rom(xip_byte: u8, save_seed: u8) -> Vec<u8> {
        let mut rom = vec![0xFFu8; ROM_SIZE];
        rom[0..8].copy_from_slice(b"SONIXDEV");
        rom[0x1000] = 0xAA; // PRAM marker
        rom[0x110000] = 0xBB; // DPD marker
        rom[0x11000] = xip_byte;
        rom[0x12000] = xip_byte.wrapping_add(1);
        // Minimal valid 3-section ARC2 at 0x111000
        let arc = crate::arc2::build_arc2(&[(0, &[1, 2, 3, 4]), (1, &[5, 6, 7, 8]), (2, &[9, 10, 11, 12])]);
        rom[ARC2_MAIN_OFFSET..ARC2_MAIN_OFFSET + arc.len()].copy_from_slice(&arc);
        // Neon edition footer at 0xD85000
        rom[0xD85000..0xD85004].copy_from_slice(&7u32.to_le_bytes());
        let k = 0x9943_1749u32.wrapping_sub(7);
        rom[0xD85FF8..0xD85FFC].copy_from_slice(&k.to_le_bytes());
        rom[0xD85FFC..0xD86000].copy_from_slice(&(!k).to_le_bytes());
        rom[SAVE_AREA_START + 0x10] = save_seed;
        rom
    }

    fn mock_device(flash: Vec<u8>, faults: MockFaults) -> ParadiseDevice {
        let mut link = SerialLink::from_transport(Box::new(MockPauTransport::new(flash, faults)));
        let info = ParadiseDevice::try_hello(&mut link, Duration::from_secs(2), true)
            .unwrap()
            .unwrap();
        ParadiseDevice { link, info }
    }

    #[test]
    fn mock_studio_preflight_backup_flash_and_protected_hashes() {
        let mut live = synthetic_neon_rom(0x11, 0x77);
        live[TOTP_VAULT_SECTOR..TOTP_VAULT_SECTOR + 4].copy_from_slice(b"T2FA");
        live[TOTP_VAULT_SECTOR + 0x20] = 0x33;
        let cand = synthetic_neon_rom(0x22, 0x99); // Different save_seed in candidate must NOT touch live saves!
        let mut dev = mock_device(live.clone(), MockFaults::default());
        let cancel = AtomicBool::new(false);
        let opts = FlashOptions {
            only_changed: true,
            keep_saves: true,
            verify_after: true,
            expected_image_sha256: Some(sha256_hex(&cand)),
            existing_backup_fingerprint: None,
            existing_backup_sha256: None,
        };
        let (plan, backup) = dev
            .preflight_paradise(&cand, &opts, FlashMode::Studio, &cancel, |_| {})
            .expect("preflight ok");
        let backup = backup.expect("mandatory full 16 MiB backup captured");
        assert_eq!(backup, live);
        assert_eq!(plan.sectors_to_write, 2);
        assert_eq!(plan.protected_scheduled, 0);
        assert_eq!(plan.order, vec![0x11000, 0x12000]);

        let flash_opts = FlashOptions {
            existing_backup_fingerprint: Some(plan.unit_fingerprint.clone()),
            existing_backup_sha256: Some(plan.backup_sha256.clone()),
            ..opts
        };
        let mut stale = live.clone();
        stale[SAVE_AREA_START + 0x10] ^= 1;
        let err = mock_device(stale, MockFaults::default())
            .flash_with_snapshot(&cand, flash_opts.clone(), FlashMode::Studio, Some(&backup), &cancel, |_| {})
            .unwrap_err();
        assert!(err.to_string().contains("Device contents changed after preflight"));
        let rep = dev
            .flash_with_snapshot(&cand, flash_opts, FlashMode::Studio, Some(&backup), &cancel, |_| {})
            .expect("flash ok");
        assert_eq!(dev.read_bytes(SAVE_AREA_START+0x10, 1).unwrap(), [0x77]);
        assert!(rep.write_verified);
        assert_eq!(rep.finalization, FlashFinalization::Acknowledged);
        assert!(!rep.boot_and_save_verified);
        assert!(rep.protected_hashes_verified);
        assert_eq!(rep.sectors_written, 2);
        assert_eq!(rep.verified_written_sectors, 2);
        assert_eq!(rep.protected_before, rep.protected_after);
    }

    #[test]
    fn native_retry_requires_exact_original_sector() {
        let addr = 0x111000;
        let rom = synthetic_neon_rom(0x11, 0x77);
        let old = rom[addr..addr + SECTOR].to_vec();
        let target: Vec<u8> = old.iter().map(|byte| !byte).collect();
        let mut dev = mock_device(rom.clone(), MockFaults::default());
        assert!(!dev.inspect_sector_after_timeout(addr, &target, Some(&old), "test", &mut |_| {}).unwrap());
        let unknown = dev.inspect_sector_after_timeout(addr, &target, None, "test", &mut |_| {}).unwrap_err();
        assert!(unknown.to_string().contains("original sector bytes"));
        assert!(dev.inspect_sector_after_timeout(addr, &old, None, "test", &mut |_| {}).unwrap());

        let mut torn = rom;
        torn[addr] = target[0];
        let mut dev = mock_device(torn, MockFaults::default());
        let unexpected = dev.inspect_sector_after_timeout(addr, &target, Some(&old), "test", &mut |_| {}).unwrap_err();
        assert!(unexpected.to_string().contains("unexpected bytes"));
    }

    #[test]
    fn mock_finish_rejection_is_separate_from_flash_verification() {
        let mut dev = mock_device(
            synthetic_neon_rom(0x11, 0x77),
            MockFaults { finish_status: 7, ..Default::default() },
        );
        assert_eq!(
            dev.link.finish_write(),
            (FlashFinalization::Rejected, Some("Device status 7.".into()))
        );
        assert!(dev.read_bytes(0x11000, 1).is_ok());
    }

    #[test]
    fn mock_studio_rejects_disabled_keep_saves_and_stale_hash_and_mismatched_boot() {
        let live = synthetic_neon_rom(0x11, 0x77);
        let cand = synthetic_neon_rom(0x22, 0x77);
        let cancel = AtomicBool::new(false);

        let mut dev = mock_device(live.clone(), MockFaults::default());
        let err = dev
            .flash_in_mode(
                &cand,
                FlashOptions { keep_saves: false, ..Default::default() },
                FlashMode::Studio,
                &cancel,
                |_| {},
            )
            .unwrap_err();
        assert!(err.to_string().contains("mandatory"));

        let err2 = dev
            .flash_in_mode(
                &cand,
                FlashOptions {
                    expected_image_sha256: Some("0000deadbeef".into()),
                    ..Default::default()
                },
                FlashMode::Studio,
                &cancel,
                |_| {},
            )
            .unwrap_err();
        assert!(err2.to_string().contains("Stale"));

        let mut bad_boot = cand.clone();
        bad_boot[0x1000] ^= 0xFF;
        let err3 = dev
            .preflight_paradise(&bad_boot, &FlashOptions::default(), FlashMode::Studio, &cancel, |_| {})
            .unwrap_err();
        assert!(err3.to_string().contains("Boot/PRAM"));
    }

    #[test]
    fn mock_detects_bad_ack_and_protected_save_tampering() {
        let live = synthetic_neon_rom(0x11, 0x77);
        let cand = synthetic_neon_rom(0x22, 0x77);
        let cancel = AtomicBool::new(false);

        // Bad ACK status
        let mut dev_bad = mock_device(
            live.clone(),
            MockFaults { bad_ack_status: Some(7), ..Default::default() },
        );
        let err = dev_bad.flash(&cand, FlashOptions::default(), &cancel, |_| {}).unwrap_err();
        assert!(err.to_string().contains("status 7"));

        // Bad ACK payload length
        let mut dev_len = mock_device(
            live.clone(),
            MockFaults { bad_ack_payload_len: true, ..Default::default() },
        );
        let err2 = dev_len.flash(&cand, FlashOptions::default(), &cancel, |_| {}).unwrap_err();
        assert!(err2.to_string().contains("len=4"));

        // Post-write save tampering detected by independent post-write SHA-256!
        let mut dev_tamper = mock_device(
            live,
            MockFaults { corrupt_saves_after_write: true, ..Default::default() },
        );
        let err3 = dev_tamper.flash(&cand, FlashOptions::default(), &cancel, |_| {}).unwrap_err();
        assert!(err3.to_string().contains("Post-write Saves"));
    }
}
