use std::collections::{HashMap, HashSet};

use crate::rom::{EcoError, Result};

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

/// Decode a Wave-3 native LZ4 raw block (after XOR with `xor_key`, typically 0x53).
pub fn decode_lz4_block(comp: &[u8], xor_key: u8) -> Result<Vec<u8>> {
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

/// Deterministic lazy HC-style raw LZ4 block encoder (must match JS `encodeLz4HC` byte-for-byte).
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

    let mut head: HashMap<u32, Vec<usize>> = HashMap::new();
    let mend = n - 5;
    let find_best = |head: &HashMap<u32, Vec<usize>>, pos: usize| -> (usize, usize) {
        let key = u32::from_le_bytes([src[pos], src[pos + 1], src[pos + 2], src[pos + 3]]);
        let mut best_len = 0usize;
        let mut best_off = 0usize;
        if let Some(list) = head.get(&key) {
            let start = list.len().saturating_sub(64);
            for &c in list[start..].iter().rev() {
                let off = pos - c;
                if off > 0xFFFF {
                    break;
                }
                if best_len >= 4 && src[c + best_len] != src[pos + best_len] {
                    continue;
                }
                let mut ml = 0usize;
                while pos + ml < mend && src[c + ml] == src[pos + ml] {
                    ml += 1;
                }
                if ml >= 4 && ml > best_len {
                    best_len = ml;
                    best_off = off;
                    if pos + ml >= mend {
                        break;
                    }
                }
            }
        }
        (best_len, best_off)
    };
    let insert = |head: &mut HashMap<u32, Vec<usize>>, pos: usize| {
        let key = u32::from_le_bytes([src[pos], src[pos + 1], src[pos + 2], src[pos + 3]]);
        head.entry(key).or_default().push(pos);
    };

    let mut i = 0usize;
    let mut anchor = 0usize;
    let lim = n - 12;
    while i < lim {
        let (ml, off) = find_best(&head, i);
        insert(&mut head, i);
        if ml < 4 {
            i += 1;
            continue;
        }
        if i + 1 < lim {
            let (ml2, _) = find_best(&head, i + 1);
            if ml2 > ml + 1 {
                i += 1;
                continue;
            }
        }
        emit(&mut out, anchor, i, off, ml);
        let end = i + ml;
        let lim_end = end.min(lim);
        for k in (i + 1)..lim_end {
            insert(&mut head, k);
        }
        i = end;
        anchor = i;
    }
    emit(&mut out, anchor, n, 0, 0);
    for b in &mut out {
        *b ^= xor_key;
    }
    out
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

/// Lossless RLE8 (`b4 & 0x20`) -> Wave-3 native LZ4 (`b4 & 0x08`) sprite converter.
fn optimize_sprite_to_lz4(blob: &[u8]) -> Result<Vec<u8>> {
    if blob.len() < 24 {
        return Ok(blob.to_vec());
    }
    let b4 = blob[4];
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
    let ftbl_sz = fr * 8;
    if dat_off + ftbl_sz > blob.len() || fr == 0 || stride == 0 {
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
        let enc = encode_lz4_hc(&raw, 0x53);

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

/// Compact `sec1` sprites (deduplication + DP-RLE8 + Wave-3 native LZ4 + optional font glyph blank-aliasing).
pub fn compact_sec1(
    sec0: &[u8],
    sec1: &[u8],
    enable_rle_dedup: bool,
    enable_wave3_lz4_chars: bool,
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
    let (char_sids, eye_sids) = detect_character_groups(sec0, sec1, &offs, &next_map)?;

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

    for &orig_off in &sorted_uniq {
        let orig_end = next_map[&orig_off];
        let orig_slice = &sec1[orig_off..orig_end];
        let sids = &off_to_sids[&orig_off];

        let is_eye = sids.iter().any(|sid| eye_sids.contains(sid));
        let is_char = sids.iter().any(|sid| char_sids.contains(sid));
        if (enable_rle_dedup || !font_keep_sets.is_empty()) && !enable_wave3_lz4_chars && is_char && orig_slice.get(4).is_some_and(|b| b & 0x08 != 0) {
            return Err(EcoError::InvalidArc2 {
                offset: orig_off,
                reason: "Connection Fidelity requires a stock dump. The input contains LZ4 character sprites.".into(),
            });
        }
        let preserve = is_eye || (is_char && !enable_wave3_lz4_chars);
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
                let opt = dedup_lz4_sprite(&working)?;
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
                    let lz4_opt = optimize_sprite_to_lz4(&working)?;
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
    };
    Ok((out, stats))
}

#[cfg(test)]
mod tests {
    use super::*;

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

        let lz = optimize_sprite_to_lz4(&blob).expect("lz4 pack");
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
