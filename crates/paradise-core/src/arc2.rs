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

/// Compact `sec1` sprites (deduplication + Wave-3-safe DP-RLE8 + optional font glyph blank-aliasing).
pub fn compact_sec1(
    sec1: &[u8],
    enable_rle_dedup: bool,
    font_keep_sets: &HashMap<usize, HashSet<usize>>,
) -> Result<(Vec<u8>, Sec1CompactStats)> {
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
        offs.push(rd_u32(sec1, i * 4) as usize);
    }
    let mut sorted_uniq: Vec<usize> = offs.iter().copied().collect::<HashSet<_>>().into_iter().collect();
    sorted_uniq.sort_unstable();
    let mut next_map: HashMap<usize, usize> = HashMap::with_capacity(sorted_uniq.len());
    for (idx, &o) in sorted_uniq.iter().enumerate() {
        let nxt = sorted_uniq.get(idx + 1).copied().unwrap_or(sec1.len());
        next_map.insert(o, nxt);
    }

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
    let mut wave3_verbatim = 0usize;
    let mut font_pruned_bytes = 0usize;

    for &orig_off in &sorted_uniq {
        let orig_end = next_map[&orig_off];
        let orig_slice = &sec1[orig_off..orig_end];
        let sids = &off_to_sids[&orig_off];

        // Check if this sprite is one of our prunable Font sprites
        let mut working = orig_slice.to_vec();
        if let Some(keep) = sids.iter().find_map(|sid| font_keep_sets.get(sid)) {
            let pruned = prune_font_sprite_frames(&working, keep)?;
            if pruned.len() < working.len() {
                font_pruned_bytes += working.len() - pruned.len();
                working = pruned;
            }
        }

        if enable_rle_dedup {
            let is_w3 = working.len() >= 5 && (working[4] & 0x08) != 0;
            if is_w3 {
                wave3_verbatim += 1;
            } else {
                let opt = optimize_standard_sprite(&working)?;
                if opt.len() < working.len() {
                    rle_bytes_saved += working.len() - opt.len();
                    working = opt;
                }
            }
        }

        // Pad to 4 bytes
        let pad = (4 - (working.len() & 3)) & 3;
        working.resize(working.len() + pad, 0);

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
    for &o in &offs {
        out.extend_from_slice(&(orig_off_to_new_off[&o] as u32).to_le_bytes());
    }
    for b in &new_blobs {
        out.extend_from_slice(b);
    }

    let stats = Sec1CompactStats {
        orig_bytes: sec1.len(),
        new_bytes: out.len(),
        sprite_count: n_spr,
        unique_sprites: sorted_uniq.len(),
        dedup_refs,
        dedup_bytes_saved,
        rle_bytes_saved,
        wave3_verbatim_sprites: wave3_verbatim,
        font_pruned_bytes,
    };
    Ok((out, stats))
}
