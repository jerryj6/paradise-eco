use std::collections::{HashMap, HashSet};

use serde::{Deserialize, Serialize};

use crate::deflate::{decode_deflate_frame, encode_deflate_frame, DEFLATE_MAGIC_0, DEFLATE_MAGIC_1};
use crate::rom::{EcoError, Result};

/// Per-sprite Rate-Distortion (R-D) perceptual lossy quantization tier.
/// All non-Off tiers preserve index 0 (transparency key) and leave character
/// sprites 100% lossless so dynamic gene-color palette swapping is untouched.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum LossySpritePreset {
    #[default]
    Off,
    /// Per-sprite PSNR >= 32.0 dB (emulated ST7735S LCD 35-39 dB; virtually indistinguishable)
    Hifi,
    /// Per-sprite PSNR >= 28.0 dB (emulated ST7735S LCD 30-36 dB; crisp balanced savings)
    Balanced,
    /// Per-sprite PSNR >= 26.0 dB (emulated ST7735S LCD 28-32 dB; maximum space cramming)
    Extreme,
}

impl LossySpritePreset {
    /// Exact integer MSE ceiling scaled by 1000 (`sse * 1000 <= px_channels * limit`).
    pub fn mse_limit_x1000(self) -> Option<u64> {
        match self {
            LossySpritePreset::Off => None,
            LossySpritePreset::Hifi => Some(41_029),
            LossySpritePreset::Balanced => Some(103_063),
            LossySpritePreset::Extreme => Some(163_344),
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            LossySpritePreset::Off => "Off (Lossless)",
            LossySpritePreset::Hifi => "Hi-Fi (>=32 dB)",
            LossySpritePreset::Balanced => "Balanced (>=28 dB)",
            LossySpritePreset::Extreme => "Max Cram (>=26 dB)",
        }
    }
}

#[derive(Debug, Clone)]
pub struct Arc2Section {
    pub sec_id: u32,
    pub rel_off: usize,
    pub aligned_sz: usize,
    pub raw_sz: usize,
    pub data: Vec<u8>,
}

#[derive(Debug, Clone)]
pub struct Arc2Container {
    pub chk: u32,
    pub computed_chk: u32,
    pub sz_minus16: usize,
    pub sections: Vec<Arc2Section>,
}

impl Arc2Container {
    pub fn total_size(&self) -> usize {
        16 + self.sz_minus16
    }

    pub fn checksum_ok(&self) -> bool {
        self.chk == self.computed_chk
    }
}

#[inline]
pub fn rd_u16(buf: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([buf[off], buf[off + 1]])
}

#[inline]
pub fn rd_u32(buf: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([buf[off], buf[off + 1], buf[off + 2], buf[off + 3]])
}

#[inline]
pub fn wr_u16(buf: &mut [u8], off: usize, v: u16) {
    buf[off..off + 2].copy_from_slice(&v.to_le_bytes());
}

#[inline]
pub fn wr_u32(buf: &mut [u8], off: usize, v: u32) {
    buf[off..off + 4].copy_from_slice(&v.to_le_bytes());
}

pub fn parse_arc2(buf: &[u8], base: usize) -> Result<Arc2Container> {
    if base + 16 > buf.len() {
        return Err(EcoError::InvalidArc2 {
            offset: base,
            reason: "Truncated header".into(),
        });
    }
    if &buf[base..base + 4] != b"ARC2" {
        return Err(EcoError::InvalidArc2 {
            offset: base,
            reason: "Missing ARC2 magic".into(),
        });
    }
    let chk = rd_u32(buf, base + 4);
    let sz_minus16 = rd_u32(buf, base + 8) as usize;
    let nsec = rd_u32(buf, base + 12) as usize;
    let end = base + 16 + sz_minus16;
    if end > buf.len() || base + 16 + nsec * 16 > end {
        return Err(EcoError::InvalidArc2 {
            offset: base,
            reason: format!("Out-of-bounds size 0x{sz_minus16:x} or nsec={nsec}"),
        });
    }
    let computed_chk: u32 = buf[base + 8..end]
        .iter()
        .fold(0u32, |acc, &b| acc.wrapping_add(b as u32));

    let mut sections = Vec::with_capacity(nsec);
    for i in 0..nsec {
        let h = base + 16 + i * 16;
        let sec_id = rd_u32(buf, h);
        let rel_off = rd_u32(buf, h + 4) as usize;
        let aligned_sz = rd_u32(buf, h + 8) as usize;
        let raw_sz = rd_u32(buf, h + 12) as usize;
        let abs = base + rel_off;
        if abs + raw_sz > end {
            return Err(EcoError::InvalidArc2 {
                offset: base,
                reason: format!("Section {i} out of bounds"),
            });
        }
        sections.push(Arc2Section {
            sec_id,
            rel_off,
            aligned_sz,
            raw_sz,
            data: buf[abs..abs + raw_sz].to_vec(),
        });
    }
    Ok(Arc2Container {
        chk,
        computed_chk,
        sz_minus16,
        sections,
    })
}

pub fn build_arc2(sections: &[(u32, &[u8])]) -> Vec<u8> {
    let nsec = sections.len();
    let hdr_sz = 16 + nsec * 16;
    let total_body: usize = sections
        .iter()
        .map(|(_, d)| (d.len() + 3) & !3)
        .sum();
    let mut out = vec![0u8; hdr_sz + total_body];
    let mut cur = hdr_sz;
    for (i, &(sec_id, raw)) in sections.iter().enumerate() {
        let raw_sz = raw.len();
        let aligned_sz = (raw_sz + 3) & !3;
        let h = 16 + i * 16;
        wr_u32(&mut out, h, sec_id);
        wr_u32(&mut out, h + 4, cur as u32);
        wr_u32(&mut out, h + 8, aligned_sz as u32);
        wr_u32(&mut out, h + 12, raw_sz as u32);
        out[cur..cur + raw_sz].copy_from_slice(raw);
        cur += aligned_sz;
    }
    out[0..4].copy_from_slice(b"ARC2");
    let body_len = (out.len() - 16) as u32;
    wr_u32(&mut out, 8, body_len);
    wr_u32(&mut out, 12, nsec as u32);
    let chk: u32 = out[8..]
        .iter()
        .fold(0u32, |acc, &b| acc.wrapping_add(b as u32));
    wr_u32(&mut out, 4, chk);
    out
}

/// Build an ARC2 container where multiple section entries can safely share the
/// exact same underlying payload offset (used for crash-proof dropped-language aliasing).
pub fn build_arc2_aliased(section_ids: &[u32], blobs: &[&[u8]], sec_to_blob: &[usize]) -> Vec<u8> {
    let nsec = section_ids.len();
    let hdr_sz = 16 + nsec * 16;
    let mut blob_offs = Vec::with_capacity(blobs.len());
    let mut cur = hdr_sz;
    for b in blobs {
        blob_offs.push(cur);
        cur += (b.len() + 3) & !3;
    }
    let mut out = vec![0u8; cur];
    for (i, b) in blobs.iter().enumerate() {
        let off = blob_offs[i];
        out[off..off + b.len()].copy_from_slice(b);
    }
    for i in 0..nsec {
        let bi = sec_to_blob[i];
        let raw_sz = blobs[bi].len();
        let aligned_sz = (raw_sz + 3) & !3;
        let h = 16 + i * 16;
        wr_u32(&mut out, h, section_ids[i]);
        wr_u32(&mut out, h + 4, blob_offs[bi] as u32);
        wr_u32(&mut out, h + 8, aligned_sz as u32);
        wr_u32(&mut out, h + 12, raw_sz as u32);
    }
    out[0..4].copy_from_slice(b"ARC2");
    let body_len = (out.len() - 16) as u32;
    wr_u32(&mut out, 8, body_len);
    wr_u32(&mut out, 12, nsec as u32);
    let chk: u32 = out[8..]
        .iter()
        .fold(0u32, |acc, &b| acc.wrapping_add(b as u32));
    wr_u32(&mut out, 4, chk);
    out
}

pub fn parse_sec0_subtables(sec0: &[u8]) -> Result<Vec<Vec<u8>>> {
    if sec0.len() < 4 {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: "sec0 too short".into(),
        });
    }
    let first_off = (rd_u32(sec0, 0) as usize) * 2;
    if first_off < 4 || first_off > sec0.len() || first_off % 4 != 0 {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: format!("Invalid sec0 subtable header size {first_off}"),
        });
    }
    let n = first_off / 4;
    let mut offs = Vec::with_capacity(n);
    for i in 0..n {
        offs.push((rd_u32(sec0, i * 4) as usize) * 2);
    }
    let mut tables = Vec::with_capacity(n);
    for i in 0..n {
        let s = offs[i];
        let e = if i + 1 < n { offs[i + 1] } else { sec0.len() };
        if s > e || e > sec0.len() {
            return Err(EcoError::InvalidArc2 {
                offset: s,
                reason: format!("sec0 subtable {i} out of bounds"),
            });
        }
        tables.push(sec0[s..e].to_vec());
    }
    Ok(tables)
}

pub fn build_sec0_subtables(tables: &[Vec<u8>]) -> Vec<u8> {
    let n = tables.len();
    let hdr_sz = n * 4;
    let total_body: usize = tables.iter().map(|t| t.len()).sum();
    let mut out = Vec::with_capacity(hdr_sz + total_body);
    let mut cur = hdr_sz;
    for t in tables {
        out.extend_from_slice(&((cur / 2) as u32).to_le_bytes());
        cur += t.len();
    }
    for t in tables {
        out.extend_from_slice(t);
    }
    out
}

/// Strip ONLY provably all-zero dead subtables in sec0 (e.g. tbl[12] & tbl[17] on Wave 1/2,
/// and ONLY tbl[17] on Wave 3 where tbl[12] is active!).
pub fn strip_dead_sec0_tables(sec0: &[u8]) -> Result<(Vec<u8>, usize)> {
    let mut tbls = parse_sec0_subtables(sec0)?;
    let mut saved = 0usize;
    for idx in [12usize, 17usize] {
        if idx < tbls.len() && !tbls[idx].is_empty() && tbls[idx].iter().all(|&b| b == 0) {
            saved += tbls[idx].len();
            tbls[idx].clear();
        }
    }
    Ok((build_sec0_subtables(&tbls), saved))
}

pub fn decode_rle8(blob: &[u8], out_len: usize, xor_key: u8) -> Result<Vec<u8>> {
    let mut out = Vec::with_capacity(out_len);
    let mut i = 0usize;
    while i < blob.len() && out.len() < out_len {
        let c = blob[i] ^ xor_key;
        i += 1;
        if c == 0 {
            break;
        }
        if c < 0x80 {
            if i >= blob.len() {
                return Err(EcoError::InvalidArc2 {
                    offset: i,
                    reason: "Truncated RLE8 run".into(),
                });
            }
            let v = blob[i] ^ xor_key;
            i += 1;
            out.resize(out.len() + c as usize, v);
        } else {
            let cnt = (c & 0x7F) as usize;
            if i + cnt > blob.len() {
                return Err(EcoError::InvalidArc2 {
                    offset: i,
                    reason: "Truncated RLE8 literal".into(),
                });
            }
            for &b in &blob[i..i + cnt] {
                out.push(b ^ xor_key);
            }
            i += cnt;
        }
    }
    if out.len() != out_len {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: format!("Decoded RLE8 length {} != expected {}", out.len(), out_len),
        });
    }
    Ok(out)
}

/// Optimal linear-time dynamic-programming RLE8 encoder (matching Bandai's PRAM decoder).
pub fn encode_rle8_optimal(raw: &[u8], xor_key: u8) -> Vec<u8> {
    let n = raw.len();
    if n == 0 {
        return vec![xor_key];
    }
    let mut run_len = vec![1u8; n];
    for i in (0..n.saturating_sub(1)).rev() {
        if raw[i] == raw[i + 1] {
            let r = run_len[i + 1] as usize + 1;
            run_len[i] = r.min(127) as u8;
        }
    }

    let mut dp = vec![u32::MAX / 2; n + 1];
    let mut choice = vec![(1u8, 2u8); n]; // (len, kind: 1=run, 2=lit)
    dp[n] = 0;

    for i in (0..n).rev() {
        let mut best = u32::MAX / 2;
        let mut best_c = (1u8, 2u8);
        let rl = run_len[i] as usize;
        if rl >= 2 {
            let cost = 2 + dp[i + rl];
            if cost < best {
                best = cost;
                best_c = (rl as u8, 1);
            }
        }
        let max_l = 127usize.min(n - i);
        for l in 1..=max_l {
            let cost = 1 + (l as u32) + dp[i + l];
            if cost < best {
                best = cost;
                best_c = (l as u8, 2);
            }
            // Stopping prune: once 3+ identical bytes start at i+l, extending a literal over them never wins
            if l < max_l && run_len[i + l] >= 3 {
                break;
            }
        }
        dp[i] = best;
        choice[i] = best_c;
    }

    let mut out = Vec::with_capacity(dp[0] as usize + 1);
    let mut pos = 0usize;
    while pos < n {
        let (ln, kind) = choice[pos];
        let l = ln as usize;
        if kind == 1 {
            out.push(ln ^ xor_key);
            out.push(raw[pos] ^ xor_key);
        } else {
            out.push((0x80 | ln) ^ xor_key);
            for &b in &raw[pos..pos + l] {
                out.push(b ^ xor_key);
            }
        }
        pos += l;
    }
    out.push(xor_key);
    out
}

#[derive(Debug, Clone)]
pub struct Sec1CompactStats {
    pub orig_bytes: usize,
    pub new_bytes: usize,
    pub sprite_count: usize,
    pub unique_sprites: usize,
    pub dedup_refs: usize,
    pub dedup_bytes_saved: usize,
    pub rle_bytes_saved: usize,
    pub lz4_bytes_saved: usize,
    pub wave3_verbatim_sprites: usize,
    pub font_pruned_bytes: usize,
    pub bitdrop_bytes_saved: usize,
    pub lossy_bytes_saved: usize,
}

/// Prune unused glyph frames inside a frame-table sprite (`b4 & 0x20` RLE8 or `b4 & 0x08` Wave-3)
/// with ZERO glyph index shifting: every kept frame keeps its exact original bytes verbatim,
/// while every unreferenced glyph points its `(foff, flen)` entry to Frame 0 (codec-native blank space!).
pub fn prune_font_sprite_frames(blob: &[u8], keep_frames_0based: &HashSet<usize>) -> Result<Vec<u8>> {
    if blob.len() < 24 {
        return Ok(blob.to_vec());
    }
    let b4 = blob[4];
    let has_frame_table = (b4 & 0x20) != 0 || (b4 & 0x08) != 0;
    if !has_frame_table {
        return Ok(blob.to_vec());
    }
    let fr = rd_u16(blob, 6) as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    let ftbl_sz = fr * 8;
    if dat_off + ftbl_sz > blob.len() || fr == 0 {
        return Ok(blob.to_vec());
    }

    let mut new_ftbl = vec![0u8; ftbl_sz];
    let mut new_payload = Vec::new();
    let mut seen: HashMap<&[u8], (u32, u32)> = HashMap::new();

    // Always emit frame 0 first (codec-native blank fullwidth space glyph)
    let f0_off = rd_u32(blob, dat_off) as usize;
    let f0_len = rd_u32(blob, dat_off + 4) as usize;
    if dat_off + f0_off + f0_len > blob.len() {
        return Ok(blob.to_vec());
    }
    let f0_slice = &blob[dat_off + f0_off..dat_off + f0_off + f0_len];
    let f0_rel = ftbl_sz as u32;
    let f0_aligned = (f0_len + 3) & !3;
    new_payload.extend_from_slice(f0_slice);
    new_payload.resize(f0_aligned, 0);
    seen.insert(f0_slice, (f0_rel, f0_len as u32));
    wr_u32(&mut new_ftbl, 0, f0_rel);
    wr_u32(&mut new_ftbl, 4, f0_len as u32);

    for f in 1..fr {
        if !keep_frames_0based.contains(&f) {
            // Alias unused glyph to frame 0 (blank space) -> 0 payload bytes, 0 index shift!
            wr_u32(&mut new_ftbl, f * 8, f0_rel);
            wr_u32(&mut new_ftbl, f * 8 + 4, f0_len as u32);
            continue;
        }
        let foff = rd_u32(blob, dat_off + f * 8) as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        let slice = &blob[dat_off + foff..dat_off + foff + flen];
        if let Some(&(ro, rl)) = seen.get(slice) {
            wr_u32(&mut new_ftbl, f * 8, ro);
            wr_u32(&mut new_ftbl, f * 8 + 4, rl);
        } else {
            let rel = (ftbl_sz + new_payload.len()) as u32;
            let aligned_len = (flen + 3) & !3;
            new_payload.extend_from_slice(slice);
            new_payload.resize(new_payload.len() + (aligned_len - flen), 0);
            seen.insert(slice, (rel, flen as u32));
            wr_u32(&mut new_ftbl, f * 8, rel);
            wr_u32(&mut new_ftbl, f * 8 + 4, flen as u32);
        }
    }

    let raw_total = dat_off + new_ftbl.len() + new_payload.len();
    let pad = (4 - (raw_total & 3)) & 3;
    let sz_hdr = (raw_total + pad) as u32;

    let mut out = Vec::with_capacity(sz_hdr as usize);
    out.extend_from_slice(&blob[0..dat_off]);
    wr_u32(&mut out, 0, sz_hdr);
    out.extend_from_slice(&new_ftbl);
    out.extend_from_slice(&new_payload);
    out.resize(sz_hdr as usize, 0);
    Ok(out)
}

/// Lossless re-packing of a single standard (non-Wave-3 `b4 & 0x08 == 0`) RLE8 sprite.
fn optimize_standard_sprite(blob: &[u8]) -> Result<Vec<u8>> {
    if blob.len() < 24 {
        return Ok(blob.to_vec());
    }
    let b4 = blob[4];
    // Preserve Wave-3 custom codecs (b4 & 0x08) and uncompressed raw sprites verbatim
    if (b4 & 0x08) != 0 || (b4 & 0x20) == 0 {
        return Ok(blob.to_vec());
    }
    let b5 = blob[5];
    let fr = rd_u16(blob, 6) as usize;
    let w = blob[8] as usize;
    let h = blob[9] as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    let bpp = 1usize << b5;
    let stride = (w * h * bpp).div_ceil(8);
    if dat_off + fr * 8 > blob.len() || fr == 0 {
        return Ok(blob.to_vec());
    }

    let mut ftbl = vec![0u8; fr * 8];
    let mut payload = Vec::new();
    let mut seen: HashMap<Vec<u8>, (u32, u32)> = HashMap::new();
    let ftbl_sz = fr * 8;

    for f in 0..fr {
        let foff = rd_u32(blob, dat_off + f * 8) as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        let orig_comp = &blob[dat_off + foff..dat_off + foff + flen];
        let raw = decode_rle8(orig_comp, stride, 0x53)?;
        let mut opt_comp = encode_rle8_optimal(&raw, 0x53);
        let pad = (4 - (opt_comp.len() & 3)) & 3;
        opt_comp.resize(opt_comp.len() + pad, 0);

        // Pick strictly smaller of optimal DP vs original (never inflate!)
        let chosen = if opt_comp.len() <= flen {
            opt_comp
        } else {
            let mut v = orig_comp.to_vec();
            let p = (4 - (v.len() & 3)) & 3;
            v.resize(v.len() + p, 0);
            v
        };

        if let Some(&(ro, rl)) = seen.get(&chosen) {
            wr_u32(&mut ftbl, f * 8, ro);
            wr_u32(&mut ftbl, f * 8 + 4, rl);
        } else {
            let rel = (ftbl_sz + payload.len()) as u32;
            let len = chosen.len() as u32;
            payload.extend_from_slice(&chosen);
            seen.insert(chosen, (rel, len));
            wr_u32(&mut ftbl, f * 8, rel);
            wr_u32(&mut ftbl, f * 8 + 4, len);
        }
    }

    let raw_total = dat_off + ftbl.len() + payload.len();
    let pad = (4 - (raw_total & 3)) & 3;
    let sz_hdr = (raw_total + pad) as u32;
    if (sz_hdr as usize) >= blob.len() {
        return Ok(blob.to_vec());
    }
    let mut out = Vec::with_capacity(sz_hdr as usize);
    out.extend_from_slice(&blob[0..dat_off]);
    wr_u32(&mut out, 0, sz_hdr);
    out.extend_from_slice(&ftbl);
    out.extend_from_slice(&payload);
    out.resize(sz_hdr as usize, 0);
    Ok(out)
}

/// Decode a Wave-3 native LZ4 or custom Eco Deflate (`[0x00, 0xDF]`) raw block.
pub fn decode_lz4_block(comp: &[u8], xor_key: u8) -> Result<Vec<u8>> {
    if comp.len() >= 3
        && (comp[0] ^ xor_key) == DEFLATE_MAGIC_0
        && (comp[1] ^ xor_key) == DEFLATE_MAGIC_1
    {
        return decode_deflate_frame(comp, xor_key);
    }
    let n = comp.len();
    let d: Vec<u8> = comp.iter().map(|&b| b ^ xor_key).collect();
    let mut out = Vec::new();
    let mut i = 0usize;
    while i < n {
        let tok = d[i];
        i += 1;
        let mut lit = (tok >> 4) as usize;
        if lit == 15 {
            loop {
                if i >= n {
                    return Err(EcoError::InvalidArc2 {
                        offset: i,
                        reason: "Truncated LZ4 literal length".into(),
                    });
                }
                let b = d[i];
                i += 1;
                lit += b as usize;
                if b != 255 {
                    break;
                }
            }
        }
        if i + lit > n {
            return Err(EcoError::InvalidArc2 {
                offset: i,
                reason: "Truncated LZ4 literals".into(),
            });
        }
        out.extend_from_slice(&d[i..i + lit]);
        i += lit;
        if i + 2 > n {
            if i == n {
                break;
            }
            return Err(EcoError::InvalidArc2 {
                offset: i,
                reason: "Trailing byte before LZ4 offset".into(),
            });
        }
        let off = (d[i] as usize) | ((d[i + 1] as usize) << 8);
        i += 2;
        let mut ml = (tok & 0x0F) as usize;
        if ml == 15 {
            loop {
                if i >= n {
                    return Err(EcoError::InvalidArc2 {
                        offset: i,
                        reason: "Truncated LZ4 match length".into(),
                    });
                }
                let b = d[i];
                i += 1;
                ml += b as usize;
                if b != 255 {
                    break;
                }
            }
        }
        ml += 4;
        if off == 0 || off > out.len() {
            return Err(EcoError::InvalidArc2 {
                offset: i,
                reason: format!("Invalid LZ4 match offset {off} (out={})", out.len()),
            });
        }
        for _ in 0..ml {
            let p = out.len() - off;
            let b = out[p];
            out.push(b);
        }
    }
    Ok(out)
}

#[inline]
fn lz4_len_extra(v: usize) -> u32 {
    if v < 15 {
        0
    } else {
        1 + ((v - 15) / 255) as u32
    }
}

/// Deterministic O(n) backward-DP optimal-parse raw LZ4 block encoder
/// (must match JS `encodeLz4HC` byte-for-byte; verified against liblz4).
pub fn encode_lz4_hc(src: &[u8], xor_key: u8) -> Vec<u8> {
    let n = src.len();
    let mut out = Vec::with_capacity(n + 16);

    let emit = |out: &mut Vec<u8>, lit_start: usize, lit_end: usize, off: usize, ml: usize| {
        let lit = lit_end - lit_start;
        let ln = if lit >= 15 { 15u8 } else { lit as u8 };
        let mn = if ml == 0 {
            0u8
        } else if ml - 4 >= 15 {
            15u8
        } else {
            (ml - 4) as u8
        };
        out.push((ln << 4) | mn);
        if lit >= 15 {
            let mut r = lit - 15;
            while r >= 255 {
                out.push(255);
                r -= 255;
            }
            out.push(r as u8);
        }
        out.extend_from_slice(&src[lit_start..lit_end]);
        if ml > 0 {
            out.push((off & 0xFF) as u8);
            out.push(((off >> 8) & 0xFF) as u8);
            if ml - 4 >= 15 {
                let mut r = ml - 4 - 15;
                while r >= 255 {
                    out.push(255);
                    r -= 255;
                }
                out.push(r as u8);
            }
        }
    };

    if n < 13 {
        emit(&mut out, 0, n, 0, 0);
        for b in &mut out {
            *b ^= xor_key;
        }
        return out;
    }

    let mend = n - 5;
    let lim = n - 12;
    let mut head: HashMap<u32, Vec<usize>> = HashMap::new();
    let mut best_ml = vec![0u16; n];
    let mut best_off = vec![0u16; n];

    for i in 0..(n - 3) {
        let key = u32::from_le_bytes([src[i], src[i + 1], src[i + 2], src[i + 3]]);
        if i < lim {
            if let Some(list) = head.get(&key) {
                let start = list.len().saturating_sub(256);
                let mut bml = 0usize;
                let mut boff = 0usize;
                for &c in list[start..].iter().rev() {
                    let off = i - c;
                    if off > 0xFFFF {
                        break;
                    }
                    if bml >= 4 && src[c + bml] != src[i + bml] {
                        continue;
                    }
                    let mut ml = 0usize;
                    while i + ml < mend && src[c + ml] == src[i + ml] {
                        ml += 1;
                    }
                    if ml >= 4 && ml > bml {
                        bml = ml;
                        boff = off;
                        if i + ml >= mend {
                            break;
                        }
                    }
                }
                best_ml[i] = bml.min(0xFFFF) as u16;
                best_off[i] = boff as u16;
            }
        }
        head.entry(key).or_default().push(i);
    }

    const INF: u32 = u32::MAX / 4;
    let mut dp = vec![INF; n + 1];
    let mut cont = vec![INF; n + 1];
    let mut ch_dp = vec![0u16; n + 1];
    let mut ch_ct = vec![0u16; n + 1];
    dp[n] = 0;
    cont[n] = 0;

    for i in (0..n).rev() {
        let mut bm_cost = INF;
        let mut bm_ml = 0usize;
        let ml_max = best_ml[i] as usize;
        if ml_max >= 4 && i < lim {
            let top = ml_max.min(19);
            for ml in 4..=top {
                if i + ml > mend {
                    break;
                }
                let mc = 2 + lz4_len_extra(ml - 4) + dp[i + ml];
                if mc < bm_cost {
                    bm_cost = mc;
                    bm_ml = ml;
                }
            }
            if ml_max > 20 && i + (ml_max - 1) <= mend {
                let ml = ml_max - 1;
                let mc = 2 + lz4_len_extra(ml - 4) + dp[i + ml];
                if mc < bm_cost {
                    bm_cost = mc;
                    bm_ml = ml;
                }
            }
            if ml_max > 19 && i + ml_max <= mend {
                let mc = 2 + lz4_len_extra(ml_max - 4) + dp[i + ml_max];
                if mc < bm_cost {
                    bm_cost = mc;
                    bm_ml = ml_max;
                }
            }
        }
        let c_lit = 1 + cont[i + 1];
        if bm_cost < c_lit {
            cont[i] = bm_cost;
            ch_ct[i] = bm_ml as u16;
        } else {
            cont[i] = c_lit;
            ch_ct[i] = 0;
        }
        let d_m = 1 + bm_cost;
        let d_l = 2 + cont[i + 1];
        if d_m <= d_l {
            dp[i] = d_m;
            ch_dp[i] = bm_ml as u16;
        } else {
            dp[i] = d_l;
            ch_dp[i] = 0;
        }
    }

    let mut i = 0usize;
    while i < n {
        let v = ch_dp[i] as usize;
        if v >= 4 {
            emit(&mut out, i, i, best_off[i] as usize, v);
            i += v;
        } else {
            let ls = i;
            i += 1;
            let mut emitted = false;
            while i < n {
                let cv = ch_ct[i] as usize;
                if cv >= 4 {
                    emit(&mut out, ls, i, best_off[i] as usize, cv);
                    i += cv;
                    emitted = true;
                    break;
                }
                i += 1;
            }
            if !emitted {
                emit(&mut out, ls, n, 0, 0);
            }
        }
    }

    for b in &mut out {
        *b ^= xor_key;
    }
    out
}

#[inline]
fn rgb565_to_rgb8_int(c: u16) -> [i32; 3] {
    let r5 = ((c >> 11) & 31) as i32;
    let g6 = ((c >> 5) & 63) as i32;
    let b5 = (c & 31) as i32;
    [
        (r5 << 3) | (r5 >> 2),
        (g6 << 2) | (g6 >> 4),
        (b5 << 3) | (b5 >> 2),
    ]
}

#[inline]
fn rgb8_int_to_rgb565(rgb: [i32; 3]) -> u16 {
    let r5 = ((rgb[0].clamp(0, 255) * 31 + 127) / 255) as u16;
    let g6 = ((rgb[1].clamp(0, 255) * 63 + 127) / 255) as u16;
    let b5 = ((rgb[2].clamp(0, 255) * 31 + 127) / 255) as u16;
    (r5 << 11) | (g6 << 5) | b5
}

#[inline]
fn perc_dist2(a: [i32; 3], b: [i32; 3]) -> u64 {
    let dr = (a[0] - b[0]) as i64;
    let dg = (a[1] - b[1]) as i64;
    let db = (a[2] - b[2]) as i64;
    (2 * dr * dr + 4 * dg * dg + 3 * db * db) as u64
}

#[inline]
fn rgb_sse3(a: [i32; 3], b: [i32; 3]) -> u64 {
    let dr = (a[0] - b[0]) as i64;
    let dg = (a[1] - b[1]) as i64;
    let db = (a[2] - b[2]) as i64;
    (dr * dr + dg * dg + db * db) as u64
}

/// Exact integer perceptually weighted k-means++ (100% byte-identical between Rust & JS).
/// Preserves index 0 (transparency key) at slot 0 and snaps all centers to the RGB565 grid.
fn weighted_kmeans_int(pal_rgb: &[[i32; 3]], weights: &[u64], k: usize, iters: usize) -> Vec<u16> {
    let mut pts: Vec<[i32; 3]> = Vec::new();
    let mut wts: Vec<u64> = Vec::new();
    let c0_rgb = pal_rgb[0];
    let c0_u16 = rgb8_int_to_rgb565(c0_rgb);
    for idx in 1..pal_rgb.len() {
        if weights[idx] > 0 {
            pts.push(pal_rgb[idx]);
            wts.push(weights[idx]);
        }
    }
    let k_rem = k.saturating_sub(1);
    if pts.len() <= k_rem {
        let mut out = Vec::with_capacity(k);
        out.push(c0_u16);
        for p in &pts {
            out.push(rgb8_int_to_rgb565(*p));
        }
        out.resize(k, 0);
        return out;
    }

    let mut centers: Vec<[i32; 3]> = Vec::with_capacity(k_rem);
    let mut best_idx = 0usize;
    let mut best_w = 0u64;
    for (idx, &w) in wts.iter().enumerate() {
        if w > best_w {
            best_w = w;
            best_idx = idx;
        }
    }
    centers.push(pts[best_idx]);

    for _ in 1..k_rem {
        let mut far_idx = 0usize;
        let mut far_score = 0u128;
        for (idx, &p) in pts.iter().enumerate() {
            let mut min_d2 = u64::MAX;
            for &c in &centers {
                let d2 = perc_dist2(p, c);
                if d2 < min_d2 {
                    min_d2 = d2;
                }
            }
            let score = (min_d2 as u128) * (wts[idx] as u128);
            if score > far_score {
                far_score = score;
                far_idx = idx;
            }
        }
        centers.push(pts[far_idx]);
    }

    let mut assign = vec![0usize; pts.len()];
    for _ in 0..iters {
        for (idx, &p) in pts.iter().enumerate() {
            let mut best_j = 0usize;
            let mut best_d2 = u64::MAX;
            for (j, &c) in centers.iter().enumerate() {
                let d2 = perc_dist2(p, c);
                if d2 < best_d2 {
                    best_d2 = d2;
                    best_j = j;
                }
            }
            assign[idx] = best_j;
        }
        let mut moved = false;
        for j in 0..k_rem {
            let mut sr = 0u64;
            let mut sg = 0u64;
            let mut sb = 0u64;
            let mut sw = 0u64;
            for (idx, &p) in pts.iter().enumerate() {
                if assign[idx] == j {
                    let w = wts[idx];
                    sr += (p[0] as u64) * w;
                    sg += (p[1] as u64) * w;
                    sb += (p[2] as u64) * w;
                    sw += w;
                }
            }
            if sw > 0 {
                let nr = ((sr + sw / 2) / sw) as i32;
                let ng = ((sg + sw / 2) / sw) as i32;
                let nb = ((sb + sw / 2) / sw) as i32;
                if [nr, ng, nb] != centers[j] {
                    centers[j] = [nr, ng, nb];
                    moved = true;
                }
            }
        }
        if !moved {
            break;
        }
    }

    let mut out = Vec::with_capacity(k);
    out.push(c0_u16);
    for c in centers {
        out.push(rgb8_int_to_rgb565(c));
    }
    out
}

fn encode_w3_frame(raw: &[u8], xor_key: u8, enable_deflate: bool) -> Vec<u8> {
    let lz = encode_lz4_hc(raw, xor_key);
    if enable_deflate && raw.len() >= 16 {
        let df = encode_deflate_frame(raw, xor_key);
        if df.len() < lz.len() {
            return df;
        }
    }
    lz
}

fn repack_lz4_frames(
    blob: &[u8],
    new_b5: u8,
    new_pal_u16: Option<&[u16]>,
    raw_frames: &[Vec<u8>],
    enable_deflate: bool,
) -> Vec<u8> {
    let fr = raw_frames.len();
    let ftbl_sz = fr * 8;
    let orig_doff = rd_u32(blob, 20) as usize;
    let new_doff = match new_pal_u16 {
        Some(p) => 24 + p.len() * 2,
        None => orig_doff,
    };

    let mut ftbl = vec![0u8; ftbl_sz];
    let mut payload = Vec::new();
    let mut seen: HashMap<Vec<u8>, (u32, u32)> = HashMap::new();

    for (f, raw) in raw_frames.iter().enumerate() {
        let enc = encode_w3_frame(raw, 0x53, enable_deflate);
        if let Some(&(ro, rl)) = seen.get(&enc) {
            wr_u32(&mut ftbl, f * 8, ro);
            wr_u32(&mut ftbl, f * 8 + 4, rl);
        } else {
            let rel = (ftbl_sz + payload.len()) as u32;
            let len = enc.len() as u32;
            payload.extend_from_slice(&enc);
            let pad = (4 - (enc.len() & 3)) & 3;
            payload.resize(payload.len() + pad, 0);
            seen.insert(enc, (rel, len));
            wr_u32(&mut ftbl, f * 8, rel);
            wr_u32(&mut ftbl, f * 8 + 4, len);
        }
    }

    let raw_total = new_doff + ftbl_sz + payload.len();
    let sz_hdr = ((raw_total + 3) & !3) as u32;
    let mut out = Vec::with_capacity(sz_hdr as usize);
    if let Some(pal) = new_pal_u16 {
        out.extend_from_slice(&blob[0..24]);
        wr_u32(&mut out, 20, new_doff as u32);
        for &c in pal {
            out.extend_from_slice(&c.to_le_bytes());
        }
    } else {
        out.extend_from_slice(&blob[0..orig_doff]);
    }
    wr_u32(&mut out, 0, sz_hdr);
    out[4] = (blob[4] & !0x20) | 0x08;
    out[5] = new_b5;
    out.extend_from_slice(&ftbl);
    out.extend_from_slice(&payload);
    out.resize(sz_hdr as usize, 0);
    out
}

/// Re-encode an existing Wave-3 LZ4 (`b4 & 0x08`) sprite with optimal DP-LZ4 (or Deflate) & frame dedup.
fn reencode_lz4_sprite_opt(blob: &[u8], enable_deflate: bool) -> Result<Vec<u8>> {
    if blob.len() < 24 || (blob[4] & 0x08) == 0 {
        return Ok(blob.to_vec());
    }
    let fr = rd_u16(blob, 6) as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    if dat_off + fr * 8 > blob.len() || fr == 0 {
        return Ok(blob.to_vec());
    }
    let mut raws = Vec::with_capacity(fr);
    let mut decoded_cache: HashMap<(usize, usize), Vec<u8>> = HashMap::new();
    for f in 0..fr {
        let foff_raw = rd_u32(blob, dat_off + f * 8);
        if (foff_raw & 0x8000_0000) != 0 {
            return Ok(blob.to_vec());
        }
        let foff = foff_raw as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        if let Some(cached) = decoded_cache.get(&(foff, flen)) {
            raws.push(cached.clone());
        } else {
            let raw = decode_lz4_block(&blob[dat_off + foff..dat_off + foff + flen], 0x53)?;
            decoded_cache.insert((foff, flen), raw.clone());
            raws.push(raw);
        }
    }
    let cand = repack_lz4_frames(blob, blob[5], None, &raws, enable_deflate);
    if cand.len() < blob.len() {
        Ok(cand)
    } else {
        Ok(blob.to_vec())
    }
}

/// Lossless palette-remapped bit-depth reduction (`8bpp -> 4bpp`, `4bpp -> 2bpp`) on non-character LZ4 sprites.
fn try_lossless_bitdepth_drop(blob: &[u8], enable_deflate: bool) -> Result<Vec<u8>> {
    if blob.len() < 24 || (blob[4] & 0x08) == 0 {
        return Ok(blob.to_vec());
    }
    let b5 = blob[5];
    if b5 != 2 && b5 != 3 {
        return Ok(blob.to_vec());
    }
    let fr = rd_u16(blob, 6) as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    let expected_pal = if b5 == 3 { 256usize } else { 16usize };
    if dat_off != 24 + expected_pal * 2 || dat_off + fr * 8 > blob.len() || fr == 0 {
        return Ok(blob.to_vec());
    }
    let mut pal_u16 = Vec::with_capacity(expected_pal);
    for k in 0..expected_pal {
        pal_u16.push(rd_u16(blob, 24 + k * 2));
    }
    let mut raws = Vec::with_capacity(fr);
    for f in 0..fr {
        let foff_raw = rd_u32(blob, dat_off + f * 8);
        if (foff_raw & 0x8000_0000) != 0 {
            return Ok(blob.to_vec());
        }
        let foff = foff_raw as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        raws.push(decode_lz4_block(&blob[dat_off + foff..dat_off + foff + flen], 0x53)?);
    }

    if b5 == 3 {
        let mut used = [false; 256];
        let mut ucnt = 0usize;
        for r in &raws {
            for &b in r {
                if !used[b as usize] {
                    used[b as usize] = true;
                    ucnt += 1;
                    if ucnt > 16 {
                        return Ok(blob.to_vec());
                    }
                }
            }
        }
        let mut used_s = Vec::with_capacity(16);
        used_s.push(0usize);
        for (c, &u) in used.iter().enumerate().skip(1) {
            if u {
                used_s.push(c);
            }
        }
        if used_s.len() > 16 {
            return Ok(blob.to_vec());
        }
        let mut cmap = [0u8; 256];
        let mut npal = [0u16; 16];
        for (i, &c) in used_s.iter().enumerate() {
            cmap[c] = i as u8;
            npal[i] = pal_u16[c];
        }
        let mut nraws = Vec::with_capacity(fr);
        for r in &raws {
            let mut packed = Vec::with_capacity((r.len() + 1) / 2);
            for chunk in r.chunks(2) {
                let lo = cmap[chunk[0] as usize];
                let hi = if chunk.len() > 1 { cmap[chunk[1] as usize] } else { 0 };
                packed.push(lo | (hi << 4));
            }
            nraws.push(packed);
        }
        let cand = repack_lz4_frames(blob, 2, Some(&npal), &nraws, enable_deflate);
        return Ok(if cand.len() < blob.len() { cand } else { blob.to_vec() });
    }

    // b5 == 2 (4bpp -> 2bpp)
    let mut used = [false; 16];
    let mut ucnt = 0usize;
    for r in &raws {
        for &b in r {
            let lo = (b & 0xF) as usize;
            let hi = (b >> 4) as usize;
            if !used[lo] {
                used[lo] = true;
                ucnt += 1;
            }
            if !used[hi] {
                used[hi] = true;
                ucnt += 1;
            }
            if ucnt > 4 {
                return Ok(blob.to_vec());
            }
        }
    }
    let mut used_s = Vec::with_capacity(4);
    used_s.push(0usize);
    for (c, &u) in used.iter().enumerate().skip(1) {
        if u {
            used_s.push(c);
        }
    }
    if used_s.len() > 4 {
        return Ok(blob.to_vec());
    }
    let mut cmap = [0u8; 16];
    let mut npal = [0u16; 4];
    for (i, &c) in used_s.iter().enumerate() {
        cmap[c] = i as u8;
        npal[i] = pal_u16[c];
    }
    let mut nraws = Vec::with_capacity(fr);
    for r in &raws {
        let mut packed = Vec::with_capacity(r.len() / 2);
        for pair in r.chunks_exact(2) {
            let p0 = cmap[(pair[0] & 0xF) as usize];
            let p1 = cmap[(pair[0] >> 4) as usize];
            let p2 = cmap[(pair[1] & 0xF) as usize];
            let p3 = cmap[(pair[1] >> 4) as usize];
            packed.push(p0 | (p1 << 2) | (p2 << 4) | (p3 << 6));
        }
        nraws.push(packed);
    }
    let cand = repack_lz4_frames(blob, 1, Some(&npal), &nraws, enable_deflate);
    Ok(if cand.len() < blob.len() { cand } else { blob.to_vec() })
}

/// Per-sprite Rate-Distortion (R-D) adaptive lossy quantization (100% deterministic integer math).
fn try_rd_lossy_sprite(blob: &[u8], preset: LossySpritePreset, enable_deflate: bool) -> Result<Vec<u8>> {
    let Some(mse_limit_x1000) = preset.mse_limit_x1000() else {
        return Ok(blob.to_vec());
    };
    if blob.len() < 24 || (blob[4] & 0x08) == 0 {
        return Ok(blob.to_vec());
    }
    let b5 = blob[5];
    if b5 != 2 && b5 != 3 {
        return Ok(blob.to_vec());
    }
    if b5 == 3 && blob.len() <= 4096 {
        return Ok(blob.to_vec());
    }
    let fr = rd_u16(blob, 6) as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    let expected_pal = if b5 == 3 { 256usize } else { 16usize };
    if dat_off != 24 + expected_pal * 2 || dat_off + fr * 8 > blob.len() || fr == 0 {
        return Ok(blob.to_vec());
    }

    let mut pal_rgb = Vec::with_capacity(expected_pal);
    for k in 0..expected_pal {
        pal_rgb.push(rgb565_to_rgb8_int(rd_u16(blob, 24 + k * 2)));
    }

    let mut raws = Vec::with_capacity(fr);
    let mut hist = vec![0u64; expected_pal];
    let mut total_px = 0u64;
    for f in 0..fr {
        let foff_raw = rd_u32(blob, dat_off + f * 8);
        if (foff_raw & 0x8000_0000) != 0 {
            return Ok(blob.to_vec());
        }
        let foff = foff_raw as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        let raw = decode_lz4_block(&blob[dat_off + foff..dat_off + foff + flen], 0x53)?;
        if b5 == 3 {
            for &b in &raw {
                hist[b as usize] += 1;
            }
            total_px += raw.len() as u64;
        } else {
            for &b in &raw {
                hist[(b & 0xF) as usize] += 1;
                hist[(b >> 4) as usize] += 1;
            }
            total_px += (raw.len() as u64) * 2;
        }
        raws.push(raw);
    }

    let px_channels = total_px * 3;
    let cands: &[(usize, u8)] = if b5 == 3 {
        &[(16, 2), (24, 3), (32, 3), (48, 3), (64, 3), (96, 3)]
    } else {
        &[(4, 1), (6, 2), (8, 2), (10, 2), (12, 2)]
    };
    let iters = if b5 == 3 { 10 } else { 6 };

    let mut best = blob.to_vec();
    for &(k, nb5) in cands {
        let npal_u16_k = weighted_kmeans_int(&pal_rgb, &hist, k, iters);
        let npal_rgb: Vec<[i32; 3]> = npal_u16_k.iter().map(|&c| rgb565_to_rgb8_int(c)).collect();
        let mut lut = vec![0u8; expected_pal];
        let mut sse = 0u64;
        for idx in 1..expected_pal {
            if hist[idx] == 0 {
                continue;
            }
            // Slot zero is transparent, even when its RGB matches a solid color.
            let mut best_j = 1usize;
            let mut best_d2 = u64::MAX;
            for (j, &c) in npal_rgb.iter().enumerate().skip(1) {
                let d2 = perc_dist2(pal_rgb[idx], c);
                if d2 < best_d2 {
                    best_d2 = d2;
                    best_j = j;
                }
            }
            lut[idx] = best_j as u8;
            sse += hist[idx] * rgb_sse3(pal_rgb[idx], npal_rgb[best_j]);
        }
        if (sse as u128) * 1000u128 > (px_channels as u128) * (mse_limit_x1000 as u128) {
            continue;
        }
        let target_pal_len = match nb5 {
            1 => 4,
            2 => 16,
            _ => 256,
        };
        let mut npal_full = vec![0u16; target_pal_len];
        npal_full[..npal_u16_k.len()].copy_from_slice(&npal_u16_k);

        let mut nraws = Vec::with_capacity(fr);
        if b5 == 3 && nb5 == 3 {
            for r in &raws {
                nraws.push(r.iter().map(|&b| lut[b as usize]).collect());
            }
        } else if b5 == 3 && nb5 == 2 {
            for r in &raws {
                let mut packed = Vec::with_capacity((r.len() + 1) / 2);
                for chunk in r.chunks(2) {
                    let lo = lut[chunk[0] as usize];
                    let hi = if chunk.len() > 1 { lut[chunk[1] as usize] } else { 0 };
                    packed.push(lo | (hi << 4));
                }
                nraws.push(packed);
            }
        } else if b5 == 2 && nb5 == 2 {
            for r in &raws {
                let mut packed = Vec::with_capacity(r.len());
                for &b in r {
                    let lo = lut[(b & 0xF) as usize];
                    let hi = lut[(b >> 4) as usize];
                    packed.push(lo | (hi << 4));
                }
                nraws.push(packed);
            }
        } else {
            // b5 == 2 && nb5 == 1
            for r in &raws {
                let mut packed = Vec::with_capacity(r.len() / 2);
                for pair in r.chunks_exact(2) {
                    let p0 = lut[(pair[0] & 0xF) as usize];
                    let p1 = lut[(pair[0] >> 4) as usize];
                    let p2 = lut[(pair[1] & 0xF) as usize];
                    let p3 = lut[(pair[1] >> 4) as usize];
                    packed.push(p0 | (p1 << 2) | (p2 << 4) | (p3 << 6));
                }
                nraws.push(packed);
            }
        }
        let cand = repack_lz4_frames(blob, nb5, Some(&npal_full), &nraws, enable_deflate);
        if cand.len() < best.len() {
            best = cand;
        }
    }
    Ok(best)
}

/// Character layer types in sec0's composite table (15), referenced by frame table 18.
fn composite_character_layers(sec0: &[u8], sprite_count: usize) -> Result<(HashSet<usize>, HashSet<usize>)> {
    let tables = parse_sec0_subtables(sec0)?;
    let invalid = || EcoError::InvalidArc2 { offset: 0, reason: "Invalid composite layer or frame table".into() };
    let layer_table = tables.get(15).ok_or_else(invalid)?;
    let frame_table = tables.get(18).ok_or_else(invalid)?;
    let mut layers = Vec::new();
    let mut i = 0;
    while i + 2 <= layer_table.len() {
        let mask = rd_u16(layer_table, i);
        i += 2;
        let end = i + 2 * mask.count_ones() as usize;
        if mask & 0xF800 != 0 || end > layer_table.len() {
            return Err(invalid());
        }
        let layer_type = if mask & 0x200 != 0 {
            rd_u16(layer_table, end - if mask & 0x400 != 0 { 4 } else { 2 })
        } else {
            0
        };
        let sprite = if mask & 0x400 != 0 {
            let sid = rd_u16(layer_table, end - 2) as usize;
            (sid < sprite_count).then_some(sid)
        } else {
            None
        };
        layers.push((layer_type, sprite));
        i = end;
    }
    if i != layer_table.len() || frame_table.len() % 4 != 0 {
        return Err(invalid());
    }
    let mut character = HashSet::new();
    let mut eyes = HashSet::new();
    for frame in frame_table.chunks_exact(4) {
        let start = rd_u16(frame, 0) as usize;
        let count = rd_u16(frame, 2) as usize;
        if start == 0xFFFF {
            continue;
        }
        let Some(frame_layers) = layers.get(start..start + count) else { continue };
        for (i, &layer) in frame_layers.iter().enumerate() {
            let (1, Some(eye)) = layer else { continue };
            eyes.insert(eye);
            character.insert(eye);
            if let Some(&(0, Some(body))) = i.checked_sub(1).and_then(|prev| frame_layers.get(prev)) {
                character.insert(body);
            }
            if let Some(&(15, Some(mouth))) = frame_layers.get(i + 1) {
                character.insert(mouth);
            }
        }
    }
    if eyes.is_empty() {
        return Err(invalid());
    }
    Ok((character, eyes))
}

/// Supplement the composite layers with ordinary and egg sprite groups.
fn detect_character_groups(
    sec0: &[u8],
    sec1: &[u8],
    offs: &[usize],
    next_map: &HashMap<usize, usize>,
) -> Result<(HashSet<usize>, HashSet<usize>)> {
    const GROUP: [(u8, u8, u16); 6] = [
        (64, 64, 20), (64, 32, 20), (64, 32, 18),
        (32, 32, 24), (32, 16, 14), (32, 16, 14),
    ];
    let (mut chars, mut eyes) = composite_character_layers(sec0, offs.len())?;
    for (i, group) in offs.windows(6).enumerate() {
        let matches = |k: usize, expected| {
            let o = group[k];
            let b = &sec1[o..next_map[&o]];
            b.len() >= 24 && b[5] <= 3 && (b[8], b[9], rd_u16(b, 6)) == expected
        };
        let faces_match = [1, 2, 4, 5].into_iter().all(|k| matches(k, GROUP[k]));
        let bodies_match = (matches(0, GROUP[0]) && matches(3, GROUP[3]))
            || (matches(0, (32, 32, 5)) && matches(3, (64, 64, 5)));
        if faces_match && bodies_match {
            chars.extend(i..i + 6);
            eyes.extend([i + 1, i + 4]);
        }
    }
    Ok((chars, eyes))
}

/// Lossless frame-level deduplication inside an existing Wave-3 LZ4 (`b4 & 0x08`) sprite.
/// Keeps the EXACT unpadded frame byte length `flen` in the frame table while aligning `foff` to 4 bytes.
fn dedup_lz4_sprite(blob: &[u8]) -> Result<Vec<u8>> {
    if blob.len() < 24 || (blob[4] & 0x08) == 0 {
        return Ok(blob.to_vec());
    }
    let fr = rd_u16(blob, 6) as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    let ftbl_sz = fr * 8;
    if dat_off + ftbl_sz > blob.len() || fr == 0 {
        return Ok(blob.to_vec());
    }

    let mut ftbl = vec![0u8; ftbl_sz];
    let mut payload = Vec::new();
    let mut seen: HashMap<&[u8], (u32, u32)> = HashMap::new();

    for f in 0..fr {
        let foff_raw = rd_u32(blob, dat_off + f * 8);
        if (foff_raw & 0x8000_0000) != 0 {
            return Ok(blob.to_vec());
        }
        let foff = foff_raw as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        let slice = &blob[dat_off + foff..dat_off + foff + flen];
        if let Some(&(ro, rl)) = seen.get(slice) {
            wr_u32(&mut ftbl, f * 8, ro);
            wr_u32(&mut ftbl, f * 8 + 4, rl);
        } else {
            let rel = (ftbl_sz + payload.len()) as u32;
            let len = flen as u32;
            payload.extend_from_slice(slice);
            let pad = (4 - (flen & 3)) & 3;
            payload.resize(payload.len() + pad, 0);
            seen.insert(slice, (rel, len));
            wr_u32(&mut ftbl, f * 8, rel);
            wr_u32(&mut ftbl, f * 8 + 4, len);
        }
    }

    let raw_total = dat_off + ftbl_sz + payload.len();
    let sz_hdr = ((raw_total + 3) & !3) as u32;
    if (sz_hdr as usize) >= blob.len() {
        return Ok(blob.to_vec());
    }
    let mut out = Vec::with_capacity(sz_hdr as usize);
    out.extend_from_slice(&blob[0..dat_off]);
    wr_u32(&mut out, 0, sz_hdr);
    out.extend_from_slice(&ftbl);
    out.extend_from_slice(&payload);
    out.resize(sz_hdr as usize, 0);
    Ok(out)
}

/// Lossless RLE8 (`b4 & 0x20`) -> Wave-3 native LZ4 / Deflate (`b4 & 0x08`) sprite converter.
fn optimize_sprite_to_lz4(blob: &[u8], enable_deflate: bool) -> Result<Vec<u8>> {
    if blob.len() < 24 {
        return Ok(blob.to_vec());
    }
    let b4 = blob[4];
    if (b4 & 0x08) != 0 || (b4 & 0x20) == 0 {
        return Ok(blob.to_vec());
    }
    let b5 = blob[5];
    if b5 > 3 {
        return Ok(blob.to_vec());
    }
    let fr = rd_u16(blob, 6) as usize;
    let w = blob[8] as usize;
    let h = blob[9] as usize;
    let dat_off = rd_u32(blob, 20) as usize;
    let bpp = 1usize << b5;
    let stride = (w * h * bpp).div_ceil(8);
    let ftbl_sz = fr * 8;
    if dat_off + ftbl_sz > blob.len() || fr == 0 || stride == 0 || stride > 0x4000 {
        return Ok(blob.to_vec());
    }

    let mut ftbl = vec![0u8; ftbl_sz];
    let mut payload = Vec::new();
    let mut seen: HashMap<Vec<u8>, (u32, u32)> = HashMap::new();

    for f in 0..fr {
        let foff_raw = rd_u32(blob, dat_off + f * 8);
        if (foff_raw & 0x8000_0000) != 0 {
            return Ok(blob.to_vec());
        }
        let foff = foff_raw as usize;
        let flen = rd_u32(blob, dat_off + f * 8 + 4) as usize;
        if dat_off + foff + flen > blob.len() {
            return Ok(blob.to_vec());
        }
        let orig_comp = &blob[dat_off + foff..dat_off + foff + flen];
        let raw = decode_rle8(orig_comp, stride, 0x53)?;
        let enc = encode_w3_frame(&raw, 0x53, enable_deflate);

        if let Some(&(ro, rl)) = seen.get(&enc) {
            wr_u32(&mut ftbl, f * 8, ro);
            wr_u32(&mut ftbl, f * 8 + 4, rl);
        } else {
            let rel = (ftbl_sz + payload.len()) as u32;
            let len = enc.len() as u32;
            payload.extend_from_slice(&enc);
            let pad = (4 - (enc.len() & 3)) & 3;
            payload.resize(payload.len() + pad, 0);
            seen.insert(enc, (rel, len));
            wr_u32(&mut ftbl, f * 8, rel);
            wr_u32(&mut ftbl, f * 8 + 4, len);
        }
    }

    let raw_total = dat_off + ftbl_sz + payload.len();
    let sz_hdr = ((raw_total + 3) & !3) as u32;
    if (sz_hdr as usize) >= blob.len() {
        return Ok(blob.to_vec());
    }
    let mut out = Vec::with_capacity(sz_hdr as usize);
    out.extend_from_slice(&blob[0..dat_off]);
    wr_u32(&mut out, 0, sz_hdr);
    out[4] = (b4 & !0x20) | 0x08;
    out.extend_from_slice(&ftbl);
    out.extend_from_slice(&payload);
    out.resize(sz_hdr as usize, 0);
    Ok(out)
}

pub(crate) fn sprite_offsets(sec1: &[u8]) -> Result<Vec<usize>> {
    if sec1.len() < 4 {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: "sec1 too short".into(),
        });
    }
    let first_off = rd_u32(sec1, 0) as usize;
    if first_off == 0 || first_off % 4 != 0 || first_off > sec1.len() {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: format!("Invalid sec1 offset table {first_off}"),
        });
    }
    let n_spr = first_off / 4;
    let mut offs = Vec::with_capacity(n_spr);
    for i in 0..n_spr {
        let off = rd_u32(sec1, i * 4) as usize;
        if !(first_off..sec1.len()).contains(&off) {
            return Err(EcoError::InvalidArc2 { offset: off, reason: "Sprite offset outside image data".into() });
        }
        offs.push(off);
    }
    Ok(offs)
}

#[cfg(test)]
#[test]
fn sprite_offsets_reject_truncated_and_out_of_range_entries() {
    assert!(sprite_offsets(&[0; 3]).is_err());
    assert!(sprite_offsets(&[8, 0, 0, 0, 4, 0, 0, 0, 0]).is_err());
    assert!(sprite_offsets(&[8, 0, 0, 0, 9, 0, 0, 0, 0]).is_err());
    assert_eq!(sprite_offsets(&[8, 0, 0, 0, 8, 0, 0, 0, 0]).unwrap(), [8, 8]);
}

/// Compact `sec1` sprites (deduplication + DP-RLE8 + Optimal DP-LZ4 + lossless bit-depth drop
/// + optional font glyph blank-aliasing + optional per-sprite R-D perceptual lossy quantization).
pub fn compact_sec1(
    sec0: &[u8],
    sec1: &[u8],
    enable_rle_dedup: bool,
    enable_wave3_lz4_chars: bool,
    enable_deflate_sprites: bool,
    lossy_preset: LossySpritePreset,
    font_keep_sets: &HashMap<usize, HashSet<usize>>,
) -> Result<(Vec<u8>, Sec1CompactStats)> {
    compact_sec1_with_policy(sec0, sec1, enable_rle_dedup, enable_wave3_lz4_chars,
        enable_deflate_sprites, false, lossy_preset, font_keep_sets)
}

pub(crate) fn compact_sec1_with_policy(
    sec0: &[u8],
    sec1: &[u8],
    enable_rle_dedup: bool,
    enable_wave3_lz4_chars: bool,
    enable_deflate_sprites: bool,
    deflate_static_only: bool,
    lossy_preset: LossySpritePreset,
    font_keep_sets: &HashMap<usize, HashSet<usize>>,
) -> Result<(Vec<u8>, Sec1CompactStats)> {
    let offs = sprite_offsets(sec1)?;
    let n_spr = offs.len();
    let first_off = n_spr * 4;
    let mut sorted_uniq: Vec<usize> = offs.iter().copied().collect::<HashSet<_>>().into_iter().collect();
    sorted_uniq.sort_unstable();
    let mut next_map: HashMap<usize, usize> = HashMap::with_capacity(sorted_uniq.len());
    for (idx, &o) in sorted_uniq.iter().enumerate() {
        let nxt = sorted_uniq.get(idx + 1).copied().unwrap_or(sec1.len());
        next_map.insert(o, nxt);
    }

    let sec1_has_lz4 = sorted_uniq.iter().any(|&o| {
        let b = &sec1[o..next_map[&o]];
        b.len() >= 5 && (b[4] & 0x08) != 0
    });
    let (char_sids, _eye_sids) = detect_character_groups(sec0, sec1, &offs, &next_map)?;

    // Map sprite_id -> kept font frame set, and process each unique physical sprite once
    let mut off_to_sids: HashMap<usize, Vec<usize>> = HashMap::new();
    for (sid, &o) in offs.iter().enumerate() {
        off_to_sids.entry(o).or_default().push(sid);
    }

    let mut new_blobs: Vec<Vec<u8>> = Vec::with_capacity(sorted_uniq.len());
    let mut orig_off_to_new_off: HashMap<usize, usize> = HashMap::new();
    let mut blob_dedup: HashMap<Vec<u8>, usize> = HashMap::new();

    let mut cur_off = first_off;
    let mut dedup_refs = 0usize;
    let mut dedup_bytes_saved = 0usize;
    let mut rle_bytes_saved = 0usize;
    let mut lz4_bytes_saved = 0usize;
    let mut wave3_verbatim = 0usize;
    let mut font_pruned_bytes = 0usize;
    let mut bitdrop_bytes_saved = 0usize;
    let mut lossy_bytes_saved = 0usize;

    for &orig_off in &sorted_uniq {
        let orig_end = next_map[&orig_off];
        let orig_slice = &sec1[orig_off..orig_end];
        let sids = &off_to_sids[&orig_off];

        let is_char = sids.iter().any(|sid| char_sids.contains(sid));
        let is_font = !is_char
            && (sids.iter().all(|sid| font_keep_sets.contains_key(sid))
                || (orig_slice.len() >= 24 && rd_u16(orig_slice, 6) > 200));
        if (enable_rle_dedup || !font_keep_sets.is_empty()) && !enable_wave3_lz4_chars && is_char && orig_slice.get(4).is_some_and(|b| b & 0x08 != 0) {
            return Err(EcoError::InvalidArc2 {
                offset: orig_off,
                reason: "Connection Fidelity requires a stock dump. The input contains LZ4 character sprites.".into(),
            });
        }
        // In Connection Fidelity mode, preserve all character sprites (bodies, mouths, eyes) verbatim.
        // In No-Playdates / Max Compaction mode, bodies, mouths & eyes all compress cleanly to Wave-3 LZ4
        // (verified 0/16384 pixel diff & 0 HardFaults in Capybara).
        let preserve = is_char && !enable_wave3_lz4_chars;
        let mut working = orig_slice.to_vec();
        if !is_char && sids.iter().all(|sid| font_keep_sets.contains_key(sid)) {
            let keep = sids.iter().flat_map(|sid| font_keep_sets[sid].iter().copied()).collect();
            let pruned = prune_font_sprite_frames(&working, &keep)?;
            if pruned.len() < working.len() {
                font_pruned_bytes += working.len() - pruned.len();
                working = pruned;
            }
        }

        if enable_rle_dedup && !preserve {
            let is_w3 = working.len() >= 5 && (working[4] & 0x08) != 0;
            if is_w3 {
                let opt = if !is_font {
                    let d = dedup_lz4_sprite(&working)?;
                    let r = reencode_lz4_sprite_opt(&d, false)?;
                    if r.len() < d.len() { r } else { d }
                } else {
                    dedup_lz4_sprite(&working)?
                };
                if opt.len() < working.len() {
                    lz4_bytes_saved += working.len() - opt.len();
                    working = opt;
                } else {
                    wave3_verbatim += 1;
                }
            } else if working.len() >= 5 && (working[4] & 0x20) != 0 {
                let rle_opt = optimize_standard_sprite(&working)?;
                let best = if rle_opt.len() < working.len() {
                    rle_opt
                } else {
                    working.clone()
                };
                let rle_gain = working.len() - best.len();
                if sec1_has_lz4 && (!is_char || enable_wave3_lz4_chars) {
                    let lz4_opt = optimize_sprite_to_lz4(&working, false)?;
                    if lz4_opt.len() < best.len() {
                        lz4_bytes_saved += best.len() - lz4_opt.len();
                        rle_bytes_saved += rle_gain;
                        working = lz4_opt;
                    } else {
                        rle_bytes_saved += rle_gain;
                        working = best;
                    }
                } else {
                    rle_bytes_saved += rle_gain;
                    working = best;
                }
            }

            // Lossless palette-remapped bit-depth reduction & optional R-D perceptual lossy quantization
            // on non-character, non-font Wave-3 LZ4 sprites (character palettes stay 100% lossless!).
            if sec1_has_lz4 && !is_char && !is_font && working.len() >= 24 && (working[4] & 0x08) != 0 {
                let bd = try_lossless_bitdepth_drop(&working, false)?;
                if bd.len() < working.len() {
                    bitdrop_bytes_saved += working.len() - bd.len();
                    working = bd;
                }
                if lossy_preset != LossySpritePreset::Off {
                    let lo = try_rd_lossy_sprite(&working, lossy_preset, false)?;
                    if lo.len() < working.len() {
                        lossy_bytes_saved += working.len() - lo.len();
                        working = lo;
                    }
                }
            }

            // Single final pass: 2-pass Zopfli-Lite RFC 1951 Raw Deflate (100% lossless on top of LZ4/bitdrop/R-D)
            if enable_deflate_sprites && sec1_has_lz4 && working.len() >= 24 && (working[4] & 0x08) != 0
                && (!deflate_static_only || (!is_char && !is_font && rd_u16(&working, 6) == 1))
            {
                let df = reencode_lz4_sprite_opt(&working, true)?;
                if df.len() < working.len() {
                    lz4_bytes_saved += working.len() - df.len();
                    working = df;
                }
            }
        }

        if !enable_rle_dedup && font_keep_sets.is_empty() {
            continue;
        }
        // Stock sprite offsets are word aligned. Keep protected blobs byte-for-byte.
        if !preserve {
            let pad = (4 - (working.len() & 3)) & 3;
            working.resize(working.len() + pad, 0);
        }

        if enable_rle_dedup {
            if let Some(&existing_off) = blob_dedup.get(&working) {
                dedup_refs += 1;
                dedup_bytes_saved += working.len();
                orig_off_to_new_off.insert(orig_off, existing_off);
                continue;
            }
            blob_dedup.insert(working.clone(), cur_off);
        }
        orig_off_to_new_off.insert(orig_off, cur_off);
        cur_off += working.len();
        new_blobs.push(working);
    }

    let mut out = Vec::with_capacity(cur_off);
    if !enable_rle_dedup && font_keep_sets.is_empty() {
        out.extend_from_slice(sec1);
    } else {
        for &o in &offs {
            out.extend_from_slice(&(orig_off_to_new_off[&o] as u32).to_le_bytes());
        }
        for b in &new_blobs {
            out.extend_from_slice(b);
        }
    }

    let stats = Sec1CompactStats {
        orig_bytes: sec1.len(),
        new_bytes: out.len(),
        sprite_count: n_spr,
        unique_sprites: sorted_uniq.len(),
        dedup_refs,
        dedup_bytes_saved,
        rle_bytes_saved,
        lz4_bytes_saved,
        wave3_verbatim_sprites: wave3_verbatim,
        font_pruned_bytes,
        bitdrop_bytes_saved,
        lossy_bytes_saved,
    };
    Ok((out, stats))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn solid_black_never_maps_to_the_transparent_key() {
        let mut header = [0u8; 24];
        header[6] = 1;
        header[8] = 128;
        header[9] = 128;
        let raw = vec![0x10; 8192]; // Alternating clear and opaque black.
        let source = repack_lz4_frames(&header, 2, Some(&[0; 16]), &[raw], false);
        for mode in [LossySpritePreset::Hifi, LossySpritePreset::Balanced, LossySpritePreset::Extreme] {
            let output = try_rd_lossy_sprite(&source, mode, false).unwrap();
            assert_eq!(output[5], 1);
            let data = rd_u32(&output, 20) as usize;
            let start = data + rd_u32(&output, data) as usize;
            let end = start + rd_u32(&output, data + 4) as usize;
            let decoded = decode_lz4_block(&output[start..end], 0x53).unwrap();
            assert_eq!(decoded.len(), 4096);
            assert!(decoded.iter().all(|&b| b == 0x44));
        }
    }

    #[test]
    fn composite_eye_detection_does_not_require_stock_group_dimensions() {
        let mut tables = vec![Vec::new(); 19];
        for (layer, sprite) in [(0u16, 8u16), (1, 9), (15, 10)] {
            for value in [0x600, layer, sprite] {
                tables[15].extend_from_slice(&value.to_le_bytes());
            }
        }
        tables[18].extend_from_slice(&[0, 0, 3, 0]);
        let (characters, eyes) = composite_character_layers(&build_sec0_subtables(&tables), 11).unwrap();
        assert_eq!(characters, HashSet::from([8, 9, 10]));
        assert_eq!(eyes, HashSet::from([9]));
    }

    #[test]
    fn lz4_hc_roundtrips_all_patterns() {
        let mut samples: Vec<Vec<u8>> = vec![
            vec![],
            vec![0x42],
            b"short<13".to_vec(),
            vec![0xAA; 4096],
            (0..2048).map(|i| ((i * 7 + (i >> 3)) & 0xFF) as u8).collect(),
        ];
        // Pseudo-random incompressible + compressible mix
        let mut x = 0x1234_5678u32;
        let mut mix = Vec::with_capacity(1500);
        for i in 0..1500 {
            x = x.wrapping_mul(1664525).wrapping_add(1013904223);
            mix.push(if (i & 3) == 0 { 0x11 } else { (x >> 24) as u8 });
        }
        samples.push(mix);

        for raw in samples {
            let enc = encode_lz4_hc(&raw, 0x53);
            let dec = decode_lz4_block(&enc, 0x53).expect("valid lz4 block");
            assert_eq!(dec, raw, "mismatch for raw len {}", raw.len());
        }
    }

    #[test]
    fn lz4_sprite_conversion_preserves_exact_unpadded_flen() {
        // Construct a synthetic 2-frame 32x32 4bpp (stride 512) identical-frame RLE8 sprite
        let w = 32usize;
        let h = 32usize;
        let stride = (w * h * 4) / 8;
        let mut raw = vec![0u8; stride];
        for (idx, b) in raw.iter_mut().enumerate() {
            *b = if (idx % 32) < 16 { 0x12 } else { ((idx * 13) & 0xFF) as u8 };
        }
        let mut rle_f = encode_rle8_optimal(&raw, 0x53);
        let pad = (4 - (rle_f.len() & 3)) & 3;
        rle_f.resize(rle_f.len() + pad, 0);

        let dat_off = 24u32;
        let ftbl_sz = 16u32;
        let f0_rel = ftbl_sz;
        let f1_rel = ftbl_sz + rle_f.len() as u32;
        let total_len = dat_off + ftbl_sz + (rle_f.len() as u32) * 2;
        let mut blob = vec![0u8; total_len as usize];
        wr_u32(&mut blob, 0, total_len);
        blob[4] = 0xA7;
        blob[5] = 2; // 4bpp
        blob[6..8].copy_from_slice(&2u16.to_le_bytes());
        blob[8] = w as u8;
        blob[9] = h as u8;
        wr_u32(&mut blob, 20, dat_off);
        wr_u32(&mut blob, dat_off as usize, f0_rel);
        wr_u32(&mut blob, dat_off as usize + 4, rle_f.len() as u32);
        wr_u32(&mut blob, dat_off as usize + 8, f1_rel);
        wr_u32(&mut blob, dat_off as usize + 12, rle_f.len() as u32);
        blob[dat_off as usize + ftbl_sz as usize..dat_off as usize + ftbl_sz as usize + rle_f.len()]
            .copy_from_slice(&rle_f);
        blob[dat_off as usize + ftbl_sz as usize + rle_f.len()..].copy_from_slice(&rle_f);

        let lz = optimize_sprite_to_lz4(&blob, false).expect("lz4 pack");
        assert_eq!(lz[4], 0x8F);
        let f0_o = rd_u32(&lz, 24) as usize;
        let f0_l = rd_u32(&lz, 28) as usize;
        let f1_o = rd_u32(&lz, 32) as usize;
        let f1_l = rd_u32(&lz, 36) as usize;
        assert_eq!(f0_o, f1_o, "identical frames must dedup");
        assert_eq!(f0_l, f1_l);
        assert_eq!(f0_o % 4, 0, "frame offset must be 4-byte aligned");
        let dec = decode_lz4_block(&lz[24 + f0_o..24 + f0_o + f0_l], 0x53).expect("decode");
        assert_eq!(dec, raw);
    }
}
