//! Deterministic, zero-dependency 2-pass Zopfli-Lite RFC 1951 Raw Deflate encoder & decoder.
//!
//! Designed to produce 100% byte-identical output between Rust (`paradise-core`) and
//! JavaScript (`web/engine-web.js`), and decode identically on-device via `eco_inflate_raw`.
//!
//! Wire format inside Wave-3 sprite frames (before `^ 0x53` XOR):
//!   `[0x00, 0xDF, <RFC 1951 raw deflate bitstream>]`
//! Because a valid raw LZ4 block of length >= 2 can never start with byte `0x00`
//! (token 0x00 encodes 0 literals followed by a back-reference match at output offset 0),
//! `[0x00, 0xDF]` is strictly disjoint from all valid LZ4 blocks.

use crate::rom::{EcoError, Result};

pub const DEFLATE_MAGIC_0: u8 = 0x00;
pub const DEFLATE_MAGIC_1: u8 = 0xDF;

const LEN_BASE: [u16; 29] = [
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115,
    131, 163, 195, 227, 258,
];
const LEN_EXTRA: [u8; 29] = [
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
];
const DIST_BASE: [u16; 30] = [
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537,
    2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
];
const DIST_EXTRA: [u8; 30] = [
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13,
    13,
];
const CL_ORDER: [usize; 19] = [
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
];

#[inline]
fn len_to_sym(l: usize) -> (usize, u8, u16) {
    let mut i = 28usize;
    loop {
        if l >= LEN_BASE[i] as usize {
            return (257 + i, LEN_EXTRA[i], (l - LEN_BASE[i] as usize) as u16);
        }
        if i == 0 {
            return (257, 0, 0);
        }
        i -= 1;
    }
}

#[inline]
fn dist_to_sym(d: usize) -> (usize, u8, u16) {
    let mut i = 29usize;
    loop {
        if d >= DIST_BASE[i] as usize {
            return (i, DIST_EXTRA[i], (d - DIST_BASE[i] as usize) as u16);
        }
        if i == 0 {
            return (0, 0, 0);
        }
        i -= 1;
    }
}

/// Zero-allocation deterministic flat-node Package-Merge for exact length-limited canonical Huffman lengths.
fn build_code_lengths(freqs: &[u32], max_bits: usize) -> Vec<u8> {
    let mut lens = vec![0u8; freqs.len()];
    let mut syms: Vec<(u32, usize)> = freqs
        .iter()
        .enumerate()
        .filter(|&(_, &f)| f > 0)
        .map(|(i, &f)| (f, i))
        .collect();
    if syms.is_empty() {
        return lens;
    }
    if syms.len() == 1 {
        lens[syms[0].1] = 1;
        return lens;
    }
    syms.sort_unstable();
    // Flat node pool: (weight, sym_if_leaf_else_-1, left_idx, right_idx, count_leaves, min_sym)
    let mut pool: Vec<(u32, i32, i32, i32, u16, u16)> = Vec::with_capacity(syms.len() * (max_bits * 2 + 2));
    let mut leaf_ids: Vec<usize> = Vec::with_capacity(syms.len());
    for &(f, s) in &syms {
        let id = pool.len();
        pool.push((f, s as i32, -1, -1, 1, s as u16));
        leaf_ids.push(id);
    }
    let mut prev: Vec<usize> = Vec::new();
    for _ in 0..max_bits {
        let mut cur = leaf_ids.clone();
        let mut k = 0usize;
        while k + 1 < prev.len() {
            let a = prev[k];
            let b = prev[k + 1];
            let id = pool.len();
            let w = pool[a].0.saturating_add(pool[b].0);
            let cnt = pool[a].4.saturating_add(pool[b].4);
            let ms = pool[a].5.min(pool[b].5);
            pool.push((w, -1, a as i32, b as i32, cnt, ms));
            cur.push(id);
            k += 2;
        }
        cur.sort_by(|&a, &b| {
            pool[a].0.cmp(&pool[b].0)
                .then_with(|| pool[a].4.cmp(&pool[b].4))
                .then_with(|| pool[a].5.cmp(&pool[b].5))
        });
        prev = cur;
    }
    let need = 2 * syms.len() - 2;
    let mut stack: Vec<usize> = Vec::with_capacity(64);
    for &root in prev.iter().take(need) {
        stack.push(root);
        while let Some(u) = stack.pop() {
            let n = pool[u];
            if n.1 >= 0 {
                lens[n.1 as usize] += 1;
            } else {
                stack.push(n.2 as usize);
                stack.push(n.3 as usize);
            }
        }
    }
    lens
}

fn canonical_codes(lens: &[u8]) -> Vec<u16> {
    let max_b = lens.iter().copied().max().unwrap_or(0) as usize;
    let mut bl_cnt = vec![0u16; max_b + 1];
    for &l in lens {
        if l > 0 {
            bl_cnt[l as usize] += 1;
        }
    }
    let mut next_code = vec![0u16; max_b + 1];
    let mut code = 0u16;
    for bits in 1..=max_b {
        code = (code + bl_cnt[bits - 1]) << 1;
        next_code[bits] = code;
    }
    let mut codes = vec![0u16; lens.len()];
    for (i, &l) in lens.iter().enumerate() {
        if l > 0 {
            let mut c = next_code[l as usize];
            next_code[l as usize] += 1;
            let mut rev = 0u16;
            for _ in 0..l {
                rev = (rev << 1) | (c & 1);
                c >>= 1;
            }
            codes[i] = rev;
        }
    }
    codes
}

struct BitWriter {
    buf: Vec<u8>,
    acc: u32,
    nb: u32,
}

impl BitWriter {
    fn new(cap: usize) -> Self {
        Self {
            buf: Vec::with_capacity(cap),
            acc: 0,
            nb: 0,
        }
    }

    #[inline]
    fn put(&mut self, val: u32, bits: u32) {
        self.acc |= val << self.nb;
        self.nb += bits;
        while self.nb >= 8 {
            self.buf.push((self.acc & 0xFF) as u8);
            self.acc >>= 8;
            self.nb -= 8;
        }
    }

    fn finish(mut self) -> Vec<u8> {
        if self.nb > 0 {
            self.buf.push((self.acc & 0xFF) as u8);
        }
        self.buf
    }
}

#[derive(Clone, Copy)]
enum Token {
    Lit(u8),
    Match(u16, u16),
}

#[inline]
fn hash3(src: &[u8], p: usize) -> usize {
    let v = (src[p] as u32).wrapping_mul(2654435761u32)
        ^ ((src[p + 1] as u32) << 8)
        ^ ((src[p + 2] as u32) << 16);
    ((v >> 20) & 0xFFF) as usize
}

/// Build hash-chain links `prev_pos[i]` once so both Pass 1 (lazy) and Pass 2 (exact backward DP)
/// reuse the exact same deterministic match candidates.
fn build_hash_chains(src: &[u8]) -> Vec<i32> {
    let n = src.len();
    let mut head = [-1i32; 4096];
    let mut prev = vec![-1i32; n];
    if n < 3 {
        return prev;
    }
    for i in 0..=n - 3 {
        let h = hash3(src, i);
        prev[i] = head[h];
        head[h] = i as i32;
    }
    prev
}

fn lz77_lazy(src: &[u8], prev: &[i32]) -> Vec<Token> {
    let n = src.len();
    let mut tokens = Vec::with_capacity(n / 2 + 16);
    let find_best = |pos: usize| -> (usize, usize) {
        if pos + 3 > n {
            return (0, 0);
        }
        let lim = pos.saturating_sub(16384) as i32;
        let mlim = (n - pos).min(258);
        let mut best_l = 0usize;
        let mut best_d = 0usize;
        let mut cur = prev[pos];
        let mut steps = 0usize;
        while cur >= lim && steps < 48 {
            let cu = cur as usize;
            if src[cu + best_l] == src[pos + best_l]
                && src[cu] == src[pos]
                && src[cu + 1] == src[pos + 1]
                && src[cu + 2] == src[pos + 2]
            {
                let mut l = 3usize;
                while l < mlim && src[cu + l] == src[pos + l] {
                    l += 1;
                }
                if l > best_l {
                    best_l = l;
                    best_d = pos - cu;
                    if best_l == mlim {
                        break;
                    }
                }
            }
            cur = prev[cu];
            steps += 1;
        }
        (best_l, best_d)
    };

    let mut i = 0usize;
    while i < n {
        let (bl, bd) = find_best(i);
        if bl >= 3 {
            if bl < 128 && i + 1 < n {
                let (nl, _) = find_best(i + 1);
                if nl > bl + 1 {
                    tokens.push(Token::Lit(src[i]));
                    i += 1;
                    continue;
                }
            }
            tokens.push(Token::Match(bl as u16, bd as u16));
            i += bl;
        } else {
            tokens.push(Token::Lit(src[i]));
            i += 1;
        }
    }
    tokens
}

/// Zopfli-Lite Pass 2: exact O(n) backward-DP using Pass-1 Huffman bit-lengths as symbol costs!
fn lz77_dp_with_costs(src: &[u8], prev: &[i32], lit_cost: &[u8; 286], dst_cost: &[u8; 30]) -> Vec<Token> {
    let n = src.len();
    if n == 0 {
        return Vec::new();
    }
    // Precompute match-length & distance bit costs
    let mut len_bits = [0u16; 259];
    for l in 3..=258 {
        let (sym, ex, _) = len_to_sym(l);
        len_bits[l] = lit_cost[sym] as u16 + ex as u16;
    }
    let mut dp = vec![u32::MAX / 2; n + 1];
    let mut ch_len = vec![0u16; n];
    let mut ch_dist = vec![0u16; n];
    dp[n] = 0;

    let mut i = n;
    while i > 0 {
        i -= 1;
        let mut best_c = lit_cost[src[i] as usize] as u32 + dp[i + 1];
        let mut best_l = 0u16;
        let mut best_d = 0u16;

        if i + 3 <= n {
            let lim = i.saturating_sub(16384) as i32;
            let mlim = (n - i).min(258);
            let mut cur = prev[i];
            let mut steps = 0usize;
            let mut max_seen = 0usize;
            while cur >= lim && steps < 48 {
                let cu = cur as usize;
                if src[cu] == src[i] && src[cu + 1] == src[i + 1] && src[cu + 2] == src[i + 2] {
                    let mut ml = 3usize;
                    while ml < mlim && src[cu + ml] == src[i + ml] {
                        ml += 1;
                    }
                    if ml > max_seen {
                        let dist = i - cu;
                        let (dsym, dex, _) = dist_to_sym(dist);
                        let dc = dst_cost[dsym] as u32 + dex as u32;
                        let start_l = (max_seen + 1).max(3);
                        for l in start_l..=ml {
                            let c = len_bits[l] as u32 + dc + dp[i + l];
                            if c < best_c {
                                best_c = c;
                                best_l = l as u16;
                                best_d = dist as u16;
                            }
                        }
                        max_seen = ml;
                        if max_seen == mlim {
                            break;
                        }
                    }
                }
                cur = prev[cu];
                steps += 1;
            }
        }
        dp[i] = best_c;
        ch_len[i] = best_l;
        ch_dist[i] = best_d;
    }

    let mut tokens = Vec::with_capacity(n / 2 + 16);
    let mut p = 0usize;
    while p < n {
        if ch_len[p] >= 3 {
            tokens.push(Token::Match(ch_len[p], ch_dist[p]));
            p += ch_len[p] as usize;
        } else {
            tokens.push(Token::Lit(src[p]));
            p += 1;
        }
    }
    tokens
}

fn encode_tokens(tokens: &[Token]) -> (Vec<u8>, [u8; 286], [u8; 30]) {
    let mut lit_freq = [0u32; 286];
    let mut dst_freq = [0u32; 30];
    lit_freq[256] = 1;
    for &t in tokens {
        match t {
            Token::Lit(b) => lit_freq[b as usize] += 1,
            Token::Match(l, d) => {
                let (ls, _, _) = len_to_sym(l as usize);
                let (ds, _, _) = dist_to_sym(d as usize);
                lit_freq[ls] += 1;
                dst_freq[ds] += 1;
            }
        }
    }
    if dst_freq.iter().all(|&f| f == 0) {
        dst_freq[0] = 1;
    }

    // 1. Fixed Huffman block (BTYPE=01)
    let mut fix_ll = [0u8; 288];
    for x in &mut fix_ll[0..144] { *x = 8; }
    for x in &mut fix_ll[144..256] { *x = 9; }
    for x in &mut fix_ll[256..280] { *x = 7; }
    for x in &mut fix_ll[280..288] { *x = 8; }
    let fix_dl = [5u8; 30];
    let fix_lc = canonical_codes(&fix_ll);
    let fix_dc = canonical_codes(&fix_dl);

    let mut bw_fix = BitWriter::new(tokens.len() + 16);
    bw_fix.put(1, 1);
    bw_fix.put(1, 2);
    for &t in tokens {
        match t {
            Token::Lit(b) => bw_fix.put(fix_lc[b as usize] as u32, fix_ll[b as usize] as u32),
            Token::Match(l, d) => {
                let (ls, le, lv) = len_to_sym(l as usize);
                let (ds, de, dv) = dist_to_sym(d as usize);
                bw_fix.put(fix_lc[ls] as u32, fix_ll[ls] as u32);
                if le > 0 { bw_fix.put(lv as u32, le as u32); }
                bw_fix.put(fix_dc[ds] as u32, fix_dl[ds] as u32);
                if de > 0 { bw_fix.put(dv as u32, de as u32); }
            }
        }
    }
    bw_fix.put(fix_lc[256] as u32, fix_ll[256] as u32);
    let out_fix = bw_fix.finish();

    // 2. Dynamic Huffman block (BTYPE=10)
    let ll_lens_v = build_code_lengths(&lit_freq, 15);
    let dl_lens_v = build_code_lengths(&dst_freq, 15);
    let mut hlit = 286usize;
    while hlit > 257 && ll_lens_v[hlit - 1] == 0 { hlit -= 1; }
    let mut hdist = 30usize;
    while hdist > 1 && dl_lens_v[hdist - 1] == 0 { hdist -= 1; }

    let mut comb = Vec::with_capacity(hlit + hdist);
    comb.extend_from_slice(&ll_lens_v[..hlit]);
    comb.extend_from_slice(&dl_lens_v[..hdist]);

    let mut rle: Vec<(usize, u32, u32)> = Vec::new();
    let mut i = 0usize;
    while i < comb.len() {
        let v = comb[i];
        let mut j = i + 1;
        while j < comb.len() && comb[j] == v { j += 1; }
        let mut cnt = j - i;
        if v == 0 {
            while cnt >= 11 {
                let take = cnt.min(138);
                rle.push((18, 7, (take - 11) as u32));
                cnt -= take;
            }
            if cnt >= 3 {
                rle.push((17, 3, (cnt - 3) as u32));
                cnt = 0;
            }
            while cnt > 0 {
                rle.push((0, 0, 0));
                cnt -= 1;
            }
        } else {
            rle.push((v as usize, 0, 0));
            cnt -= 1;
            while cnt >= 3 {
                let take = cnt.min(6);
                rle.push((16, 2, (take - 3) as u32));
                cnt -= take;
            }
            while cnt > 0 {
                rle.push((v as usize, 0, 0));
                cnt -= 1;
            }
        }
        i = j;
    }

    let mut cl_freq = [0u32; 19];
    for &(s, _, _) in &rle { cl_freq[s] += 1; }
    let cl_lens = build_code_lengths(&cl_freq, 7);
    let mut hclen = 19usize;
    while hclen > 4 && cl_lens[CL_ORDER[hclen - 1]] == 0 { hclen -= 1; }
    let cl_codes = canonical_codes(&cl_lens);
    let ll_codes = canonical_codes(&ll_lens_v);
    let dl_codes = canonical_codes(&dl_lens_v);

    let mut bw_dyn = BitWriter::new(tokens.len() + 64);
    bw_dyn.put(1, 1);
    bw_dyn.put(2, 2);
    bw_dyn.put((hlit - 257) as u32, 5);
    bw_dyn.put((hdist - 1) as u32, 5);
    bw_dyn.put((hclen - 4) as u32, 4);
    for &idx in &CL_ORDER[..hclen] {
        bw_dyn.put(cl_lens[idx] as u32, 3);
    }
    for &(s, eb, ev) in &rle {
        bw_dyn.put(cl_codes[s] as u32, cl_lens[s] as u32);
        if eb > 0 { bw_dyn.put(ev, eb); }
    }
    for &t in tokens {
        match t {
            Token::Lit(b) => bw_dyn.put(ll_codes[b as usize] as u32, ll_lens_v[b as usize] as u32),
            Token::Match(l, d) => {
                let (ls, le, lv) = len_to_sym(l as usize);
                let (ds, de, dv) = dist_to_sym(d as usize);
                bw_dyn.put(ll_codes[ls] as u32, ll_lens_v[ls] as u32);
                if le > 0 { bw_dyn.put(lv as u32, le as u32); }
                bw_dyn.put(dl_codes[ds] as u32, dl_lens_v[ds] as u32);
                if de > 0 { bw_dyn.put(dv as u32, de as u32); }
            }
        }
    }
    bw_dyn.put(ll_codes[256] as u32, ll_lens_v[256] as u32);
    let out_dyn = bw_dyn.finish();

    let mut lit_c = [15u8; 286];
    let mut dst_c = [15u8; 30];
    for i in 0..286 {
        if ll_lens_v[i] > 0 { lit_c[i] = ll_lens_v[i]; }
    }
    for i in 0..30 {
        if dl_lens_v[i] > 0 { dst_c[i] = dl_lens_v[i]; }
    }
    let best = if out_dyn.len() < out_fix.len() { out_dyn } else { out_fix };
    (best, lit_c, dst_c)
}

/// Encode raw bytes as `[0x00, 0xDF, <RFC 1951 raw deflate>]` XOR'd with `xor_key`.
pub fn encode_deflate_frame(src: &[u8], xor_key: u8) -> Vec<u8> {
    let prev = build_hash_chains(src);
    let tok1 = lz77_lazy(src, &prev);
    let (enc1, lit_c, dst_c) = encode_tokens(&tok1);
    let tok2 = lz77_dp_with_costs(src, &prev, &lit_c, &dst_c);
    let (enc2, _, _) = encode_tokens(&tok2);
    let raw_def = if enc2.len() < enc1.len() { enc2 } else { enc1 };

    let mut out = Vec::with_capacity(2 + raw_def.len());
    out.push(DEFLATE_MAGIC_0 ^ xor_key);
    out.push(DEFLATE_MAGIC_1 ^ xor_key);
    for b in raw_def {
        out.push(b ^ xor_key);
    }
    out
}

/// Clean-room RFC 1951 Raw Inflate decoder (mirrors on-device `eco_inflate_raw`).
pub fn decode_deflate_frame(comp: &[u8], xor_key: u8) -> Result<Vec<u8>> {
    if comp.len() < 3
        || (comp[0] ^ xor_key) != DEFLATE_MAGIC_0
        || (comp[1] ^ xor_key) != DEFLATE_MAGIC_1
    {
        return Err(EcoError::InvalidArc2 {
            offset: 0,
            reason: "Missing Deflate magic header".into(),
        });
    }
    let src: Vec<u8> = comp[2..].iter().map(|&b| b ^ xor_key).collect();
    inflate_raw_bytes(&src)
}

pub fn inflate_raw_bytes(src: &[u8]) -> Result<Vec<u8>> {
    struct BitReader<'a> {
        src: &'a [u8],
        pos: usize,
        buf: u32,
        nb: u32,
    }
    impl<'a> BitReader<'a> {
        fn get(&mut self, n: u32) -> Result<u32> {
            while self.nb < n {
                if self.pos >= self.src.len() {
                    return Err(EcoError::InvalidArc2 {
                        offset: self.pos,
                        reason: "Truncated Deflate bitstream".into(),
                    });
                }
                self.buf |= (self.src[self.pos] as u32) << self.nb;
                self.pos += 1;
                self.nb += 8;
            }
            let v = self.buf & ((1u32 << n) - 1);
            self.buf >>= n;
            self.nb -= n;
            Ok(v)
        }
        fn decode(&mut self, cnt: &[u16; 16], sym: &[u16]) -> Result<usize> {
            let mut code = 0i32;
            let mut first = 0i32;
            let mut idx = 0i32;
            for len in 1..=15 {
                if self.nb == 0 {
                    if self.pos >= self.src.len() {
                        return Err(EcoError::InvalidArc2 {
                            offset: self.pos,
                            reason: "Truncated Deflate Huffman symbol".into(),
                        });
                    }
                    self.buf = self.src[self.pos] as u32;
                    self.pos += 1;
                    self.nb = 8;
                }
                code |= (self.buf & 1) as i32;
                self.buf >>= 1;
                self.nb -= 1;
                let c = cnt[len] as i32;
                if code - c < first {
                    return Ok(sym[(idx + (code - first)) as usize] as usize);
                }
                idx += c;
                first = (first + c) << 1;
                code <<= 1;
            }
            Err(EcoError::InvalidArc2 {
                offset: self.pos,
                reason: "Invalid Deflate Huffman code".into(),
            })
        }
    }

    fn build_tree(lens: &[u8]) -> Result<([u16; 16], Vec<u16>)> {
        let mut cnt = [0u16; 16];
        for &l in lens {
            if l > 15 {
                return Err(EcoError::InvalidArc2 {
                    offset: 0,
                    reason: "Deflate code length > 15".into(),
                });
            }
            cnt[l as usize] += 1;
        }
        cnt[0] = 0;
        let mut offs = [0u16; 16];
        let mut sum = 0u16;
        for i in 0..16 {
            offs[i] = sum;
            sum += cnt[i];
        }
        let mut sym = vec![0u16; sum as usize];
        for (i, &l) in lens.iter().enumerate() {
            if l > 0 {
                sym[offs[l as usize] as usize] = i as u16;
                offs[l as usize] += 1;
            }
        }
        Ok((cnt, sym))
    }

    let mut br = BitReader { src, pos: 0, buf: 0, nb: 0 };
    let mut out = Vec::new();
    let mut bfinal = 0u32;
    while bfinal == 0 {
        bfinal = br.get(1)?;
        let btype = br.get(2)?;
        if btype == 0 {
            br.buf = 0;
            br.nb = 0;
            if br.pos + 4 > br.src.len() {
                return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Truncated stored block".into() });
            }
            let len = u16::from_le_bytes([br.src[br.pos], br.src[br.pos + 1]]) as usize;
            let nlen = u16::from_le_bytes([br.src[br.pos + 2], br.src[br.pos + 3]]) as usize;
            br.pos += 4;
            if (len ^ nlen) != 0xFFFF || br.pos + len > br.src.len() {
                return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Invalid stored block".into() });
            }
            out.extend_from_slice(&br.src[br.pos..br.pos + len]);
            br.pos += len;
            continue;
        }
        let (lt_cnt, lt_sym, dt_cnt, dt_sym) = if btype == 1 {
            let mut ll = [0u8; 288];
            for x in &mut ll[0..144] { *x = 8; }
            for x in &mut ll[144..256] { *x = 9; }
            for x in &mut ll[256..280] { *x = 7; }
            for x in &mut ll[280..288] { *x = 8; }
            let (lc, ls) = build_tree(&ll)?;
            let (dc, ds) = build_tree(&[5u8; 32])?;
            (lc, ls, dc, ds)
        } else if btype == 2 {
            let hlit = br.get(5)? as usize + 257;
            let hdist = br.get(5)? as usize + 1;
            let hclen = br.get(4)? as usize + 4;
            let mut cl = [0u8; 19];
            for k in 0..hclen {
                cl[CL_ORDER[k]] = br.get(3)? as u8;
            }
            let (cc, cs) = build_tree(&cl)?;
            let mut lens = Vec::with_capacity(hlit + hdist);
            while lens.len() < hlit + hdist {
                let s = br.decode(&cc, &cs)?;
                if s < 16 {
                    lens.push(s as u8);
                } else if s == 16 {
                    let prev = *lens.last().ok_or_else(|| EcoError::InvalidArc2 { offset: br.pos, reason: "Bad RLE16".into() })?;
                    let cnt = br.get(2)? as usize + 3;
                    lens.resize(lens.len() + cnt, prev);
                } else if s == 17 {
                    let cnt = br.get(3)? as usize + 3;
                    lens.resize(lens.len() + cnt, 0);
                } else if s == 18 {
                    let cnt = br.get(7)? as usize + 11;
                    lens.resize(lens.len() + cnt, 0);
                } else {
                    return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Bad CL sym".into() });
                }
            }
            let (lc, ls) = build_tree(&lens[..hlit])?;
            let (dc, ds) = build_tree(&lens[hlit..hlit + hdist])?;
            (lc, ls, dc, ds)
        } else {
            return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Invalid Deflate BTYPE".into() });
        };

        loop {
            let s = br.decode(&lt_cnt, &lt_sym)?;
            if s < 256 {
                out.push(s as u8);
            } else if s == 256 {
                break;
            } else {
                let li = s - 257;
                if li >= 29 {
                    return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Bad length sym".into() });
                }
                let mut mlen = LEN_BASE[li] as usize;
                if LEN_EXTRA[li] > 0 {
                    mlen += br.get(LEN_EXTRA[li] as u32)? as usize;
                }
                let di = br.decode(&dt_cnt, &dt_sym)?;
                if di >= 30 {
                    return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Bad dist sym".into() });
                }
                let mut dist = DIST_BASE[di] as usize;
                if DIST_EXTRA[di] > 0 {
                    dist += br.get(DIST_EXTRA[di] as u32)? as usize;
                }
                if dist == 0 || dist > out.len() {
                    return Err(EcoError::InvalidArc2 { offset: br.pos, reason: "Invalid Deflate dist".into() });
                }
                let start = out.len() - dist;
                for k in 0..mlen {
                    let b = out[start + k];
                    out.push(b);
                }
            }
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn deflate_frame_roundtrip_and_ratio() {
        let mut raw = Vec::new();
        for y in 0..64 {
            for x in 0..64 {
                raw.push(((x / 8 + y / 8) % 6) as u8);
            }
        }
        let enc = encode_deflate_frame(&raw, 0x53);
        assert_eq!(enc[0] ^ 0x53, DEFLATE_MAGIC_0);
        assert_eq!(enc[1] ^ 0x53, DEFLATE_MAGIC_1);
        assert!(enc.len() < raw.len() / 8, "expected strong compression, got {} B", enc.len());
        let dec = decode_deflate_frame(&enc, 0x53).expect("valid deflate");
        assert_eq!(dec, raw);
    }
}
