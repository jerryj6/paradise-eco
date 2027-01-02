//! Validate the flash offsets that the on-device readers dereference directly.
fn word(b: &[u8], p: usize) -> usize {
    u16::from_le_bytes(b[p..p + 2].try_into().unwrap()) as usize
}
fn offset(b: &[u8], p: usize) -> usize {
    u32::from_le_bytes(b[p..p + 4].try_into().unwrap()) as usize
}
fn fits(b: &[u8], p: usize, n: usize) -> bool {
    p % 4 == 0 && p <= b.len() && n <= b.len() - p
}

pub fn deck(b: &[u8]) -> bool {
    if b.len() < 20 || b.len() > 0x1000000 || !b.starts_with(b"TAD1") {
        return false;
    }
    let (count, cards, decks, table, strings) = (
        word(b, 4),
        word(b, 6),
        offset(b, 8),
        offset(b, 12),
        offset(b, 16),
    );
    if !(1..=8).contains(&count)
        || !(1..=128).contains(&cards)
        || !fits(b, decks, 16 * count)
        || !fits(b, table, 12 * cards)
        || strings >= b.len()
    {
        return false;
    }
    for i in 0..count {
        let p = decks + i * 16;
        if !b[p..p + 12].contains(&0)
            || word(b, p + 14) == 0
            || word(b, p + 12) + word(b, p + 14) > cards
        {
            return false;
        }
    }
    for i in 0..cards {
        let p = table + i * 12;
        if word(b, p + 8) >= count {
            return false;
        }
        for at in [p, p + 4] {
            let start = offset(b, at);
            if start >= b.len() - strings || !b[strings + start..].iter().take(101).any(|&x| x == 0)
            {
                return false;
            }
        }
    }
    true
}

pub fn media(b: &[u8]) -> bool {
    if b.len() < 12 || b.len() > 0x1000000 || !b.starts_with(b"PMV1") {
        return false;
    }
    let (count, clips) = (word(b, 4), offset(b, 8));
    if !(1..=8).contains(&count) || !fits(b, clips, 24 * count) {
        return false;
    }
    let mut end = clips + 24 * count;
    for i in 0..count {
        let p = clips + 24 * i;
        let (mode, frames, table) = (b[p + 13] as usize, word(b, p + 14), offset(b, p + 20));
        if !b[p..p + 12].contains(&0)
            || b[p + 12] == 0
            || mode > 1
            || frames == 0
            || table < end
            || !fits(b, table, frames * 4)
            || (mode == 0 && !fits(b, offset(b, p + 16), 512))
        {
            return false;
        }
        end = table + frames * 4;
        for f in 0..frames {
            let mut pos = offset(b, table + 4 * f);
            if pos < end {
                return false;
            }
            let mut pixels = 0;
            while pixels < 16384 {
                let Some(&op) = b.get(pos) else {
                    return false;
                };
                pos += 1;
                let run = if op < 128 {
                    op as usize + 1
                } else {
                    (op as usize & 63) + 1
                };
                pixels += run;
                if op >= 128 {
                    pos += (mode + 1) * if op < 192 { 1 } else { run };
                }
            }
            if pixels != 16384 || pos > b.len() {
                return false;
            }
            end = pos;
        }
    }
    true
}
