use std::collections::{HashMap, HashSet};

use serde::{Deserialize, Serialize};

use crate::arc2::{build_arc2_aliased, parse_arc2, parse_sec0_subtables, rd_u16, rd_u32};
use crate::rom::{EcoError, Result};

pub const ALL_LANG_CODES: [&str; 9] = ["JP", "EN", "FR", "DE", "PT", "ES", "IT", "ZH", "KO"];

#[derive(Debug, Clone)]
pub struct FontTableInfo {
    pub font_id: usize,
    pub spr_id: usize,
    pub w: u16,
    pub h: u16,
    pub count: usize,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LocalePruneStats {
    pub kept_languages: Vec<String>,
    pub dropped_languages: Vec<String>,
    pub primary_fallback: String,
    pub orig_sec2_bytes: usize,
    pub new_sec2_bytes: usize,
    pub sec2_bytes_saved: usize,
    pub font2_kept_glyphs: usize,
    pub font2_total_glyphs: usize,
    pub font1_kept_glyphs: usize,
    pub font1_total_glyphs: usize,
}

pub fn lang_code_to_index(code: &str) -> Result<usize> {
    let up = code.trim().to_ascii_uppercase();
    ALL_LANG_CODES
        .iter()
        .position(|&c| c == up)
        .ok_or_else(|| EcoError::InvalidLanguage(code.to_string()))
}

pub fn parse_font_tables(sec0: &[u8]) -> Result<Vec<FontTableInfo>> {
    let tbls = parse_sec0_subtables(sec0)?;
    if tbls.len() < 2 || tbls[0].len() < 10 {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: "Missing font tables tbl[0]/tbl[1]".into(),
        });
    }
    let mut fonts = Vec::with_capacity(5);
    for fi in 0..5 {
        let fo = (rd_u16(&tbls[0], fi * 2) as usize) * 2;
        if fo + 8 > tbls[1].len() {
            return Err(EcoError::InvalidArc2 {
                offset: fo,
                reason: format!("Font {fi} header out of bounds"),
            });
        }
        let spr_id = rd_u16(&tbls[1], fo) as usize;
        let w = rd_u16(&tbls[1], fo + 2);
        let h = rd_u16(&tbls[1], fo + 4);
        let count = rd_u16(&tbls[1], fo + 6) as usize;
        fonts.push(FontTableInfo {
            font_id: fi,
            spr_id,
            w,
            h,
            count,
        });
    }
    Ok(fonts)
}

/// Extract every 1-based glyph index referenced by a single language's `sec2` string table.
pub fn extract_lang_glyph_ids(lang_blob: &[u8], max_glyph: usize) -> HashSet<usize> {
    let mut used = HashSet::new();
    if lang_blob.len() < 4 {
        return used;
    }
    let first_off = (rd_u32(lang_blob, 0) as usize) * 2;
    if first_off < 4 || first_off > lang_blob.len() || first_off % 4 != 0 {
        return used;
    }
    let n_strs = first_off / 4;
    for idx in 0..n_strs {
        let s = (rd_u32(lang_blob, idx * 4) as usize) * 2;
        let e = if idx + 1 < n_strs {
            (rd_u32(lang_blob, (idx + 1) * 4) as usize) * 2
        } else {
            lang_blob.len()
        };
        if s >= e || e > lang_blob.len() {
            continue;
        }
        let mut p = s;
        while p + 2 <= e {
            let x = rd_u16(lang_blob, p) as usize;
            p += 2;
            if x == 0xFFFF {
                break;
            }
            if (1..=max_glyph).contains(&x) {
                used.insert(x);
            }
        }
    }
    used
}

/// Prune `sec2` to keep ONLY `keep_langs` (any non-empty subset of the 9 languages),
/// safely aliasing dropped language sections to the primary kept language (0 extra bytes,
/// 100% crash-proof even if an existing save was set to a dropped language!).
/// Also computes exact zero-index-shift `keep_frames_0based` sets for `Font 1` and `Font 2`.
pub fn build_pruned_locale(
    sec0: &[u8],
    sec2: &[u8],
    keep_langs: &[String],
    prune_dead_glyphs: bool,
) -> Result<(Vec<u8>, HashMap<usize, HashSet<usize>>, LocalePruneStats)> {
    if keep_langs.is_empty() {
        return Err(EcoError::NoLanguagesSelected);
    }
    let mut keep_indices = Vec::new();
    for code in keep_langs {
        let idx = lang_code_to_index(code)?;
        if !keep_indices.contains(&idx) {
            keep_indices.push(idx);
        }
    }
    let sec2_arc = parse_arc2(sec2, 0)?;
    if sec2_arc.sections.len() != 9 {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: format!("Expected 9 language sections in sec2, got {}", sec2_arc.sections.len()),
        });
    }
    let fonts = parse_font_tables(sec0)?;

    // Prefer EN as primary fallback if kept, otherwise first selected language
    let primary_idx = if keep_indices.contains(&1) {
        1
    } else {
        keep_indices[0]
    };

    // Build aliased sec2: only unique kept language blobs are stored; dropped indices alias primary_idx!
    let mut kept_blobs: Vec<&[u8]> = Vec::with_capacity(keep_indices.len());
    let mut lang_to_blob_pos: HashMap<usize, usize> = HashMap::new();
    for &li in &keep_indices {
        let bpos = kept_blobs.len();
        kept_blobs.push(&sec2_arc.sections[li].data);
        lang_to_blob_pos.insert(li, bpos);
    }
    let primary_bpos = lang_to_blob_pos[&primary_idx];
    let sec_ids: Vec<u32> = sec2_arc.sections.iter().map(|s| s.sec_id).collect();
    let sec_to_blob: Vec<usize> = (0..9)
        .map(|li| *lang_to_blob_pos.get(&li).unwrap_or(&primary_bpos))
        .collect();

    let new_sec2 = if keep_indices.len() == 9 {
        sec2.to_vec()
    } else {
        build_arc2_aliased(&sec_ids, &kept_blobs, &sec_to_blob)
    };

    // Compute exact zero-index-shift kept 0-based frames for Font 2 (and Font 1)
    let mut font_keep_sets: HashMap<usize, HashSet<usize>> = HashMap::new();
    let f1 = &fonts[1];
    let f2 = &fonts[2];

    let mut f2_keep_0based: HashSet<usize> = HashSet::new();
    let mut f1_keep_0based: HashSet<usize> = HashSet::new();

    let do_font_prune = prune_dead_glyphs;
    if do_font_prune {
        // Always keep full safety core: frames 0..450 (common characters and name-entry keyboard).
        // Dynamic glyph use cannot be inferred from these static strings.
        for f in 0..450usize.min(f2.count) {
            f2_keep_0based.insert(f);
        }
        for f in 0..450usize.min(f1.count) {
            f1_keep_0based.insert(f);
        }
        // Add every 1-based glyph index used by ANY kept language (including ZH/KO/JP kanji!)
        for &li in &keep_indices {
            let used1 = extract_lang_glyph_ids(&sec2_arc.sections[li].data, f2.count);
            for g1 in used1 {
                f2_keep_0based.insert(g1 - 1);
                if g1 <= f1.count {
                    f1_keep_0based.insert(g1 - 1);
                }
            }
        }
        // If ZH or KO is kept, preserve all of Font 1's 1..2830 frames as extra safety margin
        if keep_indices.contains(&7) || keep_indices.contains(&8) {
            for f in 0..f1.count {
                f1_keep_0based.insert(f);
            }
        }
        for (font, keep) in [(f1, &f1_keep_0based), (f2, &f2_keep_0based)] {
            if fonts.iter().any(|other| other.spr_id == font.spr_id && ![1, 2].contains(&other.font_id)) {
                continue;
            }
            font_keep_sets.entry(font.spr_id).or_default().extend(keep);
        }
    } else {
        for f in 0..f2.count {
            f2_keep_0based.insert(f);
        }
        for f in 0..f1.count {
            f1_keep_0based.insert(f);
        }
    }

    let kept_languages: Vec<String> = (0..9)
        .filter(|i| keep_indices.contains(i))
        .map(|i| ALL_LANG_CODES[i].to_string())
        .collect();
    let dropped_languages: Vec<String> = (0..9)
        .filter(|i| !keep_indices.contains(i))
        .map(|i| ALL_LANG_CODES[i].to_string())
        .collect();

    let stats = LocalePruneStats {
        kept_languages,
        dropped_languages,
        primary_fallback: ALL_LANG_CODES[primary_idx].to_string(),
        orig_sec2_bytes: sec2.len(),
        new_sec2_bytes: new_sec2.len(),
        sec2_bytes_saved: sec2.len().saturating_sub(new_sec2.len()),
        font2_kept_glyphs: f2_keep_0based.len(),
        font2_total_glyphs: f2.count,
        font1_kept_glyphs: f1_keep_0based.len(),
        font1_total_glyphs: f1.count,
    };

    Ok((new_sec2, font_keep_sets, stats))
}
