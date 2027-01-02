//! Compile supported PICO-8 text and PNG cartridges to fixed-point bytecode.
//!
//! Parses official Lexaloffle `.p8.png` (2-LSB RGBA steganography with raw, legacy `:c:\0`,
//! and modern `\0pxa` code decompression) and `.p8` text cartridges, then compiles their
//! Lua source into compact `P8CT` bytecode and packs up to 16 cartridges into a read-only
//! `P8BK` multi-cart XIP Flash bank (`0` bytes of SRAM for assets/code).

use std::collections::HashMap;

use crate::deflate::inflate_raw_bytes;
use crate::{EcoError, Result};

pub const P8_BANK_MAGIC: &[u8; 4] = b"P8BK";
pub const P8_CART_MAGIC: &[u8; 4] = b"P8CT";
pub const P8_MAX_CARTS: usize = 16;

// ---- Bytecode Opcodes (1-to-1 shared with firmware/eco_pico8.h and web/p8-compiler.js) ----
pub const OP_NOP: u8 = 0x00;
pub const OP_NIL: u8 = 0x01;
pub const OP_TRUE: u8 = 0x02;
pub const OP_FALSE: u8 = 0x03;
pub const OP_NUM: u8 = 0x04;       // u16 const_num_idx
pub const OP_STR: u8 = 0x05;       // u16 const_str_idx
pub const OP_FUNC: u8 = 0x06;      // u16 func_idx
pub const OP_CLOSURE: u8 = 0x07;   // u16 func_idx, u8 n_up, [u8 is_local, u8 idx]*n_up
pub const OP_BUILTIN: u8 = 0x08;   // u8 builtin_id
pub const OP_POP: u8 = 0x09;
pub const OP_DUP: u8 = 0x0A;
pub const OP_SWAP: u8 = 0x0B;

pub const OP_GETL: u8 = 0x10;      // u8 local_slot
pub const OP_SETL: u8 = 0x11;      // u8 local_slot
pub const OP_GETG: u8 = 0x12;      // u8 global_slot
pub const OP_SETG: u8 = 0x13;      // u8 global_slot
pub const OP_GETU: u8 = 0x14;      // u8 upval_slot
pub const OP_SETU: u8 = 0x15;      // u8 upval_slot

pub const OP_NEWTBL: u8 = 0x18;
pub const OP_GETT: u8 = 0x19;      // pop key, pop tbl -> push tbl[key]
pub const OP_SETT: u8 = 0x1A;      // pop val, pop key, pop tbl -> tbl[key] = val
pub const OP_TAPPEND: u8 = 0x1B;   // pop val, peek tbl -> add(tbl, val)
pub const OP_TSETKEEP: u8 = 0x1C;  // pop val, pop key, peek tbl -> tbl[key] = val

pub const OP_ADD: u8 = 0x20;
pub const OP_SUB: u8 = 0x21;
pub const OP_MUL: u8 = 0x22;
pub const OP_DIV: u8 = 0x23;
pub const OP_IDIV: u8 = 0x24;
pub const OP_MOD: u8 = 0x25;
pub const OP_POW: u8 = 0x26;
pub const OP_NEG: u8 = 0x27;
pub const OP_NOT: u8 = 0x28;
pub const OP_LEN: u8 = 0x29;
pub const OP_CONCAT: u8 = 0x2A;
pub const OP_EQ: u8 = 0x2B;
pub const OP_NEQ: u8 = 0x2C;
pub const OP_LT: u8 = 0x2D;
pub const OP_LE: u8 = 0x2E;
pub const OP_GT: u8 = 0x2F;
pub const OP_GE: u8 = 0x30;
pub const OP_BAND: u8 = 0x31;
pub const OP_BOR: u8 = 0x32;
pub const OP_BXOR: u8 = 0x33;
pub const OP_BNOT: u8 = 0x34;
pub const OP_SHL: u8 = 0x35;
pub const OP_SHR: u8 = 0x36;

pub const OP_JMP: u8 = 0x40;       // i16 rel
pub const OP_JMPF: u8 = 0x41;      // i16 rel (pop; jump if falsy)
pub const OP_JMPT: u8 = 0x42;      // i16 rel (pop; jump if truthy)
pub const OP_AND: u8 = 0x43;       // i16 rel (peek; if falsy jump else pop)
pub const OP_OR: u8 = 0x44;        // i16 rel (peek; if truthy jump else pop)
pub const OP_CALL: u8 = 0x48;      // u8 argc, u8 want_res (0 or 1)
pub const OP_RET: u8 = 0x49;       // u8 has_val (0 or 1)
pub const OP_FORPREP: u8 = 0x4A;   // u8 slot, i16 rel_end
pub const OP_FORLOOP: u8 = 0x4B;   // u8 slot, i16 rel_body
pub const OP_ALLPREP: u8 = 0x4C;   // u8 slot, i16 rel_end
pub const OP_ALLLOOP: u8 = 0x4D;   // u8 slot, i16 rel_body
pub const OP_PAIRS_PREP: u8 = 0x4E;// u8 slot, i16 rel_end (pairs/ipairs)
pub const OP_PAIRS_LOOP: u8 = 0x4F;// u8 slot, i16 rel_body

// ---- PICO-8 Builtin API Table (exact IDs shared with eco_pico8.h) ----
pub fn builtin_id(name: &str) -> Option<u8> {
    Some(match name {
        "cls" => 0,
        "pset" => 1,
        "pget" => 2,
        "line" => 3,
        "rect" => 4,
        "rectfill" => 5,
        "circ" => 6,
        "circfill" => 7,
        "oval" => 8,
        "ovalfill" => 9,
        "spr" => 10,
        "sspr" => 11,
        "map" => 12,
        "mget" => 13,
        "mset" => 14,
        "fget" => 15,
        "fset" => 16,
        "sget" => 17,
        "sset" => 18,
        "print" => 19,
        "cursor" => 20,
        "color" => 21,
        "camera" => 22,
        "clip" => 23,
        "pal" => 24,
        "palt" => 25,
        "fillp" => 26,
        "flip" => 27,
        "btn" => 28,
        "btnp" => 29,
        "sfx" => 30,
        "music" => 31,
        "flr" => 32,
        "ceil" => 33,
        "abs" => 34,
        "sgn" => 35,
        "min" => 36,
        "max" => 37,
        "mid" => 38,
        "rnd" => 39,
        "srand" => 40,
        "sin" => 41,
        "cos" => 42,
        "atan2" => 43,
        "sqrt" => 44,
        "band" => 45,
        "bor" => 46,
        "bxor" => 47,
        "bnot" => 48,
        "shl" => 49,
        "shr" => 50,
        "lshr" => 51,
        "add" => 52,
        "del" => 53,
        "deli" => 54,
        "count" => 55,
        "foreach" => 56,
        "sub" => 57,
        "tostr" => 58,
        "tonum" => 59,
        "chr" => 60,
        "ord" => 61,
        "time" | "t" => 62,
        "stat" => 63,
        "peek" => 64,
        "poke" => 65,
        "memcpy" => 66,
        "memset" => 67,
        "dget" => 68,
        "dset" => 69,
        "cartdata" => 70,
        "printh" => 71,
        "type" => 72,
        "assert" => 73,
        "menuitem" => 74,
        "extcmd" => 75,
        "reload" => 76,
        "cstore" => 77,
        _ => return None,
    })
}

/// Decoded raw PICO-8 cartridge sections.
#[derive(Debug, Clone)]
pub struct ParsedP8Cart {
    pub title: String,
    pub gfx: [u8; 8192],
    pub map: [u8; 8192],
    pub gff: [u8; 256],
    pub lua_src: String,
}

/// Compiled cartridge ready to pack into a `P8BK` bank.
#[derive(Debug, Clone)]
pub struct CompiledP8Cart {
    pub title: String,
    pub bytes: Vec<u8>,
    pub func_count: usize,
    pub code_len: usize,
    pub const_nums: usize,
    pub const_strs: usize,
    pub uses_audio: bool,
}

// ============================================================================
// 1. ZERO-DEPENDENCY PNG + .p8.png STEGANOGRAPHY + .p8 TEXT DECODER
// ============================================================================

fn paeth(a: u8, b: u8, c: u8) -> u8 {
    let p = a as i32 + b as i32 - c as i32;
    let pa = (p - a as i32).abs();
    let pb = (p - b as i32).abs();
    let pc = (p - c as i32).abs();
    if pa <= pb && pa <= pc {
        a
    } else if pb <= pc {
        b
    } else {
        c
    }
}

/// Minimal clean-room 8-bit RGBA PNG decoder for official 160x205 `.p8.png` cartridges.
fn decode_png_rgba(png: &[u8]) -> Result<(u32, u32, Vec<u8>)> {
    if png.len() < 33 || &png[..8] != b"\x89PNG\r\n\x1a\n" {
        return Err(EcoError::Pico8("Not a valid PNG file".into()));
    }
    let mut pos = 8usize;
    let mut width = 0u32;
    let mut height = 0u32;
    let mut color_type = 0u8;
    let mut bit_depth = 0u8;
    let mut idat = Vec::new();

    while pos + 12 <= png.len() {
        let len = u32::from_be_bytes(png[pos..pos + 4].try_into().unwrap()) as usize;
        let ctype = &png[pos + 4..pos + 8];
        let data_start = pos + 8;
        let data_end = data_start + len;
        if data_end + 4 > png.len() {
            break;
        }
        let chunk = &png[data_start..data_end];
        if ctype == b"IHDR" && chunk.len() >= 13 {
            width = u32::from_be_bytes(chunk[0..4].try_into().unwrap());
            height = u32::from_be_bytes(chunk[4..8].try_into().unwrap());
            bit_depth = chunk[8];
            color_type = chunk[9];
        } else if ctype == b"IDAT" {
            idat.extend_from_slice(chunk);
        } else if ctype == b"IEND" {
            break;
        }
        pos = data_end + 4;
    }

    if width == 0 || height == 0 || bit_depth != 8 || (color_type != 6 && color_type != 2) {
        return Err(EcoError::Pico8(format!(
            "Unsupported .p8.png format ({width}x{height} bpp={bit_depth} ct={color_type})"
        )));
    }
    if idat.len() < 6 {
        return Err(EcoError::Pico8("Missing IDAT in .p8.png".into()));
    }
    // Strip 2-byte zlib header (+ optional 4-byte FDICT) and 4-byte Adler-32 trailer
    let flg = idat[1];
    let zstart = if (flg & 0x20) != 0 { 6 } else { 2 };
    let zend = idat.len().saturating_sub(4);
    let bpp = if color_type == 6 { 4usize } else { 3usize };
    let stride = width as usize * bpp;
    let expected = (stride + 1) * height as usize;
    let raw = inflate_raw_bytes(&idat[zstart..zend])?;
    if raw.len() < expected {
        return Err(EcoError::Pico8("Truncated .p8.png scanlines".into()));
    }

    let mut rgba = vec![0u8; width as usize * height as usize * 4];
    let mut prev = vec![0u8; stride];
    let mut cur = vec![0u8; stride];

    for y in 0..height as usize {
        let row = &raw[y * (stride + 1)..(y + 1) * (stride + 1)];
        let filt = row[0];
        let src = &row[1..];
        for i in 0..stride {
            let a = if i >= bpp { cur[i - bpp] } else { 0 };
            let b = prev[i];
            let c = if i >= bpp { prev[i - bpp] } else { 0 };
            cur[i] = match filt {
                0 => src[i],
                1 => src[i].wrapping_add(a),
                2 => src[i].wrapping_add(b),
                3 => src[i].wrapping_add(((a as u16 + b as u16) >> 1) as u8),
                4 => src[i].wrapping_add(paeth(a, b, c)),
                _ => return Err(EcoError::Pico8(format!("Invalid PNG filter {filt}"))),
            };
        }
        for x in 0..width as usize {
            let di = (y * width as usize + x) * 4;
            if bpp == 4 {
                rgba[di..di + 4].copy_from_slice(&cur[x * 4..x * 4 + 4]);
            } else {
                rgba[di] = cur[x * 3];
                rgba[di + 1] = cur[x * 3 + 1];
                rgba[di + 2] = cur[x * 3 + 2];
                rgba[di + 3] = 255;
            }
        }
        prev.copy_from_slice(&cur);
    }

    Ok((width, height, rgba))
}

fn decompress_p8_code_legacy(buf: &[u8]) -> Result<String> {
    if buf.len() < 8 {
        return Err(EcoError::Pico8("Truncated :c:\\0 code header".into()));
    }
    let out_len = ((buf[4] as usize) << 8) | (buf[5] as usize);
    const LUT: &[u8] = b"\n 0123456789abcdefghijklmnopqrstuvwxyz!#%(){}[]<>+=/*:;.,~_";
    let mut out = Vec::with_capacity(out_len);
    let mut i = 8usize;
    while out.len() < out_len && i < buf.len() {
        let b = buf[i];
        i += 1;
        if b == 0 {
            if i >= buf.len() {
                break;
            }
            out.push(buf[i]);
            i += 1;
        } else if b <= 0x3B {
            out.push(LUT[(b - 1) as usize]);
        } else {
            if i >= buf.len() {
                break;
            }
            let b2 = buf[i];
            i += 1;
            let off = ((b - 0x3C) as usize) * 16 + ((b2 & 0x0F) as usize);
            let len = ((b2 >> 4) as usize) + 2;
            if off == 0 || off > out.len() {
                return Err(EcoError::Pico8("Invalid :c:\\0 back-reference".into()));
            }
            for _ in 0..len {
                let c = out[out.len() - off];
                out.push(c);
                if out.len() >= out_len {
                    break;
                }
            }
        }
    }
    Ok(out.iter().map(|&b| b as char).collect())
}

fn decompress_p8_code_pxa(buf: &[u8]) -> Result<String> {
    if buf.len() < 8 {
        return Err(EcoError::Pico8("Truncated \\0pxa header".into()));
    }
    let out_len = ((buf[4] as usize) << 8) | (buf[5] as usize);
    let mut mtf: [u8; 256] = core::array::from_fn(|i| i as u8);
    let mut bit_pos = 8usize * 8;
    let get_bit = |bp: &mut usize| -> u32 {
        let idx = *bp >> 3;
        let bit = *bp & 7;
        *bp += 1;
        if idx < buf.len() {
            ((buf[idx] >> bit) & 1) as u32
        } else {
            0
        }
    };
    let get_bits = |bp: &mut usize, n: usize| -> u32 {
        let mut v = 0u32;
        for k in 0..n {
            v |= get_bit(bp) << k;
        }
        v
    };

    let mut out = Vec::with_capacity(out_len);
    while out.len() < out_len && (bit_pos >> 3) < buf.len() {
        let hdr = get_bit(&mut bit_pos);
        if hdr == 1 {
            // Move-to-front literal
            let mut unary = 0usize;
            while get_bit(&mut bit_pos) == 1 && unary < 8 {
                unary += 1;
            }
            let bits = 4 + unary;
            let idx = (get_bits(&mut bit_pos, bits) as usize) + ((1usize << bits) - 16);
            if idx >= 256 {
                break;
            }
            let ch = mtf[idx];
            for j in (1..=idx).rev() {
                mtf[j] = mtf[j - 1];
            }
            mtf[0] = ch;
            out.push(ch);
        } else {
            // LZ match or raw literal block
            let off_bits = if get_bit(&mut bit_pos) == 1 {
                if get_bit(&mut bit_pos) == 1 { 5 } else { 10 }
            } else {
                15
            };
            let off = get_bits(&mut bit_pos, off_bits) as usize + 1;
            if off_bits == 10 && off == 1 {
                // Uncompressed raw bytes until NUL
                loop {
                    let b = get_bits(&mut bit_pos, 8) as u8;
                    if b == 0 {
                        break;
                    }
                    out.push(b);
                    if out.len() >= out_len {
                        break;
                    }
                }
            } else {
                let mut len = 3usize;
                loop {
                    let p = get_bits(&mut bit_pos, 3) as usize;
                    len += p;
                    if p != 7 {
                        break;
                    }
                }
                if off > out.len() {
                    return Err(EcoError::Pico8("Invalid \\0pxa back-reference".into()));
                }
                for _ in 0..len {
                    let c = out[out.len() - off];
                    out.push(c);
                    if out.len() >= out_len {
                        break;
                    }
                }
            }
        }
    }
    Ok(out.iter().map(|&b| b as char).collect())
}

fn infer_title(default_name: &str, lua_src: &str) -> String {
    let mut t = default_name
        .rsplit(['/', '\\'])
        .next()
        .unwrap_or("CART")
        .trim_end_matches(".png")
        .trim_end_matches(".p8")
        .to_ascii_uppercase();
    if t.is_empty() || t == "CART" {
        if let Some(first) = lua_src.lines().next() {
            let cleaned: String = first
                .trim_start_matches('-')
                .trim()
                .chars()
                .filter(|c| c.is_ascii_alphanumeric() || *c == ' ' || *c == '-' || *c == '_')
                .collect();
            if !cleaned.trim().is_empty() {
                t = cleaned.trim().to_ascii_uppercase();
            }
        }
    }
    t.chars().take(15).collect()
}

/// Parse either a `.p8.png` binary cartridge or a `.p8` plain-text cartridge.
pub fn parse_p8_cart(raw: &[u8], filename_hint: &str) -> Result<ParsedP8Cart> {
    if raw.len() >= 8 && &raw[..8] == b"\x89PNG\r\n\x1a\n" {
        let (w, h, rgba) = decode_png_rgba(raw)?;
        if (w as usize) * (h as usize) < 32800 {
            return Err(EcoError::Pico8(format!(
                ".p8.png image too small ({w}x{h}; expected 160x205)"
            )));
        }
        let mut rom = [0u8; 32800];
        for i in 0..32800 {
            let r = rgba[i * 4];
            let g = rgba[i * 4 + 1];
            let b = rgba[i * 4 + 2];
            let a = rgba[i * 4 + 3];
            rom[i] = ((a & 3) << 6) | ((r & 3) << 4) | ((g & 3) << 2) | (b & 3);
        }
        let mut gfx = [0u8; 8192];
        gfx.copy_from_slice(&rom[0x0000..0x2000]);
        let mut map = [0u8; 8192];
        // Upper 32 rows of map = 0x2000..0x2FFF, lower 32 rows shared with gfx 0x1000..0x1FFF
        map[0x0000..0x1000].copy_from_slice(&rom[0x2000..0x3000]);
        map[0x1000..0x2000].copy_from_slice(&rom[0x1000..0x2000]);
        let mut gff = [0u8; 256];
        gff.copy_from_slice(&rom[0x3000..0x3100]);

        let code_slice = &rom[0x4300..0x8000];
        let lua_src = if code_slice.starts_with(b":c:\x00") {
            decompress_p8_code_legacy(code_slice)?
        } else if code_slice.starts_with(b"\x00pxa") {
            decompress_p8_code_pxa(code_slice)?
        } else {
            let end = code_slice.iter().position(|&b| b == 0).unwrap_or(code_slice.len());
            code_slice[..end].iter().map(|&b| b as char).collect()
        };
        let title = infer_title(filename_hint, &lua_src);
        return Ok(ParsedP8Cart {
            title,
            gfx,
            map,
            gff,
            lua_src,
        });
    }

    // Plain-text `.p8` file
    let text = String::from_utf8_lossy(raw);
    let mut section = "";
    let mut lua_src = String::new();
    let mut gfx = [0u8; 8192];
    let mut map = [0u8; 8192];
    let mut gff = [0u8; 256];
    let mut gfx_row = 0usize;
    let mut map_row = 0usize;
    let mut gff_pos = 0usize;

    for line in text.lines() {
        let trimmed = line.trim();
        if trimmed.starts_with("__") && trimmed.ends_with("__") {
            section = trimmed;
            continue;
        }
        match section {
            "__lua__" => {
                lua_src.push_str(line);
                lua_src.push('\n');
            }
            "__gfx__" => {
                if gfx_row < 128 && trimmed.len() >= 128 {
                    let b = trimmed.as_bytes();
                    for x in 0..64 {
                        let lo = hex_nib(b[x * 2]);
                        let hi = hex_nib(b[x * 2 + 1]);
                        gfx[gfx_row * 64 + x] = (hi << 4) | lo;
                    }
                    gfx_row += 1;
                }
            }
            "__map__" => {
                if map_row < 32 && trimmed.len() >= 256 {
                    let b = trimmed.as_bytes();
                    for x in 0..128 {
                        map[map_row * 128 + x] = (hex_nib(b[x * 2]) << 4) | hex_nib(b[x * 2 + 1]);
                    }
                    map_row += 1;
                }
            }
            "__gff__" => {
                let b = trimmed.as_bytes();
                let mut i = 0;
                while i + 1 < b.len() && gff_pos < 256 {
                    gff[gff_pos] = (hex_nib(b[i]) << 4) | hex_nib(b[i + 1]);
                    gff_pos += 1;
                    i += 2;
                }
            }
            _ => {}
        }
    }
    // Lower 32 rows of map share second half of gfx (0x1000..0x1FFF) in PICO-8
    map[0x1000..0x2000].copy_from_slice(&gfx[0x1000..0x2000]);

    let title = infer_title(filename_hint, &lua_src);
    Ok(ParsedP8Cart {
        title,
        gfx,
        map,
        gff,
        lua_src,
    })
}

fn hex_nib(b: u8) -> u8 {
    match b {
        b'0'..=b'9' => b - b'0',
        b'a'..=b'f' => b - b'a' + 10,
        b'A'..=b'F' => b - b'A' + 10,
        _ => 0,
    }
}

// ============================================================================
// 2. PICO-8 LUA LEXER + RECURSIVE-DESCENT COMPILER -> P8CT BYTECODE
// ============================================================================

#[derive(Debug, Clone, PartialEq)]
enum TokKind {
    Eof,
    Ident(String),
    Num(i32), // exact PICO-8 16.16 fixed-point
    Str(String),
    // Keywords
    And, Break, Do, Else, ElseIf, End, False, For, Function, If, In, Local,
    Nil, Not, Or, Repeat, Return, Then, True, Until, While,
    // Operators & punctuation
    Plus, Minus, Star, Slash, Backslash, Percent, Caret, Hash, Tilde,
    Amp, Pipe, Shl, Shr,
    EqEq, Neq, Lt, Le, Gt, Ge, Assign,
    PlusEq, MinusEq, StarEq, SlashEq, PercentEq, ConcatEq,
    LParen, RParen, LBrace, RBrace, LBrack, RBrack,
    Semi, Colon, Comma, Dot, DotDot, Question,
}

#[derive(Debug, Clone)]
struct Tok {
    kind: TokKind,
    line: usize,
}

fn float_to_fix16(f: f64) -> i32 {
    let scaled = (f * 65536.0).round();
    (scaled as i64) as i32
}

fn lex_p8_lua(src: &str) -> Result<Vec<Tok>> {
    let b = src.as_bytes();
    let n = b.len();
    let mut i = 0usize;
    let mut line = 1usize;
    let mut out = Vec::new();

    while i < n {
        let c = b[i];
        if c == b' ' || c == b'\t' || c == b'\r' {
            i += 1;
            continue;
        }
        if c == b'\n' {
            line += 1;
            i += 1;
            continue;
        }
        // Comments: -- or // (PICO-8 allows //)
        if (c == b'-' && i + 1 < n && b[i + 1] == b'-')
            || (c == b'/' && i + 1 < n && b[i + 1] == b'/')
        {
            if c == b'-' && i + 3 < n && b[i + 2] == b'[' && b[i + 3] == b'[' {
                i += 4;
                while i + 1 < n && !(b[i] == b']' && b[i + 1] == b']') {
                    if b[i] == b'\n' { line += 1; }
                    i += 1;
                }
                i = (i + 2).min(n);
            } else {
                while i < n && b[i] != b'\n' {
                    i += 1;
                }
            }
            continue;
        }
        // Strings
        if c == b'"' || c == b'\'' {
            let q = c;
            i += 1;
            let mut s = String::new();
            while i < n && b[i] != q {
                if b[i] == b'\\' && i + 1 < n {
                    i += 1;
                    match b[i] {
                        b'n' => s.push('\n'),
                        b't' => s.push('\t'),
                        b'r' => s.push('\r'),
                        b'\\' => s.push('\\'),
                        b'"' => s.push('"'),
                        b'\'' => s.push('\''),
                        other => s.push(other as char),
                    }
                    i += 1;
                } else {
                    if b[i] == b'\n' { line += 1; }
                    s.push(b[i] as char);
                    i += 1;
                }
            }
            if i < n { i += 1; }
            out.push(Tok { kind: TokKind::Str(s), line });
            continue;
        }
        // Numbers (decimal, 0x hex including 0x1a.8, 0b binary, leading dot .5)
        if c.is_ascii_digit() || (c == b'.' && i + 1 < n && b[i + 1].is_ascii_digit()) {
            let start = i;
            if c == b'0' && i + 1 < n && (b[i + 1] == b'x' || b[i + 1] == b'X') {
                i += 2;
                let mut int_part: u32 = 0;
                while i < n && b[i].is_ascii_hexdigit() {
                    int_part = (int_part << 4) | (hex_nib(b[i]) as u32);
                    i += 1;
                }
                let mut frac_part: u32 = 0;
                if i < n && b[i] == b'.' {
                    i += 1;
                    let mut shift = 12i32;
                    while i < n && b[i].is_ascii_hexdigit() {
                        if shift >= 0 {
                            frac_part |= (hex_nib(b[i]) as u32) << (shift as u32);
                        }
                        shift -= 4;
                        i += 1;
                    }
                }
                let val = ((int_part << 16) | frac_part) as i32;
                out.push(Tok { kind: TokKind::Num(val), line });
            } else if c == b'0' && i + 1 < n && (b[i + 1] == b'b' || b[i + 1] == b'B') {
                i += 2;
                let mut int_part: u32 = 0;
                while i < n && (b[i] == b'0' || b[i] == b'1') {
                    int_part = (int_part << 1) | ((b[i] - b'0') as u32);
                    i += 1;
                }
                out.push(Tok { kind: TokKind::Num((int_part << 16) as i32), line });
            } else {
                let mut saw_dot = false;
                while i < n && (b[i].is_ascii_digit() || (b[i] == b'.' && !saw_dot && !(i + 1 < n && b[i + 1] == b'.'))) {
                    if b[i] == b'.' { saw_dot = true; }
                    i += 1;
                }
                let s = std::str::from_utf8(&b[start..i]).unwrap_or("0");
                let f: f64 = s.parse().unwrap_or(0.0);
                out.push(Tok { kind: TokKind::Num(float_to_fix16(f)), line });
            }
            continue;
        }
        // Identifiers & keywords
        if c.is_ascii_alphabetic() || c == b'_' {
            let start = i;
            while i < n && (b[i].is_ascii_alphanumeric() || b[i] == b'_') {
                i += 1;
            }
            let s = std::str::from_utf8(&b[start..i]).unwrap_or("");
            let kind = match s {
                "and" => TokKind::And,
                "break" => TokKind::Break,
                "do" => TokKind::Do,
                "else" => TokKind::Else,
                "elseif" => TokKind::ElseIf,
                "end" => TokKind::End,
                "false" => TokKind::False,
                "for" => TokKind::For,
                "function" => TokKind::Function,
                "if" => TokKind::If,
                "in" => TokKind::In,
                "local" => TokKind::Local,
                "nil" => TokKind::Nil,
                "not" => TokKind::Not,
                "or" => TokKind::Or,
                "repeat" => TokKind::Repeat,
                "return" => TokKind::Return,
                "then" => TokKind::Then,
                "true" => TokKind::True,
                "until" => TokKind::Until,
                "while" => TokKind::While,
                _ => TokKind::Ident(s.to_string()),
            };
            out.push(Tok { kind, line });
            continue;
        }
        // Multi-char operators
        let next = if i + 1 < n { b[i + 1] } else { 0 };
        let next2 = if i + 2 < n { b[i + 2] } else { 0 };
        if c == b'.' && next == b'.' && next2 == b'=' {
            out.push(Tok { kind: TokKind::ConcatEq, line });
            i += 3;
            continue;
        }
        let two = match (c, next) {
            (b'=', b'=') => Some(TokKind::EqEq),
            (b'~', b'=') | (b'!', b'=') => Some(TokKind::Neq),
            (b'<', b'=') => Some(TokKind::Le),
            (b'>', b'=') => Some(TokKind::Ge),
            (b'<', b'<') => Some(TokKind::Shl),
            (b'>', b'>') => Some(TokKind::Shr),
            (b'+', b'=') => Some(TokKind::PlusEq),
            (b'-', b'=') => Some(TokKind::MinusEq),
            (b'*', b'=') => Some(TokKind::StarEq),
            (b'/', b'=') => Some(TokKind::SlashEq),
            (b'%', b'=') => Some(TokKind::PercentEq),
            (b'.', b'.') => Some(TokKind::DotDot),
            _ => None,
        };
        if let Some(tk) = two {
            out.push(Tok { kind: tk, line });
            i += 2;
            continue;
        }
        let one = match c {
            b'+' => TokKind::Plus,
            b'-' => TokKind::Minus,
            b'*' => TokKind::Star,
            b'/' => TokKind::Slash,
            b'\\' => TokKind::Backslash,
            b'%' => TokKind::Percent,
            b'^' => TokKind::Caret,
            b'#' => TokKind::Hash,
            b'~' => TokKind::Tilde,
            b'&' => TokKind::Amp,
            b'|' => TokKind::Pipe,
            b'<' => TokKind::Lt,
            b'>' => TokKind::Gt,
            b'=' => TokKind::Assign,
            b'(' => TokKind::LParen,
            b')' => TokKind::RParen,
            b'{' => TokKind::LBrace,
            b'}' => TokKind::RBrace,
            b'[' => TokKind::LBrack,
            b']' => TokKind::RBrack,
            b';' => TokKind::Semi,
            b':' => TokKind::Colon,
            b',' => TokKind::Comma,
            b'.' => TokKind::Dot,
            b'?' => TokKind::Question,
            _ => {
                // Skip unknown PICO-8 extended glyph byte inside non-ASCII comments/symbols
                i += 1;
                continue;
            }
        };
        out.push(Tok { kind: one, line });
        i += 1;
    }
    out.push(Tok { kind: TokKind::Eof, line });
    Ok(out)
}

#[derive(Debug, Clone)]
struct UpvalDesc {
    _name: String,
    is_local: bool,
    idx: u8,
}

#[derive(Debug, Clone)]
struct FuncCtx {
    code: Vec<u8>,
    n_params: u8,
    max_locals: u8,
    locals: Vec<(String, usize)>, // (name, scope_depth)
    upvals: Vec<UpvalDesc>,
    scope_depth: usize,
    loop_breaks: Vec<Vec<usize>>, // patch offsets of `break` per loop depth
}

impl FuncCtx {
    fn new(n_params: u8) -> Self {
        Self {
            code: Vec::new(),
            n_params,
            max_locals: n_params,
            locals: Vec::new(),
            upvals: Vec::new(),
            scope_depth: 0,
            loop_breaks: Vec::new(),
        }
    }
    fn add_local(&mut self, name: String) -> u8 {
        let slot = self.locals.len() as u8;
        self.locals.push((name, self.scope_depth));
        if self.locals.len() as u8 > self.max_locals {
            self.max_locals = self.locals.len() as u8;
        }
        slot
    }
    fn emit(&mut self, b: u8) {
        self.code.push(b);
    }
    fn emit_u16(&mut self, v: u16) {
        self.code.extend_from_slice(&v.to_le_bytes());
    }
    fn emit_jmp(&mut self, op: u8) -> usize {
        self.code.push(op);
        let at = self.code.len();
        self.code.extend_from_slice(&0i16.to_le_bytes());
        at
    }
    fn patch_jmp(&mut self, at: usize) {
        let target = self.code.len();
        let rel = (target as isize - (at as isize + 2)) as i16;
        self.code[at..at + 2].copy_from_slice(&rel.to_le_bytes());
    }
    fn emit_jmp_to(&mut self, op: u8, target: usize) {
        self.code.push(op);
        let after = self.code.len() + 2;
        let rel = (target as isize - after as isize) as i16;
        self.code.extend_from_slice(&rel.to_le_bytes());
    }
}

#[derive(Debug, Clone)]
enum LValue {
    Local(u8),
    Upval(u8),
    Global(u8),
    Index, // table and key already pushed on stack!
}

struct Compiler {
    toks: Vec<Tok>,
    pos: usize,
    const_nums: Vec<i32>,
    num_map: HashMap<i32, u16>,
    const_strs: Vec<String>,
    str_map: HashMap<String, u16>,
    globals: HashMap<String, u8>,
    next_global: u8,
    funcs: Vec<FuncCtx>,
    stack: Vec<usize>, // indices into `funcs`
    init_fn: u16,
    update_fn: u16,
    draw_fn: u16,
    is_60fps: bool,
}

impl Compiler {
    fn new(toks: Vec<Tok>) -> Self {
        let mut c = Self {
            toks,
            pos: 0,
            const_nums: Vec::new(),
            num_map: HashMap::new(),
            const_strs: Vec::new(),
            str_map: HashMap::new(),
            globals: HashMap::new(),
            next_global: 0,
            funcs: vec![FuncCtx::new(0)],
            stack: vec![0],
            init_fn: 0xFFFF,
            update_fn: 0xFFFF,
            draw_fn: 0xFFFF,
            is_60fps: false,
        };
        // Pre-intern common fixed-point 1.0
        c.intern_num(65536);
        c
    }

    fn cur(&self) -> &TokKind {
        &self.toks[self.pos].kind
    }
    fn cur_line(&self) -> usize {
        self.toks[self.pos].line
    }
    fn peek(&self, k: usize) -> &TokKind {
        &self.toks[(self.pos + k).min(self.toks.len() - 1)].kind
    }
    fn adv(&mut self) -> Tok {
        let t = self.toks[self.pos].clone();
        if self.pos + 1 < self.toks.len() {
            self.pos += 1;
        }
        t
    }
    fn expect(&mut self, want: TokKind) -> Result<()> {
        if *self.cur() == want {
            self.adv();
            Ok(())
        } else {
            Err(EcoError::Pico8(format!(
                "P8 Lua syntax error line {}: expected {:?}, got {:?}",
                self.cur_line(),
                want,
                self.cur()
            )))
        }
    }
    fn f(&mut self) -> &mut FuncCtx {
        let idx = *self.stack.last().unwrap();
        &mut self.funcs[idx]
    }

    fn intern_num(&mut self, v: i32) -> u16 {
        if let Some(&id) = self.num_map.get(&v) {
            return id;
        }
        let id = self.const_nums.len() as u16;
        self.const_nums.push(v);
        self.num_map.insert(v, id);
        id
    }

    fn intern_str(&mut self, s: &str) -> u16 {
        if let Some(&id) = self.str_map.get(s) {
            return id;
        }
        let id = self.const_strs.len() as u16;
        self.const_strs.push(s.to_string());
        self.str_map.insert(s.to_string(), id);
        id
    }

    fn intern_global(&mut self, name: &str) -> Result<u8> {
        if let Some(&id) = self.globals.get(name) {
            return Ok(id);
        }
        if self.next_global >= 192 {
            return Err(EcoError::Pico8(
                "Cart exceeds 192 global variables limit".into(),
            ));
        }
        let id = self.next_global;
        self.next_global += 1;
        self.globals.insert(name.to_string(), id);
        Ok(id)
    }

    fn resolve_local_in(&self, func_idx: usize, name: &str) -> Option<u8> {
        let fc = &self.funcs[func_idx];
        for (i, (n, _)) in fc.locals.iter().enumerate().rev() {
            if n == name {
                return Some(i as u8);
            }
        }
        None
    }

    fn resolve_upval(&mut self, stack_pos: usize, name: &str) -> Option<u8> {
        if stack_pos == 0 {
            return None;
        }
        let parent_fn = self.stack[stack_pos - 1];
        if let Some(loc) = self.resolve_local_in(parent_fn, name) {
            let cur_fn = self.stack[stack_pos];
            return Some(self.add_upval(cur_fn, name, true, loc));
        }
        if let Some(up) = self.resolve_upval(stack_pos - 1, name) {
            let cur_fn = self.stack[stack_pos];
            return Some(self.add_upval(cur_fn, name, false, up));
        }
        None
    }

    fn add_upval(&mut self, func_idx: usize, name: &str, is_local: bool, idx: u8) -> u8 {
        let fc = &mut self.funcs[func_idx];
        for (i, u) in fc.upvals.iter().enumerate() {
            if u.is_local == is_local && u.idx == idx {
                return i as u8;
            }
        }
        let id = fc.upvals.len() as u8;
        fc.upvals.push(UpvalDesc {
            _name: name.to_string(),
            is_local,
            idx,
        });
        id
    }

    fn compile_chunk(&mut self) -> Result<()> {
        self.compile_block()?;
        self.f().emit(OP_RET);
        self.f().emit(0);
        Ok(())
    }

    fn is_block_end(&self) -> bool {
        matches!(
            self.cur(),
            TokKind::Eof | TokKind::End | TokKind::Else | TokKind::ElseIf | TokKind::Until
        )
    }

    fn compile_block(&mut self) -> Result<()> {
        let base_locals = self.f().locals.len();
        self.f().scope_depth += 1;
        while !self.is_block_end() {
            if *self.cur() == TokKind::Semi {
                self.adv();
                continue;
            }
            self.compile_stmt()?;
            if *self.cur() == TokKind::Semi {
                self.adv();
            }
        }
        self.f().scope_depth -= 1;
        self.f().locals.truncate(base_locals);
        Ok(())
    }

    fn compile_stmt(&mut self) -> Result<()> {
        match self.cur().clone() {
            TokKind::Local => self.compile_local(),
            TokKind::Function => self.compile_func_stmt(false),
            TokKind::If => self.compile_if(),
            TokKind::While => self.compile_while(),
            TokKind::Repeat => self.compile_repeat(),
            TokKind::For => self.compile_for(),
            TokKind::Do => {
                self.adv();
                self.compile_block()?;
                self.expect(TokKind::End)
            }
            TokKind::Return => self.compile_return(),
            TokKind::Break => {
                self.adv();
                let at = self.f().emit_jmp(OP_JMP);
                if let Some(breaks) = self.f().loop_breaks.last_mut() {
                    breaks.push(at);
                }
                Ok(())
            }
            TokKind::Question => {
                // PICO-8 shorthand `?expr [, x, y, col]` == `print(...)`
                self.adv();
                self.f().emit(OP_BUILTIN);
                self.f().emit(builtin_id("print").unwrap());
                let mut argc = 0u8;
                let ln = self.cur_line();
                self.compile_expr()?;
                argc += 1;
                while *self.cur() == TokKind::Comma && self.cur_line() == ln {
                    self.adv();
                    self.compile_expr()?;
                    argc += 1;
                }
                self.f().emit(OP_CALL);
                self.f().emit(argc);
                self.f().emit(0);
                Ok(())
            }
            _ => self.compile_expr_or_assign(),
        }
    }

    fn compile_local(&mut self) -> Result<()> {
        self.adv(); // 'local'
        if *self.cur() == TokKind::Function {
            return self.compile_func_stmt(true);
        }
        let mut names = Vec::new();
        loop {
            match self.adv().kind {
                TokKind::Ident(s) => names.push(s),
                other => {
                    return Err(EcoError::Pico8(format!(
                        "Expected local var name at line {}, got {:?}",
                        self.cur_line(),
                        other
                    )))
                }
            }
            if *self.cur() == TokKind::Comma {
                self.adv();
            } else {
                break;
            }
        }
        let mut n_vals = 0usize;
        if *self.cur() == TokKind::Assign {
            self.adv();
            loop {
                self.compile_expr()?;
                n_vals += 1;
                if *self.cur() == TokKind::Comma {
                    self.adv();
                } else {
                    break;
                }
            }
        }
        // Pad missing values with nil; pop excess
        while n_vals < names.len() {
            self.f().emit(OP_NIL);
            n_vals += 1;
        }
        while n_vals > names.len() {
            self.f().emit(OP_POP);
            n_vals -= 1;
        }
        // Declare locals and pop in reverse order
        let mut slots = Vec::with_capacity(names.len());
        for nm in names {
            slots.push(self.f().add_local(nm));
        }
        for slot in slots.into_iter().rev() {
            self.f().emit(OP_SETL);
            self.f().emit(slot);
        }
        Ok(())
    }

    fn compile_func_stmt(&mut self, is_local: bool) -> Result<()> {
        self.adv(); // 'function'
        let first_name = match self.adv().kind {
            TokKind::Ident(s) => s,
            other => {
                return Err(EcoError::Pico8(format!(
                    "Expected function name at line {}, got {:?}",
                    self.cur_line(),
                    other
                )))
            }
        };
        if is_local {
            let slot = self.f().add_local(first_name);
            let _fid = self.compile_func_body(false)?;
            self.f().emit(OP_SETL);
            self.f().emit(slot);
            return Ok(());
        }
        // Could be `function foo(...)`, `function a.b.c(...)`, or `function a:b(...)`
        let mut is_method = false;
        let mut fields: Vec<String> = Vec::new();
        while *self.cur() == TokKind::Dot || *self.cur() == TokKind::Colon {
            if *self.cur() == TokKind::Colon {
                is_method = true;
            }
            self.adv();
            match self.adv().kind {
                TokKind::Ident(s) => fields.push(s),
                other => {
                    return Err(EcoError::Pico8(format!(
                        "Expected field name at line {}, got {:?}",
                        self.cur_line(),
                        other
                    )))
                }
            }
            if is_method {
                break;
            }
        }
        if fields.is_empty() {
            // Simple global or local function
            let fid = self.compile_func_body(false)?;
            if self.stack.len() == 1 {
                match first_name.as_str() {
                    "_init" => self.init_fn = fid,
                    "_update" => {
                        self.update_fn = fid;
                        self.is_60fps = false;
                    }
                    "_update60" => {
                        self.update_fn = fid;
                        self.is_60fps = true;
                    }
                    "_draw" => self.draw_fn = fid,
                    _ => {}
                }
            }
            let sp = self.stack.len() - 1;
            let cur_fn = self.stack[sp];
            if let Some(loc) = self.resolve_local_in(cur_fn, &first_name) {
                self.f().emit(OP_SETL);
                self.f().emit(loc);
            } else if let Some(up) = self.resolve_upval(sp, &first_name) {
                self.f().emit(OP_SETU);
                self.f().emit(up);
            } else {
                let g = self.intern_global(&first_name)?;
                self.f().emit(OP_SETG);
                self.f().emit(g);
            }
        } else {
            // Load base table, traverse intermediate fields, then set final field
            self.emit_load_var(&first_name)?;
            for fld in &fields[..fields.len() - 1] {
                let sid = self.intern_str(fld);
                self.f().emit(OP_STR);
                self.f().emit_u16(sid);
                self.f().emit(OP_GETT);
            }
            let last_sid = self.intern_str(fields.last().unwrap());
            self.f().emit(OP_STR);
            self.f().emit_u16(last_sid);
            let _fid = self.compile_func_body(is_method)?;
            self.f().emit(OP_SETT);
        }
        Ok(())
    }

    fn compile_func_body(&mut self, with_self: bool) -> Result<u16> {
        self.expect(TokKind::LParen)?;
        let mut params = Vec::new();
        if with_self {
            params.push("self".to_string());
        }
        if *self.cur() != TokKind::RParen {
            loop {
                match self.adv().kind {
                    TokKind::Ident(s) => params.push(s),
                    _ => break,
                }
                if *self.cur() == TokKind::Comma {
                    self.adv();
                } else {
                    break;
                }
            }
        }
        self.expect(TokKind::RParen)?;

        let fid = self.funcs.len() as u16;
        let mut fc = FuncCtx::new(params.len() as u8);
        for p in params {
            fc.add_local(p);
        }
        self.funcs.push(fc);
        self.stack.push(fid as usize);

        self.compile_block()?;
        self.expect(TokKind::End)?;
        self.f().emit(OP_RET);
        self.f().emit(0);

        self.stack.pop();
        let upvals = self.funcs[fid as usize].upvals.clone();
        if upvals.is_empty() {
            self.f().emit(OP_FUNC);
            self.f().emit_u16(fid);
        } else {
            self.f().emit(OP_CLOSURE);
            self.f().emit_u16(fid);
            self.f().emit(upvals.len() as u8);
            for u in &upvals {
                self.f().emit(if u.is_local { 1 } else { 0 });
                self.f().emit(u.idx);
            }
        }
        Ok(fid)
    }

    fn compile_if(&mut self) -> Result<()> {
        let if_line = self.cur_line();
        self.adv(); // 'if'
        let starts_paren = *self.cur() == TokKind::LParen;
        self.compile_expr()?;
        // PICO-8 single-line shorthand: `if (cond) stmt` (no `then` on same line!)
        if starts_paren && *self.cur() != TokKind::Then && self.cur_line() == if_line {
            let j_skip = self.f().emit_jmp(OP_JMPF);
            self.compile_stmt()?;
            if *self.cur() == TokKind::Else && self.cur_line() == if_line {
                let j_end = self.f().emit_jmp(OP_JMP);
                self.f().patch_jmp(j_skip);
                self.adv();
                self.compile_stmt()?;
                self.f().patch_jmp(j_end);
            } else {
                self.f().patch_jmp(j_skip);
            }
            return Ok(());
        }
        self.expect(TokKind::Then)?;
        let mut end_jmps = Vec::new();
        let mut j_false = self.f().emit_jmp(OP_JMPF);
        self.compile_block()?;
        while *self.cur() == TokKind::ElseIf {
            end_jmps.push(self.f().emit_jmp(OP_JMP));
            self.f().patch_jmp(j_false);
            self.adv();
            self.compile_expr()?;
            self.expect(TokKind::Then)?;
            j_false = self.f().emit_jmp(OP_JMPF);
            self.compile_block()?;
        }
        if *self.cur() == TokKind::Else {
            end_jmps.push(self.f().emit_jmp(OP_JMP));
            self.f().patch_jmp(j_false);
            self.adv();
            self.compile_block()?;
        } else {
            self.f().patch_jmp(j_false);
        }
        self.expect(TokKind::End)?;
        for j in end_jmps {
            self.f().patch_jmp(j);
        }
        Ok(())
    }

    fn compile_while(&mut self) -> Result<()> {
        self.adv(); // 'while'
        let start = self.f().code.len();
        self.compile_expr()?;
        self.expect(TokKind::Do)?;
        let j_end = self.f().emit_jmp(OP_JMPF);
        self.f().loop_breaks.push(Vec::new());
        self.compile_block()?;
        self.expect(TokKind::End)?;
        self.f().emit_jmp_to(OP_JMP, start);
        self.f().patch_jmp(j_end);
        let breaks = self.f().loop_breaks.pop().unwrap_or_default();
        for b in breaks {
            self.f().patch_jmp(b);
        }
        Ok(())
    }

    fn compile_repeat(&mut self) -> Result<()> {
        self.adv(); // 'repeat'
        let start = self.f().code.len();
        self.f().loop_breaks.push(Vec::new());
        let base_locals = self.f().locals.len();
        self.f().scope_depth += 1;
        while *self.cur() != TokKind::Until && *self.cur() != TokKind::Eof {
            if *self.cur() == TokKind::Semi {
                self.adv();
                continue;
            }
            self.compile_stmt()?;
        }
        self.expect(TokKind::Until)?;
        self.compile_expr()?;
        self.f().emit_jmp_to(OP_JMPF, start);
        self.f().scope_depth -= 1;
        self.f().locals.truncate(base_locals);
        let breaks = self.f().loop_breaks.pop().unwrap_or_default();
        for b in breaks {
            self.f().patch_jmp(b);
        }
        Ok(())
    }

    fn compile_for(&mut self) -> Result<()> {
        self.adv(); // 'for'
        let var1 = match self.adv().kind {
            TokKind::Ident(s) => s,
            other => {
                return Err(EcoError::Pico8(format!(
                    "Expected loop var at line {}, got {:?}",
                    self.cur_line(),
                    other
                )))
            }
        };
        let base_locals = self.f().locals.len();
        self.f().scope_depth += 1;

        if *self.cur() == TokKind::Assign {
            // Numeric for: `for i = start, limit [, step] do ... end`
            self.adv();
            self.compile_expr()?; // start
            self.expect(TokKind::Comma)?;
            self.compile_expr()?; // limit
            if *self.cur() == TokKind::Comma {
                self.adv();
                self.compile_expr()?; // step
            } else {
                let one = self.intern_num(65536);
                self.f().emit(OP_NUM);
                self.f().emit_u16(one);
            }
            self.expect(TokKind::Do)?;

            let slot = self.f().add_local(var1);
            self.f().add_local("(for_lim)".into());
            self.f().add_local("(for_stp)".into());

            self.f().emit(OP_FORPREP);
            self.f().emit(slot);
            let j_end = self.f().code.len();
            self.f().emit_u16(0);

            let body_start = self.f().code.len();
            self.f().loop_breaks.push(Vec::new());
            self.compile_block()?;
            self.expect(TokKind::End)?;

            self.f().emit(OP_FORLOOP);
            self.f().emit(slot);
            let after = self.f().code.len() + 2;
            let rel = (body_start as isize - after as isize) as i16;
            self.f().emit_u16(rel as u16);

            self.f().patch_jmp(j_end);
            let breaks = self.f().loop_breaks.pop().unwrap_or_default();
            for b in breaks {
                self.f().patch_jmp(b);
            }
        } else {
            // Generic for: `for v in all(t) do` or `for k, v in pairs(t) / ipairs(t) do`
            let mut var2 = None;
            if *self.cur() == TokKind::Comma {
                self.adv();
                if let TokKind::Ident(s) = self.adv().kind {
                    var2 = Some(s);
                }
            }
            self.expect(TokKind::In)?;
            let iter_name = match self.cur() {
                TokKind::Ident(s) => s.clone(),
                _ => String::new(),
            };
            let is_all = iter_name == "all" && *self.peek(1) == TokKind::LParen;
            let is_pairs =
                (iter_name == "pairs" || iter_name == "ipairs") && *self.peek(1) == TokKind::LParen;
            if is_all {
                self.adv(); // all
                self.expect(TokKind::LParen)?;
                self.compile_expr()?;
                self.expect(TokKind::RParen)?;
                self.expect(TokKind::Do)?;

                let tbl_slot = self.f().add_local("(all_t)".into());
                self.f().add_local("(all_i)".into());
                self.f().add_local(var1);

                self.f().emit(OP_ALLPREP);
                self.f().emit(tbl_slot);
                let j_end = self.f().code.len();
                self.f().emit_u16(0);

                let body_start = self.f().code.len();
                self.f().loop_breaks.push(Vec::new());
                self.compile_block()?;
                self.expect(TokKind::End)?;

                self.f().emit(OP_ALLLOOP);
                self.f().emit(tbl_slot);
                let after = self.f().code.len() + 2;
                let rel = (body_start as isize - after as isize) as i16;
                self.f().emit_u16(rel as u16);

                self.f().patch_jmp(j_end);
                let breaks = self.f().loop_breaks.pop().unwrap_or_default();
                for b in breaks {
                    self.f().patch_jmp(b);
                }
            } else if is_pairs {
                self.adv(); // pairs/ipairs
                self.expect(TokKind::LParen)?;
                self.compile_expr()?;
                self.expect(TokKind::RParen)?;
                self.expect(TokKind::Do)?;

                let tbl_slot = self.f().add_local("(p_t)".into());
                self.f().add_local("(p_cur)".into());
                self.f().add_local(var1);
                self.f().add_local(var2.unwrap_or_else(|| "(p_v)".into()));

                self.f().emit(OP_PAIRS_PREP);
                self.f().emit(tbl_slot);
                let j_end = self.f().code.len();
                self.f().emit_u16(0);

                let body_start = self.f().code.len();
                self.f().loop_breaks.push(Vec::new());
                self.compile_block()?;
                self.expect(TokKind::End)?;

                self.f().emit(OP_PAIRS_LOOP);
                self.f().emit(tbl_slot);
                let after = self.f().code.len() + 2;
                let rel = (body_start as isize - after as isize) as i16;
                self.f().emit_u16(rel as u16);

                self.f().patch_jmp(j_end);
                let breaks = self.f().loop_breaks.pop().unwrap_or_default();
                for b in breaks {
                    self.f().patch_jmp(b);
                }
            } else {
                return Err(EcoError::Pico8(format!(
                    "Unsupported generic for iterator '{}' at line {} (use all/pairs/ipairs)",
                    iter_name,
                    self.cur_line()
                )));
            }
        }

        self.f().scope_depth -= 1;
        self.f().locals.truncate(base_locals);
        Ok(())
    }

    fn compile_return(&mut self) -> Result<()> {
        let ln = self.cur_line();
        self.adv(); // 'return'
        if self.is_block_end() || *self.cur() == TokKind::Semi || self.cur_line() != ln {
            self.f().emit(OP_RET);
            self.f().emit(0);
        } else {
            self.compile_expr()?;
            // Ignore any extra multi-return expressions after comma cleanly
            while *self.cur() == TokKind::Comma {
                self.adv();
                self.compile_expr()?;
                self.f().emit(OP_POP);
            }
            self.f().emit(OP_RET);
            self.f().emit(1);
        }
        Ok(())
    }

    fn compile_lvalue(&mut self) -> Result<(LValue, bool)> {
        // Parses a suffixed expression. Returns (lvalue, was_call).
        let base_tok = self.adv();
        let mut lval: Option<LValue>;
        match base_tok.kind {
            TokKind::Ident(name) => {
                let sp = self.stack.len() - 1;
                let cur_fn = self.stack[sp];
                if let Some(loc) = self.resolve_local_in(cur_fn, &name) {
                    lval = Some(LValue::Local(loc));
                } else if let Some(up) = self.resolve_upval(sp, &name) {
                    lval = Some(LValue::Upval(up));
                } else if let Some(bid) = builtin_id(&name) {
                    // Builtin function (only loadable as value unless shadowed)
                    self.f().emit(OP_BUILTIN);
                    self.f().emit(bid);
                    lval = None;
                } else {
                    let g = self.intern_global(&name)?;
                    lval = Some(LValue::Global(g));
                }
            }
            TokKind::LParen => {
                self.compile_expr()?;
                self.expect(TokKind::RParen)?;
                lval = None;
            }
            other => {
                return Err(EcoError::Pico8(format!(
                    "Unexpected token {:?} at start of statement on line {}",
                    other, base_tok.line
                )))
            }
        }

        let mut was_call = false;
        loop {
            match self.cur().clone() {
                TokKind::Dot => {
                    self.materialize_lval(&mut lval);
                    self.adv();
                    let fld = match self.adv().kind {
                        TokKind::Ident(s) => s,
                        other => {
                            return Err(EcoError::Pico8(format!(
                                "Expected field after '.' at line {}, got {:?}",
                                self.cur_line(),
                                other
                            )))
                        }
                    };
                    let sid = self.intern_str(&fld);
                    self.f().emit(OP_STR);
                    self.f().emit_u16(sid);
                    lval = Some(LValue::Index);
                    was_call = false;
                }
                TokKind::LBrack => {
                    self.materialize_lval(&mut lval);
                    self.adv();
                    self.compile_expr()?;
                    self.expect(TokKind::RBrack)?;
                    lval = Some(LValue::Index);
                    was_call = false;
                }
                TokKind::LParen | TokKind::LBrace | TokKind::Str(_) => {
                    self.materialize_lval(&mut lval);
                    let argc = self.compile_call_args()?;
                    let is_tail_stmt = !matches!(
                        self.cur(),
                        TokKind::Dot | TokKind::LBrack | TokKind::LParen | TokKind::Colon
                    );
                    self.f().emit(OP_CALL);
                    self.f().emit(argc);
                    self.f().emit(if is_tail_stmt { 0 } else { 1 });
                    was_call = is_tail_stmt;
                    if is_tail_stmt {
                        return Ok((LValue::Global(0), true));
                    }
                }
                TokKind::Colon => {
                    // Method call: obj:method(args) -> obj.method(obj, args)
                    self.materialize_lval(&mut lval);
                    self.adv();
                    let mname = match self.adv().kind {
                        TokKind::Ident(s) => s,
                        other => {
                            return Err(EcoError::Pico8(format!(
                                "Expected method name after ':' at line {}, got {:?}",
                                self.cur_line(),
                                other
                            )))
                        }
                    };
                    self.f().emit(OP_DUP); // stack: obj, obj
                    let sid = self.intern_str(&mname);
                    self.f().emit(OP_STR);
                    self.f().emit_u16(sid);
                    self.f().emit(OP_GETT); // stack: obj, fn
                    self.f().emit(OP_SWAP); // stack: fn, obj
                    let argc = self.compile_call_args()? + 1;
                    let is_tail_stmt = !matches!(
                        self.cur(),
                        TokKind::Dot | TokKind::LBrack | TokKind::LParen | TokKind::Colon
                    );
                    self.f().emit(OP_CALL);
                    self.f().emit(argc);
                    self.f().emit(if is_tail_stmt { 0 } else { 1 });
                    was_call = is_tail_stmt;
                    if is_tail_stmt {
                        return Ok((LValue::Global(0), true));
                    }
                }
                _ => break,
            }
        }
        Ok((lval.unwrap_or(LValue::Global(0)), was_call))
    }

    fn materialize_lval(&mut self, lval: &mut Option<LValue>) {
        if let Some(lv) = lval.take() {
            match lv {
                LValue::Local(s) => {
                    self.f().emit(OP_GETL);
                    self.f().emit(s);
                }
                LValue::Upval(u) => {
                    self.f().emit(OP_GETU);
                    self.f().emit(u);
                }
                LValue::Global(g) => {
                    self.f().emit(OP_GETG);
                    self.f().emit(g);
                }
                LValue::Index => {
                    self.f().emit(OP_GETT);
                }
            }
        }
    }

    fn emit_store_lval(&mut self, lv: &LValue) {
        match *lv {
            LValue::Local(s) => {
                self.f().emit(OP_SETL);
                self.f().emit(s);
            }
            LValue::Upval(u) => {
                self.f().emit(OP_SETU);
                self.f().emit(u);
            }
            LValue::Global(g) => {
                self.f().emit(OP_SETG);
                self.f().emit(g);
            }
            LValue::Index => {
                self.f().emit(OP_SETT);
            }
        }
    }

    fn compile_expr_or_assign(&mut self) -> Result<()> {
        let (first_lv, was_call) = self.compile_lvalue()?;
        if was_call {
            return Ok(());
        }
        // Compound assignment: +=, -=, *=, /=, %=, ..=
        let compound_op = match self.cur() {
            TokKind::PlusEq => Some(OP_ADD),
            TokKind::MinusEq => Some(OP_SUB),
            TokKind::StarEq => Some(OP_MUL),
            TokKind::SlashEq => Some(OP_DIV),
            TokKind::PercentEq => Some(OP_MOD),
            TokKind::ConcatEq => Some(OP_CONCAT),
            _ => None,
        };
        if let Some(op) = compound_op {
            self.adv();
            match first_lv {
                LValue::Local(s) => {
                    self.f().emit(OP_GETL);
                    self.f().emit(s);
                    self.compile_expr()?;
                    self.f().emit(op);
                    self.f().emit(OP_SETL);
                    self.f().emit(s);
                }
                LValue::Upval(u) => {
                    self.f().emit(OP_GETU);
                    self.f().emit(u);
                    self.compile_expr()?;
                    self.f().emit(op);
                    self.f().emit(OP_SETU);
                    self.f().emit(u);
                }
                LValue::Global(g) => {
                    self.f().emit(OP_GETG);
                    self.f().emit(g);
                    self.compile_expr()?;
                    self.f().emit(op);
                    self.f().emit(OP_SETG);
                    self.f().emit(g);
                }
                LValue::Index => {
                    // Stack currently has [tbl, key]. Save into 2 temp locals so we don't re-evaluate!
                    let t_slot = self.f().add_local("(ca_t)".into());
                    let k_slot = self.f().add_local("(ca_k)".into());
                    self.f().emit(OP_SETL);
                    self.f().emit(k_slot);
                    self.f().emit(OP_SETL);
                    self.f().emit(t_slot);
                    self.f().emit(OP_GETL);
                    self.f().emit(t_slot);
                    self.f().emit(OP_GETL);
                    self.f().emit(k_slot);
                    self.f().emit(OP_GETL);
                    self.f().emit(t_slot);
                    self.f().emit(OP_GETL);
                    self.f().emit(k_slot);
                    self.f().emit(OP_GETT);
                    self.compile_expr()?;
                    self.f().emit(op);
                    self.f().emit(OP_SETT);
                    let n = self.f().locals.len();
                    self.f().locals.truncate(n - 2);
                }
            }
            return Ok(());
        }

        // Standard single or multi-assignment: a, b = x, y
        let mut lvals = vec![first_lv];
        while *self.cur() == TokKind::Comma {
            self.adv();
            let (lv, _) = self.compile_lvalue()?;
            lvals.push(lv);
        }
        self.expect(TokKind::Assign)?;
        if lvals.len() == 1 {
            self.compile_expr()?;
            while *self.cur() == TokKind::Comma {
                self.adv();
                self.compile_expr()?;
                self.f().emit(OP_POP);
            }
            self.emit_store_lval(&lvals[0]);
        } else {
            // Multi-assignment: evaluate all RHS first into temp locals, then store
            let mut n_rhs = 0usize;
            loop {
                self.compile_expr()?;
                n_rhs += 1;
                if *self.cur() == TokKind::Comma {
                    self.adv();
                } else {
                    break;
                }
            }
            while n_rhs < lvals.len() {
                self.f().emit(OP_NIL);
                n_rhs += 1;
            }
            while n_rhs > lvals.len() {
                self.f().emit(OP_POP);
                n_rhs -= 1;
            }
            // Store RHS into temp locals if any Index lvalues exist; else reverse-store directly
            let has_idx = lvals.iter().any(|l| matches!(l, LValue::Index));
            if !has_idx {
                for lv in lvals.iter().rev() {
                    self.emit_store_lval(lv);
                }
            } else {
                let base = self.f().locals.len();
                let mut temps = Vec::with_capacity(lvals.len());
                for _ in 0..lvals.len() {
                    temps.push(self.f().add_local("(ma)".into()));
                }
                for &ts in temps.iter().rev() {
                    self.f().emit(OP_SETL);
                    self.f().emit(ts);
                }
                for (lv, &ts) in lvals.iter().rev().zip(temps.iter().rev()) {
                    self.f().emit(OP_GETL);
                    self.f().emit(ts);
                    self.emit_store_lval(lv);
                }
                self.f().locals.truncate(base);
            }
        }
        Ok(())
    }

    fn emit_load_var(&mut self, name: &str) -> Result<()> {
        let sp = self.stack.len() - 1;
        let cur_fn = self.stack[sp];
        if let Some(loc) = self.resolve_local_in(cur_fn, name) {
            self.f().emit(OP_GETL);
            self.f().emit(loc);
        } else if let Some(up) = self.resolve_upval(sp, name) {
            self.f().emit(OP_GETU);
            self.f().emit(up);
        } else if let Some(bid) = builtin_id(name) {
            self.f().emit(OP_BUILTIN);
            self.f().emit(bid);
        } else {
            let g = self.intern_global(name)?;
            self.f().emit(OP_GETG);
            self.f().emit(g);
        }
        Ok(())
    }

    fn compile_expr(&mut self) -> Result<()> {
        self.compile_or()
    }

    fn compile_or(&mut self) -> Result<()> {
        self.compile_and()?;
        let mut patches = Vec::new();
        while *self.cur() == TokKind::Or {
            self.adv();
            patches.push(self.f().emit_jmp(OP_OR));
            self.compile_and()?;
        }
        for p in patches {
            self.f().patch_jmp(p);
        }
        Ok(())
    }

    fn compile_and(&mut self) -> Result<()> {
        self.compile_cmp()?;
        let mut patches = Vec::new();
        while *self.cur() == TokKind::And {
            self.adv();
            patches.push(self.f().emit_jmp(OP_AND));
            self.compile_cmp()?;
        }
        for p in patches {
            self.f().patch_jmp(p);
        }
        Ok(())
    }

    fn compile_cmp(&mut self) -> Result<()> {
        self.compile_bitor()?;
        loop {
            let op = match self.cur() {
                TokKind::EqEq => OP_EQ,
                TokKind::Neq => OP_NEQ,
                TokKind::Lt => OP_LT,
                TokKind::Le => OP_LE,
                TokKind::Gt => OP_GT,
                TokKind::Ge => OP_GE,
                _ => break,
            };
            self.adv();
            self.compile_bitor()?;
            self.f().emit(op);
        }
        Ok(())
    }

    fn compile_bitor(&mut self) -> Result<()> {
        self.compile_bitxor()?;
        while *self.cur() == TokKind::Pipe {
            self.adv();
            self.compile_bitxor()?;
            self.f().emit(OP_BOR);
        }
        Ok(())
    }

    fn compile_bitxor(&mut self) -> Result<()> {
        self.compile_bitand()?;
        while *self.cur() == TokKind::Tilde {
            self.adv();
            self.compile_bitand()?;
            self.f().emit(OP_BXOR);
        }
        Ok(())
    }

    fn compile_bitand(&mut self) -> Result<()> {
        self.compile_shift()?;
        while *self.cur() == TokKind::Amp {
            self.adv();
            self.compile_shift()?;
            self.f().emit(OP_BAND);
        }
        Ok(())
    }

    fn compile_shift(&mut self) -> Result<()> {
        self.compile_concat()?;
        loop {
            let op = match self.cur() {
                TokKind::Shl => OP_SHL,
                TokKind::Shr => OP_SHR,
                _ => break,
            };
            self.adv();
            self.compile_concat()?;
            self.f().emit(op);
        }
        Ok(())
    }

    fn compile_concat(&mut self) -> Result<()> {
        self.compile_add()?;
        if *self.cur() == TokKind::DotDot {
            self.adv();
            self.compile_concat()?; // right-associative
            self.f().emit(OP_CONCAT);
        }
        Ok(())
    }

    fn compile_add(&mut self) -> Result<()> {
        self.compile_mul()?;
        loop {
            let op = match self.cur() {
                TokKind::Plus => OP_ADD,
                TokKind::Minus => OP_SUB,
                _ => break,
            };
            self.adv();
            self.compile_mul()?;
            self.f().emit(op);
        }
        Ok(())
    }

    fn compile_mul(&mut self) -> Result<()> {
        self.compile_unary()?;
        loop {
            let op = match self.cur() {
                TokKind::Star => OP_MUL,
                TokKind::Slash => OP_DIV,
                TokKind::Backslash => OP_IDIV,
                TokKind::Percent => OP_MOD,
                _ => break,
            };
            self.adv();
            self.compile_unary()?;
            self.f().emit(op);
        }
        Ok(())
    }

    fn compile_unary(&mut self) -> Result<()> {
        match self.cur() {
            TokKind::Minus => {
                self.adv();
                self.compile_unary()?;
                self.f().emit(OP_NEG);
                Ok(())
            }
            TokKind::Not => {
                self.adv();
                self.compile_unary()?;
                self.f().emit(OP_NOT);
                Ok(())
            }
            TokKind::Hash => {
                self.adv();
                self.compile_unary()?;
                self.f().emit(OP_LEN);
                Ok(())
            }
            TokKind::Tilde => {
                self.adv();
                self.compile_unary()?;
                self.f().emit(OP_BNOT);
                Ok(())
            }
            _ => self.compile_pow(),
        }
    }

    fn compile_pow(&mut self) -> Result<()> {
        self.compile_postfix()?;
        if *self.cur() == TokKind::Caret {
            self.adv();
            self.compile_unary()?;
            self.f().emit(OP_POW);
        }
        Ok(())
    }

    fn compile_postfix(&mut self) -> Result<()> {
        self.compile_primary()?;
        loop {
            match self.cur().clone() {
                TokKind::Dot => {
                    self.adv();
                    let fld = match self.adv().kind {
                        TokKind::Ident(s) => s,
                        other => {
                            return Err(EcoError::Pico8(format!(
                                "Expected field after '.' at line {}, got {:?}",
                                self.cur_line(),
                                other
                            )))
                        }
                    };
                    let sid = self.intern_str(&fld);
                    self.f().emit(OP_STR);
                    self.f().emit_u16(sid);
                    self.f().emit(OP_GETT);
                }
                TokKind::LBrack => {
                    self.adv();
                    self.compile_expr()?;
                    self.expect(TokKind::RBrack)?;
                    self.f().emit(OP_GETT);
                }
                TokKind::LParen | TokKind::LBrace | TokKind::Str(_) => {
                    let argc = self.compile_call_args()?;
                    self.f().emit(OP_CALL);
                    self.f().emit(argc);
                    self.f().emit(1);
                }
                TokKind::Colon => {
                    self.adv();
                    let mname = match self.adv().kind {
                        TokKind::Ident(s) => s,
                        other => {
                            return Err(EcoError::Pico8(format!(
                                "Expected method after ':' at line {}, got {:?}",
                                self.cur_line(),
                                other
                            )))
                        }
                    };
                    self.f().emit(OP_DUP);
                    let sid = self.intern_str(&mname);
                    self.f().emit(OP_STR);
                    self.f().emit_u16(sid);
                    self.f().emit(OP_GETT);
                    self.f().emit(OP_SWAP);
                    let argc = self.compile_call_args()? + 1;
                    self.f().emit(OP_CALL);
                    self.f().emit(argc);
                    self.f().emit(1);
                }
                _ => break,
            }
        }
        Ok(())
    }

    fn compile_call_args(&mut self) -> Result<u8> {
        match self.cur().clone() {
            TokKind::LParen => {
                self.adv();
                let mut argc = 0u8;
                if *self.cur() != TokKind::RParen {
                    loop {
                        self.compile_expr()?;
                        argc += 1;
                        if *self.cur() == TokKind::Comma {
                            self.adv();
                        } else {
                            break;
                        }
                    }
                }
                self.expect(TokKind::RParen)?;
                Ok(argc)
            }
            TokKind::LBrace => {
                self.compile_table_ctor()?;
                Ok(1)
            }
            TokKind::Str(s) => {
                self.adv();
                let sid = self.intern_str(&s);
                self.f().emit(OP_STR);
                self.f().emit_u16(sid);
                Ok(1)
            }
            other => Err(EcoError::Pico8(format!(
                "Expected call args at line {}, got {:?}",
                self.cur_line(),
                other
            ))),
        }
    }

    fn compile_primary(&mut self) -> Result<()> {
        match self.cur().clone() {
            TokKind::Nil => {
                self.adv();
                self.f().emit(OP_NIL);
                Ok(())
            }
            TokKind::True => {
                self.adv();
                self.f().emit(OP_TRUE);
                Ok(())
            }
            TokKind::False => {
                self.adv();
                self.f().emit(OP_FALSE);
                Ok(())
            }
            TokKind::Num(v) => {
                self.adv();
                let id = self.intern_num(v);
                self.f().emit(OP_NUM);
                self.f().emit_u16(id);
                Ok(())
            }
            TokKind::Str(s) => {
                self.adv();
                let id = self.intern_str(&s);
                self.f().emit(OP_STR);
                self.f().emit_u16(id);
                Ok(())
            }
            TokKind::Ident(name) => {
                self.adv();
                self.emit_load_var(&name)
            }
            TokKind::LParen => {
                self.adv();
                self.compile_expr()?;
                self.expect(TokKind::RParen)
            }
            TokKind::LBrace => self.compile_table_ctor(),
            TokKind::Function => {
                self.adv();
                let _fid = self.compile_func_body(false)?;
                Ok(())
            }
            other => Err(EcoError::Pico8(format!(
                "Unexpected expression token {:?} at line {}",
                other,
                self.cur_line()
            ))),
        }
    }

    fn compile_table_ctor(&mut self) -> Result<()> {
        self.expect(TokKind::LBrace)?;
        self.f().emit(OP_NEWTBL);
        while *self.cur() != TokKind::RBrace && *self.cur() != TokKind::Eof {
            if *self.cur() == TokKind::LBrack {
                self.adv();
                self.compile_expr()?;
                self.expect(TokKind::RBrack)?;
                self.expect(TokKind::Assign)?;
                self.compile_expr()?;
                self.f().emit(OP_TSETKEEP);
            } else if matches!(self.cur(), TokKind::Ident(_)) && *self.peek(1) == TokKind::Assign {
                let name = match self.adv().kind {
                    TokKind::Ident(s) => s,
                    _ => unreachable!(),
                };
                self.adv(); // '='
                let sid = self.intern_str(&name);
                self.f().emit(OP_STR);
                self.f().emit_u16(sid);
                self.compile_expr()?;
                self.f().emit(OP_TSETKEEP);
            } else {
                self.compile_expr()?;
                self.f().emit(OP_TAPPEND);
            }
            if *self.cur() == TokKind::Comma || *self.cur() == TokKind::Semi {
                self.adv();
            } else {
                break;
            }
        }
        self.expect(TokKind::RBrace)
    }
}

/// Compile a parsed `.p8` / `.p8.png` cartridge into a self-contained `P8CT` binary blob.
pub fn compile_p8_cart(cart: &ParsedP8Cart) -> Result<CompiledP8Cart> {
    let toks = lex_p8_lua(&cart.lua_src)?;
    let uses_audio = toks.iter().any(|token|
        matches!(&token.kind, TokKind::Ident(name) if name == "sfx" || name == "music"));
    let mut comp = Compiler::new(toks);
    comp.compile_chunk()?;

    let mut out = Vec::with_capacity(24 * 1024);
    // Reserve 0x48-byte P8CT header
    out.resize(0x48, 0u8);

    let off_gfx = out.len() as u32;
    out.extend_from_slice(&cart.gfx);
    let off_map = out.len() as u32;
    out.extend_from_slice(&cart.map);
    let off_gff = out.len() as u32;
    out.extend_from_slice(&cart.gff);

    // 4-byte align
    while (out.len() & 3) != 0 {
        out.push(0);
    }
    let off_nums = out.len() as u32;
    for &v in &comp.const_nums {
        out.extend_from_slice(&v.to_le_bytes());
    }

    let off_str_offs = out.len() as u32;
    let mut str_blob = Vec::new();
    for s in &comp.const_strs {
        let so = str_blob.len() as u32;
        out.extend_from_slice(&so.to_le_bytes());
        str_blob.extend_from_slice(s.as_bytes());
        str_blob.push(0);
    }
    let off_strs = out.len() as u32;
    out.extend_from_slice(&str_blob);
    while (out.len() & 3) != 0 {
        out.push(0);
    }

    let off_funcs = out.len() as u32;
    let mut code_blob = Vec::new();
    for fc in &comp.funcs {
        let code_off = code_blob.len() as u32;
        out.extend_from_slice(&code_off.to_le_bytes());
        out.push(fc.n_params);
        out.push(fc.max_locals);
        out.push(fc.upvals.len() as u8);
        out.push(0);
        code_blob.extend_from_slice(&fc.code);
    }
    let off_code = out.len() as u32;
    let code_len = code_blob.len() as u32;
    out.extend_from_slice(&code_blob);
    while (out.len() & 3) != 0 {
        out.push(0);
    }

    // Fill P8CT header
    out[0..4].copy_from_slice(P8_CART_MAGIC);
    let tb = cart.title.as_bytes();
    let tlen = tb.len().min(15);
    out[4..4 + tlen].copy_from_slice(&tb[..tlen]);
    out[0x14..0x16].copy_from_slice(&(comp.const_nums.len() as u16).to_le_bytes());
    out[0x16..0x18].copy_from_slice(&(comp.const_strs.len() as u16).to_le_bytes());
    out[0x18..0x1A].copy_from_slice(&(comp.funcs.len() as u16).to_le_bytes());
    out[0x1A..0x1C].copy_from_slice(&(comp.next_global as u16).to_le_bytes());
    out[0x1C..0x1E].copy_from_slice(&comp.init_fn.to_le_bytes());
    out[0x1E..0x20].copy_from_slice(&comp.update_fn.to_le_bytes());
    out[0x20..0x22].copy_from_slice(&comp.draw_fn.to_le_bytes());
    out[0x22..0x24].copy_from_slice(&(if comp.is_60fps { 1u16 } else { 0u16 }).to_le_bytes());
    out[0x24..0x28].copy_from_slice(&off_gfx.to_le_bytes());
    out[0x28..0x2C].copy_from_slice(&off_map.to_le_bytes());
    out[0x2C..0x30].copy_from_slice(&off_gff.to_le_bytes());
    out[0x30..0x34].copy_from_slice(&off_nums.to_le_bytes());
    out[0x34..0x38].copy_from_slice(&off_str_offs.to_le_bytes());
    out[0x38..0x3C].copy_from_slice(&off_strs.to_le_bytes());
    out[0x3C..0x40].copy_from_slice(&off_funcs.to_le_bytes());
    out[0x40..0x44].copy_from_slice(&off_code.to_le_bytes());
    out[0x44..0x48].copy_from_slice(&code_len.to_le_bytes());

    Ok(CompiledP8Cart {
        title: cart.title.clone(),
        bytes: out,
        func_count: comp.funcs.len(),
        code_len: code_len as usize,
        const_nums: comp.const_nums.len(),
        const_strs: comp.const_strs.len(),
        uses_audio,
    })
}

/// Pack 1..=16 compiled `P8CT` cartridges into a single `P8BK` multi-cart bank.
pub fn build_p8_bank(carts: &[CompiledP8Cart]) -> Result<Vec<u8>> {
    if carts.len() > P8_MAX_CARTS {
        return Err(EcoError::Pico8(format!(
            "Too many PICO-8 cartridges ({}, max {P8_MAX_CARTS})",
            carts.len()
        )));
    }
    let mut out = vec![0u8; 0x48];
    out[0..4].copy_from_slice(P8_BANK_MAGIC);
    out[4..6].copy_from_slice(&1u16.to_le_bytes());
    out[6..8].copy_from_slice(&(carts.len() as u16).to_le_bytes());
    for (i, c) in carts.iter().enumerate() {
        while (out.len() & 3) != 0 {
            out.push(0);
        }
        let off = out.len() as u32;
        out[8 + i * 4..12 + i * 4].copy_from_slice(&off.to_le_bytes());
        out.extend_from_slice(&c.bytes);
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn compiles_local_cart_into_launchable_bank() {
        let cart = br#"pico-8 cartridge // http://www.pico-8.com
version 42
__lua__
function _draw()
  cls(1)
  circfill(64,64,4,10)
end
"#;
        let parsed = parse_p8_cart(cart, "orbit.p8").unwrap();
        assert_eq!(parsed.title, "ORBIT");
        let compiled = compile_p8_cart(&parsed).unwrap();
        assert!(compiled.code_len > 0);
        assert!(compiled.func_count >= 1);
        assert_eq!(&compiled.bytes[..4], b"P8CT");
        let bank = build_p8_bank(&[compiled]).unwrap();
        assert_eq!(&bank[..8], b"P8BK\x01\0\x01\0");
    }
}
