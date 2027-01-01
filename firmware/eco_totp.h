/*
 * Paradise Eco v1.9.0 — Legit Persistent Air-Gapped Hardware 2FA Vault
 *
 * - Clean-room FIPS 180-4 SHA-1 + RFC 2104 HMAC-SHA1 + RFC 6238 6-digit TOTP
 * - Clean-room RFC 4648 Base32 decoder (on-device real secret provisioning!)
 * - Dedicated 4 KiB flash sector (0xD20000, 36 KiB before Bandai's 0xD29000 saves)
 *   written exclusively via Bandai's PRAM-resident SPI flash veneers under CPSID I
 * - Toggleable PIN Lock (ON / OFF), Change PIN, + ADD ACCOUNT (Label + Base32),
 *   DELETE ACCOUNT, and persistent UTC offset (-12..+14)
 * - 100% PIC, 0 LDM/STM, 0 non-SP LDRD/STRD, 0 external dependencies
 */
#ifndef ECO_TOTP_H
#define ECO_TOTP_H

#include <stdint.h>

#define REG_GPIO_P0_DATA    (*(volatile uint32_t *)0x40018000u)
#define PIN_BIT_DIAL_CLICK  (1u << 8)
#define PIN_BIT_A           (1u << 9)
#define PIN_BIT_C           (1u << 10)
#define PIN_BIT_B           (1u << 11)

#define TOTP_VAULT_MAGIC    0x41463254u /* "T2FA" */
#define TOTP_VAULT_VER      2u
#define TOTP_MAX_ACCOUNTS   8u

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;                      /* 0x000: "T2FA" */
    uint8_t  version;                    /* 0x004: 2 */
    uint8_t  pin_enabled;                /* 0x005: 0 = OFF, 1 = ON */
    int8_t   utc_off;                    /* 0x006: -12..+14 */
    uint8_t  count;                      /* 0x007: 0..8 */
    uint8_t  pin_hash[4];                /* 0x008: SHA1("PECO-2FAC"||pin)[0..3] */
    EcoTotpEntry entries[TOTP_MAX_ACCOUNTS]; /* 0x00C: 8 x 36 B = 288 B */
    uint32_t crc32;                      /* 0x12C: IEEE CRC-32 of bytes 0x000..0x12B */
    uint8_t  _pad[512 - 0x130];          /* 0x130..0x1FF: 512 B total */
} EcoTotpVault;

_Static_assert(sizeof(EcoTotpVault) == 512u, "EcoTotpVault must be 512 bytes");

/* ---- Clean-Room IEEE CRC-32 (zero LUT, zero relocations) ---- */
static uint32_t eco_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0u; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (uint32_t b = 0u; b < 8u; ++b) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

/* ---- Clean-Room FIPS 180-4 SHA-1 ---- */
static inline uint32_t sha1_rol(uint32_t v, uint32_t n) {
    return (v << n) | (v >> (32u - n));
}

static void eco_sha1_block(uint32_t h[5], const uint8_t blk[64]) {
    uint32_t w[80];
    for (uint32_t i = 0u; i < 16u; ++i) {
        uint32_t o = i * 4u;
        w[i] = ((uint32_t)blk[o] << 24)
             | ((uint32_t)blk[o + 1u] << 16)
             | ((uint32_t)blk[o + 2u] << 8)
             | ((uint32_t)blk[o + 3u]);
    }
    for (uint32_t i = 16u; i < 80u; ++i) {
        w[i] = sha1_rol(w[i - 3u] ^ w[i - 8u] ^ w[i - 14u] ^ w[i - 16u], 1u);
    }

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (uint32_t i = 0u; i < 80u; ++i) {
        uint32_t f, k;
        if (i < 20u) {
            f = (b & c) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40u) {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60u) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t t = sha1_rol(a, 5u) + f + e + k + w[i];
        e = d; d = c; c = sha1_rol(b, 30u); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

__attribute__((noinline))
static void eco_sha1(const uint8_t *msg, uint32_t len, uint8_t out[20]) {
    uint32_t h[5];
    h[0] = 0x67452301u; h[1] = 0xEFCDAB89u; h[2] = 0x98BADCFEu;
    h[3] = 0x10325476u; h[4] = 0xC3D2E1F0u;
    uint8_t blk[64];
    uint32_t pos = 0u;
    while (pos + 64u <= len) {
        eco_sha1_block(h, msg + pos);
        pos += 64u;
    }
    uint32_t rem = len - pos;
    for (uint32_t i = 0u; i < 64u; ++i) blk[i] = 0u;
    for (uint32_t i = 0u; i < rem; ++i) blk[i] = msg[pos + i];
    blk[rem] = 0x80u;
    if (rem >= 56u) {
        eco_sha1_block(h, blk);
        for (uint32_t i = 0u; i < 64u; ++i) blk[i] = 0u;
    }
    uint32_t bits_lo = len << 3;
    uint32_t bits_hi = len >> 29;
    blk[56] = (uint8_t)(bits_hi >> 24); blk[57] = (uint8_t)(bits_hi >> 16);
    blk[58] = (uint8_t)(bits_hi >> 8);  blk[59] = (uint8_t)(bits_hi);
    blk[60] = (uint8_t)(bits_lo >> 24); blk[61] = (uint8_t)(bits_lo >> 16);
    blk[62] = (uint8_t)(bits_lo >> 8);  blk[63] = (uint8_t)(bits_lo);
    eco_sha1_block(h, blk);

    for (uint32_t i = 0u; i < 5u; ++i) {
        out[i * 4u + 0u] = (uint8_t)(h[i] >> 24);
        out[i * 4u + 1u] = (uint8_t)(h[i] >> 16);
        out[i * 4u + 2u] = (uint8_t)(h[i] >> 8);
        out[i * 4u + 3u] = (uint8_t)(h[i]);
    }
}

static void eco_hmac_sha1(
    const uint8_t *key, uint32_t key_len,
    const uint8_t *msg, uint32_t msg_len,
    uint8_t out[20]
) {
    uint8_t kbuf[64];
    for (uint32_t i = 0u; i < 64u; ++i) kbuf[i] = 0u;
    if (key_len > 64u) {
        eco_sha1(key, key_len, kbuf);
    } else {
        for (uint32_t i = 0u; i < key_len; ++i) kbuf[i] = key[i];
    }

    uint8_t inner[64 + 16];
    if (msg_len > 16u) msg_len = 16u;
    for (uint32_t i = 0u; i < 64u; ++i) inner[i] = (uint8_t)(kbuf[i] ^ 0x36u);
    for (uint32_t i = 0u; i < msg_len; ++i) inner[64u + i] = msg[i];
    uint8_t ihash[20];
    eco_sha1(inner, 64u + msg_len, ihash);

    uint8_t outer[64 + 20];
    for (uint32_t i = 0u; i < 64u; ++i) outer[i] = (uint8_t)(kbuf[i] ^ 0x5Cu);
    for (uint32_t i = 0u; i < 20u; ++i) outer[64u + i] = ihash[i];
    eco_sha1(outer, 84u, out);
}

static uint32_t eco_totp_compute(const uint8_t *secret, uint32_t secret_len, uint32_t unix_sec) {
    uint32_t step = unix_sec / 30u;
    uint8_t ctr[8];
    ctr[0] = 0u; ctr[1] = 0u; ctr[2] = 0u; ctr[3] = 0u;
    ctr[4] = (uint8_t)(step >> 24);
    ctr[5] = (uint8_t)(step >> 16);
    ctr[6] = (uint8_t)(step >> 8);
    ctr[7] = (uint8_t)(step);
    uint8_t mac[20];
    eco_hmac_sha1(secret, secret_len, ctr, 8u, mac);
    uint32_t off = (uint32_t)(mac[19] & 0x0Fu);
    uint32_t bin = (((uint32_t)mac[off] & 0x7Fu) << 24)
                 | ((uint32_t)mac[off + 1u] << 16)
                 | ((uint32_t)mac[off + 2u] << 8)
                 | ((uint32_t)mac[off + 3u]);
    return bin % 1000000u;
}

/* Clean-room RFC 4648 Base32 decoder (A-Z -> 0..25, 2-7 -> 26..31) */
static uint32_t eco_base32_decode(const char *src, uint32_t src_len, uint8_t *dst, uint32_t max_dst) {
    uint32_t acc = 0u;
    uint32_t bits = 0u;
    uint32_t out_n = 0u;
    for (uint32_t i = 0u; i < src_len; ++i) {
        char ch = src[i];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        uint32_t val;
        if (ch >= 'A' && ch <= 'Z') val = (uint32_t)(ch - 'A');
        else if (ch >= '2' && ch <= '7') val = (uint32_t)(ch - '2' + 26);
        else return 0u;
        acc = (acc << 5) | val;
        bits += 5u;
        if (bits >= 8u) {
            bits -= 8u;
            if (out_n == max_dst) return 0u;
            dst[out_n++] = (uint8_t)((acc >> bits) & 0xFFu);
        }
    }
    if ((bits >= 5u) || (acc & ((1u << bits) - 1u))) return 0u;
    return out_n;
}

/* Exact Gregorian civil date -> Unix seconds (Howard Hinnant, valid 1970..2106 in u32) */
static uint32_t eco_civil_to_unix(int32_t y, uint32_t m, uint32_t d, uint32_t hh, uint32_t mm, uint32_t ss, int32_t utc_off_hrs, uint32_t *out) {
    if (y < 1970 || y > 2106 || m < 1u || m > 12u || hh > 23u || mm > 59u ||
        ss > 59u || utc_off_hrs < -12 || utc_off_hrs > 14) return 0u;
    uint32_t leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
    uint32_t last = m == 2u ? 28u + leap :
        (m == 4u || m == 6u || m == 9u || m == 11u) ? 30u : 31u;
    if (d == 0u || d > last) return 0u;
    if (m <= 2u) y -= 1;
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t mp = (m > 2u) ? (m - 3u) : (m + 9u);
    uint32_t doy = (153u * mp + 2u) / 5u + d - 1u;
    uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    int32_t days = era * 146097 + (int32_t)doe - 719468;
    if (days < 0) return 0u;
    int64_t sec = (int64_t)days * 86400 + hh * 3600u + mm * 60u + ss - utc_off_hrs * 3600;
    if (sec < 0 || sec > 0xffffffffLL) return 0u;
    *out = (uint32_t)sec;
    return 1u;
}

static void totp_pin_kdf(const uint8_t pin[4], uint8_t mode_tag, uint8_t out[20]) {
    uint8_t buf[16];
    buf[0] = 'P'; buf[1] = 'E'; buf[2] = 'C'; buf[3] = 'O';
    buf[4] = '-'; buf[5] = '2'; buf[6] = 'F'; buf[7] = 'A';
    buf[8] = mode_tag;
    buf[9]  = (uint8_t)('0' + (pin[0] % 10u));
    buf[10] = (uint8_t)('0' + (pin[1] % 10u));
    buf[11] = (uint8_t)('0' + (pin[2] % 10u));
    buf[12] = (uint8_t)('0' + (pin[3] % 10u));
    eco_sha1(buf, 13u, out);
}

/* ---- Crisp Verified 3x5 Pixel Font & Fast Aligned RGB565 Drawing Helpers ---- */
static uint16_t eco_glyph_3x5(char ch) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    switch (ch) {
        case '0': return 0x7B6Fu; case '1': return 0x2C97u; case '2': return 0x73E7u;
        case '3': return 0x73CFu; case '4': return 0x5BC9u; case '5': return 0x79CFu;
        case '6': return 0x79EFu; case '7': return 0x7252u; case '8': return 0x7BEFu;
        case '9': return 0x7BCFu; case 'A': return 0x2BEDu; case 'B': return 0x6BAEu;
        case 'C': return 0x3923u; case 'D': return 0x6B6Eu; case 'E': return 0x79A7u;
        case 'F': return 0x79A4u; case 'G': return 0x396Bu; case 'H': return 0x5BEDu;
        case 'I': return 0x7497u; case 'J': return 0x126Au; case 'K': return 0x5BADu;
        case 'L': return 0x4927u; case 'M': return 0x5FEDu; case 'N': return 0x6B6Du;
        case 'O': return 0x2B6Au; case 'P': return 0x6BA4u; case 'Q': return 0x2B79u;
        case 'R': return 0x6BADu; case 'S': return 0x388Eu; case 'T': return 0x7492u;
        case 'U': return 0x5B6Fu; case 'V': return 0x5B6Au; case 'W': return 0x5BFDu;
        case 'X': return 0x5AADu; case 'Y': return 0x5A92u; case 'Z': return 0x72A7u;
        case '-': return 0x01C0u; case '+': return 0x05D0u; case ':': return 0x0410u;
        case '/': return 0x12A4u; case '.': return 0x0002u; case '!': return 0x2482u;
        case '&': return 0x2AABu; case '<': return 0x1511u; case '>': return 0x4454u;
        case '[': return 0x6926u; case ']': return 0x324Bu; case '*': return 0x0AA8u;
        case '?': return 0x6282u; case '_': return 0x0007u; case '#': return 0x5FAFu;
        default:  return 0x0000u;
    }
}

static inline void eco_fb_px(uint16_t *fb, int32_t x, int32_t y, uint16_t col) {
    if ((uint32_t)x < 128u && (uint32_t)y < 128u) {
        fb[(uint32_t)y * 128u + (uint32_t)x] = col;
    }
}

__attribute__((noinline))
static void eco_fb_rectfill(uint16_t *fb, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t col) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 127) x1 = 127;
    if (y1 > 127) y1 = 127;
    for (int32_t y = y0; y <= y1; ++y) {
        uint16_t *row = fb + (uint32_t)y * 128u;
        for (int32_t x = x0; x <= x1; ++x) {
            row[(uint32_t)x] = col;
        }
    }
}

static void eco_fb_rect(uint16_t *fb, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t col) {
    for (int32_t x = x0; x <= x1; ++x) {
        eco_fb_px(fb, x, y0, col);
        eco_fb_px(fb, x, y1, col);
    }
    for (int32_t y = y0; y <= y1; ++y) {
        eco_fb_px(fb, x0, y, col);
        eco_fb_px(fb, x1, y, col);
    }
}

__attribute__((noinline))
static void eco_fb_text(uint16_t *fb, int32_t x, int32_t y, uint16_t col, uint32_t scale, const char *s) {
    int32_t cx = x;
    while (*s != '\0') {
        uint16_t g = eco_glyph_3x5(*s++);
        for (uint32_t row = 0u; row < 5u; ++row) {
            for (uint32_t col_i = 0u; col_i < 3u; ++col_i) {
                if ((g & (1u << (14u - (row * 3u + col_i)))) != 0u) {
                    if (scale == 1u) {
                        eco_fb_px(fb, cx + (int32_t)col_i, y + (int32_t)row, col);
                    } else {
                        eco_fb_rectfill(
                            fb,
                            cx + (int32_t)(col_i * scale),
                            y + (int32_t)(row * scale),
                            cx + (int32_t)(col_i * scale + scale - 1u),
                            y + (int32_t)(row * scale + scale - 1u),
                            col
                        );
                    }
                }
            }
        }
        cx += (int32_t)(4u * scale);
    }
}

/* ---- Shared Hardware Input Helpers ---- */
static int32_t app_poll_dial_delta(const EcoConfig *c, uint8_t *last_det) {
    if (c->reg_dial_prev == 0u) return 0;
    uint8_t cur = *reg8(c->reg_dial_prev + 3u);
    int8_t diff = (int8_t)(cur - *last_det);
    *last_det = cur;
    return (int32_t)diff;
}

/* The dial stops at the ends of a list. A wraps so all rows are reachable
 * even when the dial is unavailable. Simultaneous input uses the dial. */
static uint8_t app_scroll_index(uint8_t current, uint32_t count, int32_t dial, uint32_t advance) {
    if (!count) return 0u;
    if (dial) {
        int32_t next = (int32_t)current + dial;
        if (next < 0) return 0u;
        if ((uint32_t)next >= count) return (uint8_t)(count - 1u);
        return (uint8_t)next;
    }
    return advance ? (uint8_t)(((uint32_t)current + 1u) % count) : current;
}

static uint32_t app_poll_edges(uint16_t *prev_p0) {
    uint16_t cur = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    uint32_t fell = (uint32_t)((*prev_p0) & (uint16_t)(~cur));
    *prev_p0 = cur;
    return fell;
}

/* ---- Modal 2FA Vault State Machine (fits inside EcoScratch.app_buf[22] = 88 B!) ---- */
#define TOTP_M_PIN_LOCK   0u
#define TOTP_M_DASH       1u
#define TOTP_M_MENU       2u
#define TOTP_M_ADD_LABEL  3u
#define TOTP_M_ADD_B32    4u
#define TOTP_M_SET_PIN    5u
#define TOTP_M_ERROR      6u
#define TOTP_M_RENAME     7u
#define TOTP_M_TIMEZONE   8u

typedef struct {
    uint32_t vault_ptr;       /* fn_malloc(512) EcoTotpVault working copy */
    uint8_t  mode;            /* TOTP_M_* */
    uint8_t  unlocked;
    uint8_t  pin_pos;
    uint8_t  pin[4];
    uint8_t  new_pin[4];
    uint8_t  pin_purpose;     /* 0 = enable PIN, 1 = change PIN */
    uint8_t  acct_idx;
    uint8_t  menu_sel;
    uint8_t  err_timer;
    uint8_t  msg_timer;
    uint8_t  msg_code;        /* 1 = SAVED, 2 = DELETED, 3 = PIN ON, 4 = PIN OFF */
    uint8_t  last_detent;
    uint8_t  char_idx;
    uint8_t  lbl_len;
    uint8_t  lbl_pos;
    int8_t   pending_utc;
    uint8_t  b32_len;
    uint16_t prev_p0;
    char     lbl_buf[11];
    char     b32_buf[33];     /* up to 32 Base32 chars = 160-bit secret */
} TotpUiState;

_Static_assert(sizeof(TotpUiState) <= 88u, "TotpUiState must fit in EcoScratch.app_buf");

static inline TotpUiState *totp_state(const EcoConfig *c) {
    return (TotpUiState *)(uintptr_t)&eco_scratch(c)->app_buf[0];
}

/* ---- PRAM-Safe Flash Persistence for Isolated 0xD20000 Vault Sector ---- */
__attribute__((noinline))
static uint32_t totp_vault_save_flash(const EcoConfig *c, EcoTotpVault *v) {
    if (c->totp_vault_flash_addr == 0u || c->fn_flash_erase == 0u || c->fn_flash_write == 0u) {
        return 0u;
    }
    v->magic = TOTP_VAULT_MAGIC;
    v->version = TOTP_VAULT_VER;
    v->crc32 = eco_crc32((const uint8_t *)v, 0x12Cu);

    /* Accept writes only to the dedicated vault sector. */
    uint32_t fa = c->totp_vault_flash_addr;
    if (fa != 0x00D20000u) {
        return 0u;
    }
    if (!c->fn_flash_read) return 0u;
    uint32_t mask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(mask) :: "memory");
    uint32_t rc = ((flash_erase_fn)c->fn_flash_erase)(0u, fa, 1u);
    if (!rc) rc = ((flash_write_fn)c->fn_flash_write)(1u, fa, sizeof(*v), v, 1u);
    /* Verify all bytes, keeping stack use low and the source intact. */
    uint32_t check[16];
    for (uint32_t i = 0u; !rc && i < sizeof(*v); i += sizeof(check)) {
        for (uint32_t j = 0; j < sizeof(check); ++j)
            ((uint8_t *)check)[j] = ~((uint8_t *)v)[i+j];
        rc = ((flash_read_fn)c->fn_flash_read)(3u, fa+i, sizeof(check), check, 1u);
        for (uint32_t j = 0; j < sizeof(check); ++j)
            if (((uint8_t *)check)[j] != ((uint8_t *)v)[i+j]) rc = 1u;
    }
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
    return rc == 0u;
}

__attribute__((noinline))
static uint32_t totp_vault_load(const EcoConfig *c, EcoTotpVault *v) {
    if (c->totp_vault_flash_addr != 0x00D20000u || !c->fn_flash_read) return 0u;
    uint8_t *raw = (uint8_t *)v;
    for (uint32_t i = 0; i < sizeof(*v); ++i) raw[i] = 0u;
    uint32_t mask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(mask) :: "memory");
    uint32_t rc = ((flash_read_fn)c->fn_flash_read)(3u, c->totp_vault_flash_addr, sizeof(*v), v, 1u);
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
    if (rc) return 0u;
    if (v->magic == TOTP_VAULT_MAGIC) {
        if (v->version != TOTP_VAULT_VER || v->count > TOTP_MAX_ACCOUNTS ||
            v->pin_enabled > 1u || v->utc_off < -12 || v->utc_off > 14 ||
            v->crc32 != eco_crc32(raw, 0x12Cu)) return 0u;
        for (uint32_t i = 0; i < v->count; ++i)
            if (!v->entries[i].secret_len || v->entries[i].secret_len > 20u) return 0u;
        return 1u;
    }
    for (uint32_t i = 0; i < sizeof(*v); ++i) if (raw[i] != 0xffu) return 0u;
    for (uint32_t i = 0; i < sizeof(*v); ++i) raw[i] = 0u;
    v->magic = TOTP_VAULT_MAGIC;
    v->version = TOTP_VAULT_VER;
    v->pin_enabled = c->totp_pin_enabled;
    v->utc_off = c->totp_utc_off;
    for (uint32_t i = 0; i < 4u; ++i) v->pin_hash[i] = c->totp_pin_hash[i];
    return 1u;
}

/* Re-encrypt or decrypt all entries when toggling PIN ON/OFF or changing PIN */
__attribute__((noinline))
static void totp_vault_rekey(EcoTotpVault *v, uint32_t had_pin, const uint8_t old_pin[4], uint32_t want_pin, const uint8_t new_pin[4]) {
    uint8_t old_ks[20], new_ks[20];
    if (had_pin) totp_pin_kdf(old_pin, 'K', old_ks);
    else for (uint32_t i = 0u; i < 20u; ++i) old_ks[i] = 0u;
    if (want_pin) totp_pin_kdf(new_pin, 'K', new_ks);
    else for (uint32_t i = 0u; i < 20u; ++i) new_ks[i] = 0u;

    uint32_t n = v->count;
    if (n > TOTP_MAX_ACCOUNTS) n = TOTP_MAX_ACCOUNTS;
    for (uint32_t i = 0u; i < n; ++i) {
        uint32_t sl = v->entries[i].secret_len;
        if (sl > 20u) sl = 20u;
        for (uint32_t j = 0u; j < sl; ++j) {
            v->entries[i].secret_enc[j] = (uint8_t)(v->entries[i].secret_enc[j] ^ old_ks[j] ^ new_ks[j]);
        }
    }
    v->pin_enabled = want_pin ? 1u : 0u;
    if (want_pin) {
        uint8_t chk[20];
        totp_pin_kdf(new_pin, 'C', chk);
        for (uint32_t i = 0u; i < 4u; ++i) v->pin_hash[i] = chk[i];
    } else {
        for (uint32_t i = 0u; i < 4u; ++i) v->pin_hash[i] = 0u;
    }
    for (uint32_t i = 0u; i < 20u; ++i) { old_ks[i] = 0u; new_ks[i] = 0u; }
}

static char totp_lbl_char(uint32_t idx) {
    if (idx < 26u) return (char)('A' + idx);
    if (idx < 36u) return (char)('0' + (idx - 26u));
    if (idx == 36u) return '-';
    if (idx == 37u) return ' ';
    return '>'; /* [DELETE] */
}

static void totp_label_focus(TotpUiState *st, uint32_t pos) {
    st->lbl_pos = (uint8_t)pos;
    st->char_idx = 0u;
    for (uint32_t i = 0u; pos < st->lbl_len && i < 38u; ++i) {
        if (totp_lbl_char(i) == st->lbl_buf[pos]) {
            st->char_idx = (uint8_t)i;
            break;
        }
    }
}

static char totp_b32_char(uint32_t idx) {
    if (idx < 26u) return (char)('A' + idx);
    if (idx < 32u) return (char)('2' + (idx - 26u));
    return '>'; /* [SAVE] */
}

static void totp_app_enter(const EcoConfig *c) {
    TotpUiState *st = totp_state(c);
    uint8_t *raw = (uint8_t *)st;
    for (uint32_t i = 0u; i < sizeof(TotpUiState); ++i) raw[i] = 0u;

    EcoTotpVault *v = 0;
    if (c->fn_malloc != 0u) {
        v = (EcoTotpVault *)((malloc_fn)c->fn_malloc)(sizeof(EcoTotpVault), 0u);
    }
    st->vault_ptr = (uint32_t)(uintptr_t)v;
    if (v && totp_vault_load(c, v)) {
        st->unlocked = (v->pin_enabled == 0u) ? 1u : 0u;
        st->mode = (v->pin_enabled == 0u) ? TOTP_M_DASH : TOTP_M_PIN_LOCK;
    } else {
        st->mode = TOTP_M_ERROR;
    }
    st->last_detent = (c->reg_dial_prev != 0u) ? *reg8(c->reg_dial_prev + 3u) : 0u;
    st->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
}

static void totp_app_exit(const EcoConfig *c, uint32_t *obj) {
    TotpUiState *st = totp_state(c);
    if (st->vault_ptr != 0u && c->fn_free != 0u) {
        uint8_t *vp = (uint8_t *)(uintptr_t)st->vault_ptr;
        for (uint32_t i = 0u; i < sizeof(EcoTotpVault); ++i) vp[i] = 0u;
        ((free_fn)c->fn_free)((void *)(uintptr_t)st->vault_ptr);
        st->vault_ptr = 0u;
    }
    st->unlocked = 0u;
    for (uint32_t i = 0u; i < 4u; ++i) { st->pin[i] = 0u; st->new_pin[i] = 0u; }
    for (uint32_t i = 0u; i < 33u; ++i) st->b32_buf[i] = 0;
    ((sfx_play_fn)c->fn_sfx_play)(1u, 100u);
    ((state_set_fn)c->fn_state_set)(obj, 0xBD0u); /* Return to PROGRAMS menu */
    ((substate_set_fn)c->fn_substate_set)(obj, 0);
}

__attribute__((noinline))
static void totp_commit_new_account(const EcoConfig *c, TotpUiState *st, EcoTotpVault *v) {
    uint8_t dec[20];
    uint32_t slen = eco_base32_decode(st->b32_buf, st->b32_len, dec, 20u);
    if (slen == 0u || v->count >= TOTP_MAX_ACCOUNTS) {
        st->err_timer = 45u;
        ((sfx_play_fn)c->fn_sfx_play)(1u, 100u);
        return;
    }
    EcoTotpEntry *ent = &v->entries[v->count];
    for (uint32_t i = 0u; i < 12u; ++i) ent->label[i] = 0;
    if (st->lbl_len == 0u) {
        ent->label[0] = 'A'; ent->label[1] = 'C'; ent->label[2] = 'C'; ent->label[3] = 'T';
        ent->label[4] = (char)('1' + v->count);
    } else {
        for (uint32_t i = 0u; i < st->lbl_len && i < 10u; ++i) ent->label[i] = st->lbl_buf[i];
    }
    ent->secret_len = (uint8_t)slen;
    uint8_t ks[20];
    if (v->pin_enabled) totp_pin_kdf(st->pin, 'K', ks);
    else for (uint32_t i = 0u; i < 20u; ++i) ks[i] = 0u;
    for (uint32_t i = 0u; i < 20u; ++i) {
        ent->secret_enc[i] = (i < slen) ? (uint8_t)(dec[i] ^ ks[i]) : 0u;
        dec[i] = 0u;
        ks[i] = 0u;
    }
    st->acct_idx = v->count;
    v->count++;
    if (!totp_vault_save_flash(c, v)) { st->mode = TOTP_M_ERROR; return; }
    for (uint32_t i = 0u; i < 33u; ++i) st->b32_buf[i] = 0;
    st->b32_len = 0u;
    st->msg_code = 1u;
    st->msg_timer = 45u;
    st->mode = TOTP_M_DASH;
    ((sfx_play_fn)c->fn_sfx_play)(0u, 100u);
}

__attribute__((noinline))
static void totp_app_update(const EcoConfig *c, uint32_t *obj) {
    TotpUiState *st = totp_state(c);
    EcoTotpVault *v = (EcoTotpVault *)(uintptr_t)st->vault_ptr;
    if (v == 0) { totp_app_exit(c, obj); return; }

    if (st->err_timer > 0u) st->err_timer--;
    if (st->msg_timer > 0u) st->msg_timer--;

    int32_t d_dial = app_poll_dial_delta(c, &st->last_detent);
    uint32_t edges = app_poll_edges(&st->prev_p0);
    btn_trig_fn btn_trig = (btn_trig_fn)c->fn_btn_trig;
    uint32_t trig_a = (btn_trig(1u) != 0u);
    uint32_t trig_b = (btn_trig(2u) != 0u);
    uint32_t trig_c = (btn_trig(4u) != 0u);
    uint32_t trig_d = ((edges & PIN_BIT_DIAL_CLICK) != 0u);
    sfx_play_fn sfx_play = (sfx_play_fn)c->fn_sfx_play;

    if (st->mode == TOTP_M_ERROR) {
        if (trig_c || trig_b) totp_app_exit(c, obj);
        return;
    }
    /* 1. PIN LOCK SCREEN */
    if (st->mode == TOTP_M_PIN_LOCK) {
        int32_t step = d_dial ? d_dial : (trig_a ? 1 : 0);
        if (step != 0) {
            int32_t nv = ((int32_t)st->pin[st->pin_pos] + step) % 10;
            if (nv < 0) nv += 10;
            st->pin[st->pin_pos] = (uint8_t)nv;
            sfx_play(0u, 100u);
        }
        if (trig_b || trig_d) {
            if (st->pin_pos < 3u) {
                st->pin_pos++;
                sfx_play(0u, 100u);
            } else {
                uint8_t chk[20];
                totp_pin_kdf(st->pin, 'C', chk);
                uint32_t ok = (chk[0] == v->pin_hash[0])
                           && (chk[1] == v->pin_hash[1])
                           && (chk[2] == v->pin_hash[2])
                           && (chk[3] == v->pin_hash[3]);
                if (ok) {
                    st->unlocked = 1u;
                    st->mode = TOTP_M_DASH;
                    sfx_play(0u, 100u);
                } else {
                    st->err_timer = 45u;
                    st->pin_pos = 0u;
                    sfx_play(1u, 100u);
                }
            }
        }
        if (trig_c) {
            if (st->pin_pos > 0u) { st->pin_pos--; sfx_play(1u, 100u); }
            else { totp_app_exit(c, obj); }
        }
        return;
    }

    /* 2. SET / CHANGE PIN */
    if (st->mode == TOTP_M_SET_PIN) {
        int32_t step = d_dial ? d_dial : (trig_a ? 1 : 0);
        if (step != 0) {
            int32_t nv = ((int32_t)st->new_pin[st->pin_pos] + step) % 10;
            if (nv < 0) nv += 10;
            st->new_pin[st->pin_pos] = (uint8_t)nv;
            sfx_play(0u, 100u);
        }
        if (trig_b || trig_d) {
            if (st->pin_pos < 3u) {
                st->pin_pos++;
                sfx_play(0u, 100u);
            } else {
                totp_vault_rekey(v, v->pin_enabled, st->pin, 1u, st->new_pin);
                for (uint32_t i = 0u; i < 4u; ++i) st->pin[i] = st->new_pin[i];
                if (!totp_vault_save_flash(c, v)) { st->mode = TOTP_M_ERROR; return; }
                st->msg_code = 3u;
                st->msg_timer = 45u;
                st->mode = TOTP_M_DASH;
                sfx_play(0u, 100u);
            }
        }
        if (trig_c) {
            if (st->pin_pos > 0u) { st->pin_pos--; sfx_play(1u, 100u); }
            else { st->mode = TOTP_M_MENU; sfx_play(1u, 100u); }
        }
        return;
    }

    /* 3. ADD ACCOUNT — STEP 1: LABEL */
    if (st->mode == TOTP_M_ADD_LABEL || st->mode == TOTP_M_RENAME) {
        const uint32_t renaming = st->mode == TOTP_M_RENAME;
        uint32_t pos = st->lbl_pos;
        if (trig_c) {
            if (renaming || !st->lbl_len) st->mode = TOTP_M_MENU;
            else {
                st->lbl_buf[--st->lbl_len] = '\0';
                totp_label_focus(st, st->lbl_len);
            }
            sfx_play(1u, 100u);
            return;
        }
        if (trig_d) {
            uint32_t start = 0u;
            uint32_t end = st->lbl_len;
            while (start < end && st->lbl_buf[start] == ' ') ++start;
            while (end > start && st->lbl_buf[end - 1u] == ' ') --end;
            const uint32_t len = end - start;
            if (renaming) {
                if (!len || st->acct_idx >= v->count) { st->err_timer = 45u; return; }
                EcoTotpEntry *ent = &v->entries[st->acct_idx];
                uint32_t changed = 0u;
                for (uint32_t i = 0u; i < sizeof(ent->label); ++i) {
                    char letter = i < len ? st->lbl_buf[start + i] : '\0';
                    changed |= ent->label[i] != letter;
                    ent->label[i] = letter;
                }
                if (changed && !totp_vault_save_flash(c, v)) { st->mode = TOTP_M_ERROR; return; }
                st->msg_code = 1u; st->msg_timer = 45u;
                st->mode = TOTP_M_DASH;
            } else {
                for (uint32_t i = 0u; i < len; ++i) st->lbl_buf[i] = st->lbl_buf[start + i];
                st->lbl_len = (uint8_t)len;
                st->lbl_buf[len] = '\0';
                st->b32_len = 0u;
                st->char_idx = 0u;
                st->mode = TOTP_M_ADD_B32;
            }
            sfx_play(0u, 100u);
            return;
        }
        if (d_dial) {
            int32_t pick = ((int32_t)st->char_idx + d_dial) % 39;
            if (pick < 0) pick += 39;
            st->char_idx = (uint8_t)pick;
        } else if (trig_a) {
            const uint32_t slots = st->lbl_len < 10u ? st->lbl_len + 1u : 10u;
            totp_label_focus(st, (pos + 1u) % slots);
        }
        if (trig_b) {
            if (st->char_idx == 38u && pos < st->lbl_len) {
                while (pos < st->lbl_len) {
                    st->lbl_buf[pos] = st->lbl_buf[pos + 1u];
                    ++pos;
                }
                --st->lbl_len;
                totp_label_focus(st, st->lbl_pos);
            } else if (st->char_idx != 38u && pos < 10u) {
                st->lbl_buf[pos++] = totp_lbl_char(st->char_idx);
                if (pos > st->lbl_len) st->lbl_len = (uint8_t)pos;
                st->lbl_buf[st->lbl_len] = '\0';
                totp_label_focus(st, pos < 10u ? pos : 0u);
            }
            sfx_play(0u, 100u);
        }
        return;
    }

    /* 4. ADD ACCOUNT — STEP 2: REAL BASE32 SECRET */
    if (st->mode == TOTP_M_ADD_B32) {
        int32_t step = d_dial ? d_dial : (trig_a ? 1 : 0);
        if (step != 0) {
            int32_t nc = ((int32_t)st->char_idx + step) % 33;
            if (nc < 0) nc += 33;
            st->char_idx = (uint8_t)nc;
            sfx_play(0u, 100u);
        }
        if (trig_d || (trig_b && st->char_idx == 32u)) {
            totp_commit_new_account(c, st, v);
            return;
        }
        if (trig_b) {
            if (st->b32_len < 32u) {
                st->b32_buf[st->b32_len++] = totp_b32_char(st->char_idx);
                st->b32_buf[st->b32_len] = '\0';
                sfx_play(0u, 100u);
            }
        }
        if (trig_c) {
            if (st->b32_len > 0u) {
                st->b32_len--;
                st->b32_buf[st->b32_len] = '\0';
                sfx_play(1u, 100u);
            } else {
                totp_label_focus(st, 0u);
                st->mode = TOTP_M_ADD_LABEL;
                sfx_play(1u, 100u);
            }
        }
        return;
    }

    if (st->mode == TOTP_M_TIMEZONE) {
        st->pending_utc = (int8_t)((int32_t)app_scroll_index((uint8_t)(st->pending_utc + 12), 27u, d_dial, trig_a) - 12);
        if (trig_c) st->mode = TOTP_M_MENU;
        else if (trig_b || trig_d) {
            if (v->utc_off != st->pending_utc) {
                v->utc_off = st->pending_utc;
                if (!totp_vault_save_flash(c, v)) { st->mode = TOTP_M_ERROR; return; }
            }
            st->mode = TOTP_M_MENU;
            sfx_play(0u, 100u);
        }
        return;
    }

    /* 5. VAULT ACTIONS MENU */
    if (st->mode == TOTP_M_MENU) {
        const uint8_t next = app_scroll_index(st->menu_sel, 6u, d_dial, trig_a);
        if (next != st->menu_sel) {
            st->menu_sel = next;
            sfx_play(0u, 100u);
        }
        if (trig_b || trig_d) {
            if (st->menu_sel == 0u) {
                /* + ADD ACCOUNT */
                if (v->count >= TOTP_MAX_ACCOUNTS) {
                    st->err_timer = 45u;
                    sfx_play(1u, 100u);
                } else {
                    st->lbl_len = 0u; st->lbl_buf[0] = '\0';
                    totp_label_focus(st, 0u);
                    st->b32_len = 0u; st->b32_buf[0] = '\0';
                    st->char_idx = 0u;
                    st->mode = TOTP_M_ADD_LABEL;
                    sfx_play(0u, 100u);
                }
            } else if (st->menu_sel == 1u) {
                /* DELETE CURRENT ACCOUNT */
                if (v->count > 0u) {
                    uint32_t idx = (st->acct_idx < v->count) ? st->acct_idx : 0u;
                    for (uint32_t i = idx; i + 1u < v->count; ++i) {
                        const uint8_t *src = (const uint8_t *)&v->entries[i + 1u];
                        uint8_t *dst = (uint8_t *)&v->entries[i];
                        for (uint32_t j = 0u; j < sizeof(EcoTotpEntry); ++j) dst[j] = src[j];
                    }
                    v->count--;
                    for (uint32_t j = 0; j < sizeof(EcoTotpEntry); ++j)
                        ((uint8_t *)&v->entries[v->count])[j] = 0u;
                    if (st->acct_idx >= v->count && v->count > 0u) st->acct_idx = (uint8_t)(v->count - 1u);
                    if (!totp_vault_save_flash(c, v)) { st->mode = TOTP_M_ERROR; return; }
                    st->msg_code = 2u; st->msg_timer = 45u;
                    st->mode = TOTP_M_DASH;
                    sfx_play(0u, 100u);
                }
            } else if (st->menu_sel == 2u) {
                /* TOGGLE PIN LOCK ON / OFF */
                if (v->pin_enabled) {
                    totp_vault_rekey(v, 1u, st->pin, 0u, st->pin);
                    if (!totp_vault_save_flash(c, v)) { st->mode = TOTP_M_ERROR; return; }
                    st->msg_code = 4u; st->msg_timer = 45u;
                    st->mode = TOTP_M_DASH;
                    sfx_play(0u, 100u);
                } else {
                    st->pin_pos = 0u;
                    st->pin_purpose = 0u;
                    for (uint32_t i = 0u; i < 4u; ++i) st->new_pin[i] = 0u;
                    st->mode = TOTP_M_SET_PIN;
                    sfx_play(0u, 100u);
                }
            } else if (st->menu_sel == 3u) {
                /* CHANGE PIN */
                st->pin_pos = 0u;
                st->pin_purpose = 1u;
                for (uint32_t i = 0u; i < 4u; ++i) st->new_pin[i] = 0u;
                st->mode = TOTP_M_SET_PIN;
                sfx_play(0u, 100u);
            } else if (st->menu_sel == 4u) {
                st->pending_utc = (v->utc_off >= -12 && v->utc_off <= 14) ? v->utc_off : 0;
                st->mode = TOTP_M_TIMEZONE;
                sfx_play(0u, 100u);
            } else if (st->acct_idx < v->count) {
                const char *label = v->entries[st->acct_idx].label;
                st->lbl_len = 0u;
                while (st->lbl_len < 10u && label[st->lbl_len]) {
                    st->lbl_buf[st->lbl_len] = label[st->lbl_len];
                    ++st->lbl_len;
                }
                st->lbl_buf[st->lbl_len] = '\0';
                totp_label_focus(st, 0u);
                st->mode = TOTP_M_RENAME;
                sfx_play(0u, 100u);
            }
        }
        if (trig_c) {
            st->mode = TOTP_M_DASH;
            sfx_play(1u, 100u);
        }
        return;
    }

    /* 6. LIVE TOTP DASHBOARD */
    const uint8_t next = app_scroll_index(st->acct_idx, v->count, d_dial, trig_a);
    if (next != st->acct_idx) {
        st->acct_idx = next;
        sfx_play(0u, 100u);
    }
    if (trig_b || trig_d) {
        st->menu_sel = 0u;
        st->mode = TOTP_M_MENU;
        sfx_play(0u, 100u);
    }
    if (trig_c) {
        totp_app_exit(c, obj);
    }
}

__attribute__((noinline))
static void totp_app_draw(const EcoConfig *c) {
    uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
    if (fb == 0) return;
    TotpUiState *st = totp_state(c);
    EcoTotpVault *v = (EcoTotpVault *)(uintptr_t)st->vault_ptr;
    if (v == 0) return;

    const uint16_t C_BG     = 0x0842u;
    const uint16_t C_CARD   = 0x10A4u;
    const uint16_t C_RIM    = 0x29AAu;
    const uint16_t C_MINT   = 0x07F3u;
    const uint16_t C_AMBER  = 0xFD60u;
    const uint16_t C_CORAL  = 0xF9A6u;
    const uint16_t C_CYAN   = 0x2D7Fu;
    const uint16_t C_MUTED  = 0x8430u;
    const uint16_t C_WHITE  = 0xFFFFu;

    eco_fb_rectfill(fb, 0, 0, 127, 127, C_BG);
    eco_fb_rectfill(fb, 0, 0, 127, 15, C_CARD);
    eco_fb_rectfill(fb, 0, 15, 127, 15, C_RIM);
    eco_fb_text(fb, 5, 5, C_MINT, 1u, "ECO 2FA VAULT");
    if (st->mode == TOTP_M_ERROR) {
        eco_fb_text(fb, 9, 44, C_CORAL, 1u, "VAULT ERROR");
        eco_fb_text(fb, 9, 64, C_WHITE, 1u, "CHECK BACKUP");
        eco_fb_text(fb, 9, 99, C_MUTED, 1u, "C BACK");
        return;
    }
    if (st->mode == TOTP_M_PIN_LOCK) eco_fb_text(fb, 98, 5, C_AMBER, 1u, "LOCK");
    else if (st->mode == TOTP_M_SET_PIN) eco_fb_text(fb, 98, 5, C_AMBER, 1u, "PIN");
    else eco_fb_text(fb, 98, 5, v->pin_enabled ? C_CYAN : C_MINT, 1u, v->pin_enabled ? "OPEN" : "FREE");

    /* PIN LOCK or SET PIN screen */
    if (st->mode == TOTP_M_PIN_LOCK || st->mode == TOTP_M_SET_PIN) {
        const uint8_t *p = (st->mode == TOTP_M_SET_PIN) ? st->new_pin : st->pin;
        eco_fb_text(fb, 14, 24, C_WHITE, 1u, (st->mode == TOTP_M_SET_PIN) ? "SET NEW 4-PIN" : "ENTER VAULT PIN");
        eco_fb_text(fb, 14, 33, C_MUTED, 1u, "DIAL/A:NUM  B:OK");
        for (uint32_t i = 0u; i < 4u; ++i) {
            int32_t bx = 10 + (int32_t)i * 28;
            uint32_t active = (i == st->pin_pos);
            eco_fb_rectfill(fb, bx, 48, bx + 22, 82, C_CARD);
            eco_fb_rect(fb, bx, 48, bx + 22, 82, active ? C_MINT : C_RIM);
            if (active) eco_fb_rect(fb, bx + 1, 49, bx + 21, 81, C_MINT);
            char dbuf[2];
            dbuf[0] = (char)('0' + (p[i] % 10u));
            dbuf[1] = '\0';
            eco_fb_text(fb, bx + 6, 56, active ? C_WHITE : C_CYAN, 3u, dbuf);
        }
        if (st->err_timer > 0u) {
            eco_fb_rectfill(fb, 14, 92, 113, 106, C_CORAL);
            eco_fb_text(fb, 28, 97, C_BG, 1u, "WRONG PIN!");
        } else {
            eco_fb_text(fb, 14, 94, C_MUTED, 1u, "AIR-GAPPED SHA-1");
            eco_fb_text(fb, 14, 104, C_MUTED, 1u, "FLASH 0XD20000");
        }
        eco_fb_text(fb, 12, 118, C_RIM, 1u, "C:BACK   B:NEXT");
        return;
    }

    /* ADD ACCOUNT: LABEL */
    if (st->mode == TOTP_M_ADD_LABEL || st->mode == TOTP_M_RENAME) {
        const uint32_t rename = st->mode == TOTP_M_RENAME;
        eco_fb_text(fb, 8, 22, C_CYAN, 1u, rename ? "RENAME ACCOUNT" : "ADD 1/2: LABEL");
        eco_fb_rectfill(fb, 8, 34, 119, 52, C_CARD);
        eco_fb_rect(fb, 8, 34, 119, 52, C_MINT);
        for (uint32_t slot = 0u; slot < 10u; ++slot) {
            int32_t x = 14 + (int32_t)slot * 10;
            char glyph[2] = {slot < st->lbl_len ? st->lbl_buf[slot] : '.', '\0'};
            eco_fb_text(fb, x, 40, slot < st->lbl_len ? C_WHITE : C_MUTED, 1u, glyph);
            if (slot == st->lbl_pos) eco_fb_rectfill(fb, x, 47, x + 4, 48, C_AMBER);
        }
        eco_fb_rectfill(fb, 46, 62, 82, 88, C_CARD);
        eco_fb_rect(fb, 46, 62, 82, 88, C_AMBER);
        if (st->char_idx >= 37u) {
            eco_fb_text(fb, 51, 72, C_MINT, 1u, st->char_idx == 37u ? "SPACE" : "DELETE");
        } else {
            char cbuf[2] = {totp_lbl_char(st->char_idx), '\0'};
            eco_fb_text(fb, 60, 68, C_WHITE, 3u, cbuf);
        }
        eco_fb_text(fb, 6, 92, C_MUTED, 1u, "DIAL:LETTER  A:MOVE");
        eco_fb_text(fb, 6, 103, C_WHITE, 1u, rename ? "B:SET  CLICK:SAVE" : "B:SET  CLICK:NEXT");
        eco_fb_text(fb, 6, 116, C_MUTED, 1u, st->err_timer ? "ENTER A NAME" : (rename ? "C:CANCEL" : "C:BACKSPACE"));
        return;
    }

    /* ADD ACCOUNT: REAL BASE32 SECRET */
    if (st->mode == TOTP_M_ADD_B32) {
        eco_fb_text(fb, 6, 22, C_CYAN, 1u, "ADD 2/2: BASE32 KEY");
        eco_fb_rectfill(fb, 6, 32, 121, 56, C_CARD);
        eco_fb_rect(fb, 6, 32, 121, 56, C_MINT);
        /* Show up to 2 lines of 16 Base32 chars */
        char line1[17], line2[17];
        for (uint32_t i = 0u; i < 16u; ++i) {
            line1[i] = (i < st->b32_len) ? st->b32_buf[i] : '\0';
            line2[i] = (i + 16u < st->b32_len) ? st->b32_buf[i + 16u] : '\0';
        }
        line1[16] = '\0'; line2[16] = '\0';
        eco_fb_text(fb, 10, 36, C_WHITE, 1u, line1);
        eco_fb_text(fb, 10, 46, C_WHITE, 1u, line2);

        /* Live decoded bit count */
        uint8_t tmp_d[20];
        uint32_t dbytes = eco_base32_decode(st->b32_buf, st->b32_len, tmp_d, 20u);
        for (uint32_t i = 0u; i < 20u; ++i) tmp_d[i] = 0u;
        char binfo[16];
        uint32_t bits = dbytes * 8u;
        binfo[0] = (char)('0' + (bits / 100u) % 10u);
        binfo[1] = (char)('0' + (bits / 10u) % 10u);
        binfo[2] = (char)('0' + (bits % 10u));
        binfo[3] = 'B'; binfo[4] = 'I'; binfo[5] = 'T'; binfo[6] = '\0';
        eco_fb_text(fb, 8, 66, (dbytes > 0u) ? C_MINT : C_MUTED, 1u, binfo);

        /* Wheel box */
        eco_fb_rectfill(fb, 52, 62, 118, 88, C_CARD);
        eco_fb_rect(fb, 52, 62, 118, 88, C_AMBER);
        if (st->char_idx == 32u) {
            eco_fb_text(fb, 60, 71, C_MINT, 2u, "SAVE");
        } else {
            char cbuf[2];
            cbuf[0] = totp_b32_char(st->char_idx); cbuf[1] = '\0';
            eco_fb_text(fb, 80, 68, C_WHITE, 3u, cbuf);
        }
        if (st->err_timer > 0u) {
            eco_fb_text(fb, 8, 96, C_CORAL, 1u, "NEED >=2 B32 CHARS");
        } else {
            eco_fb_text(fb, 6, 96, C_MUTED, 1u, "A-Z 2-7 RFC4648");
        }
        eco_fb_text(fb, 6, 108, C_MUTED, 1u, "B:ADD  CLICK:SAVE");
        eco_fb_text(fb, 6, 118, C_RIM, 1u, "C:BACKSPACE");
        return;
    }

    /* VAULT ACTIONS MENU and UTC offset picker. */
    if (st->mode == TOTP_M_MENU || st->mode == TOTP_M_TIMEZONE) {
        uint32_t timezone = st->mode == TOTP_M_TIMEZONE;
        int32_t offset = timezone ? st->pending_utc : v->utc_off;
        uint32_t hours = (uint32_t)(offset < 0 ? -offset : offset);
        char tzbuf[7];
        tzbuf[0] = 'U'; tzbuf[1] = 'T'; tzbuf[2] = 'C'; tzbuf[6] = '\0';
        tzbuf[3] = offset < 0 ? '-' : '+';
        tzbuf[4] = (char)('0' + (hours / 10u));
        tzbuf[5] = (char)('0' + (hours % 10u));
        if (timezone) {
            eco_fb_text(fb, 8, 22, C_CYAN, 1u, "TIME ZONE");
            eco_fb_text(fb, 26, 52, C_WHITE, 2u, tzbuf);
            eco_fb_text(fb, 8, 94, C_MUTED, 1u, "DIAL/A:OFFSET");
            eco_fb_text(fb, 8, 115, C_WHITE, 1u, "B:SAVE    C:CANCEL");
            return;
        }
        eco_fb_text(fb, 8, 21, C_CYAN, 1u, "VAULT SETTINGS");

        const char *labels[6];
        labels[0] = "+ ADD BASE32 KEY";
        labels[1] = "- DELETE CURRENT";
        labels[2] = v->pin_enabled ? "PIN LOCK: ON" : "PIN LOCK: OFF";
        labels[3] = "CHANGE 4-PIN";
        labels[4] = tzbuf;
        labels[5] = v->count ? "RENAME CURRENT" : "NO NAME TO EDIT";

        for (uint32_t i = 0u; i < 6u; ++i) {
            int32_t ry = 32 + (int32_t)i * 14;
            uint32_t sel = (i == st->menu_sel);
            eco_fb_rectfill(fb, 6, ry, 121, ry + 11, sel ? C_RIM : C_CARD);
            if (sel) eco_fb_rect(fb, 6, ry, 121, ry + 11, C_MINT);
            eco_fb_text(fb, 12, ry + 3, sel ? C_WHITE : C_MUTED, 1u, labels[i]);
        }
        eco_fb_text(fb, 8, 118, C_RIM, 1u, "B:SELECT   C:BACK");
        return;
    }

    /* LIVE TOTP DASHBOARD */
    if (v->count == 0u) {
        eco_fb_rectfill(fb, 8, 28, 119, 90, C_CARD);
        eco_fb_rect(fb, 8, 28, 119, 90, C_RIM);
        eco_fb_text(fb, 18, 44, C_AMBER, 1u, "NO 2FA ACCOUNTS");
        eco_fb_text(fb, 16, 62, C_WHITE, 1u, "PRESS B TO ADD");
        eco_fb_text(fb, 16, 72, C_MUTED, 1u, "A REAL BASE32 KEY");
        eco_fb_text(fb, 8, 116, C_RIM, 1u, "B:MENU   C:EXIT");
        return;
    }

    uint16_t rn[6];
    uint32_t unix_sec = 0u;
    uint32_t valid = 0u;
    if (c->fn_rtc_read && c->reg_rtc_now) {
        ((rtc_read_fn)c->fn_rtc_read)((void *)(uintptr_t)c->reg_rtc_now);
        const volatile uint16_t *rp = reg16(c->reg_rtc_now);
        for (uint32_t i = 0; i < 6u; ++i) rn[i] = rp[i];
        valid = eco_civil_to_unix(rn[0], rn[1], rn[2], rn[3], rn[4], rn[5], v->utc_off, &unix_sec);
    }
    if (!valid) {
        eco_fb_text(fb, 10, 50, C_CORAL, 1u, "CHECK DATE AND TIME");
        eco_fb_text(fb, 10, 90, C_MUTED, 1u, "C BACK");
        return;
    }
    uint32_t rem_sec = 30u - (unix_sec % 30u);

    uint32_t idx = (st->acct_idx < v->count) ? st->acct_idx : 0u;
    const EcoTotpEntry *ent = &v->entries[idx];
    uint8_t kstream[20];
    if (v->pin_enabled) totp_pin_kdf(st->pin, 'K', kstream);
    else for (uint32_t i = 0u; i < 20u; ++i) kstream[i] = 0u;

    uint8_t secret[20];
    uint32_t slen = ent->secret_len;
    if (slen > 20u) slen = 20u;
    for (uint32_t i = 0u; i < slen; ++i) {
        secret[i] = (uint8_t)(ent->secret_enc[i] ^ kstream[i]);
    }
    uint32_t code = eco_totp_compute(secret, slen, unix_sec);
    for (uint32_t i = 0u; i < 20u; ++i) { secret[i] = 0u; kstream[i] = 0u; }

    eco_fb_rectfill(fb, 6, 22, 121, 96, C_CARD);
    eco_fb_rect(fb, 6, 22, 121, 96, C_RIM);

    char idx_buf[8];
    idx_buf[0] = (char)('1' + idx);
    idx_buf[1] = '/';
    idx_buf[2] = (char)('0' + v->count);
    idx_buf[3] = '\0';
    const char *label = "ACCOUNT";
    char name[11];
    for (uint32_t i = 0u; i < 10u; ++i) {
        char ch = ent->label[i];
        if (!ch) { name[i] = '\0'; break; }
        name[i] = ch;
        if (ch != ' ') label = name;
    }
    name[10] = '\0';
    eco_fb_text(fb, 12, 28, C_CYAN, 1u, label);
    eco_fb_text(fb, 102, 28, C_MUTED, 1u, idx_buf);

    char cbuf[8];
    uint32_t tmp = code;
    cbuf[6] = (char)('0' + (tmp % 10u)); tmp /= 10u;
    cbuf[5] = (char)('0' + (tmp % 10u)); tmp /= 10u;
    cbuf[4] = (char)('0' + (tmp % 10u)); tmp /= 10u;
    cbuf[3] = ' ';
    cbuf[2] = (char)('0' + (tmp % 10u)); tmp /= 10u;
    cbuf[1] = (char)('0' + (tmp % 10u)); tmp /= 10u;
    cbuf[0] = (char)('0' + (tmp % 10u));
    cbuf[7] = '\0';

    uint16_t code_col = (rem_sec <= 5u) ? C_CORAL : ((rem_sec <= 10u) ? C_AMBER : C_WHITE);
    eco_fb_text(fb, 23, 44, code_col, 3u, cbuf);

    eco_fb_rectfill(fb, 12, 74, 115, 81, C_BG);
    eco_fb_rect(fb, 12, 74, 115, 81, C_RIM);
    int32_t fill_w = (int32_t)((rem_sec * 100u) / 30u);
    if (fill_w > 0) {
        uint16_t bar_col = (rem_sec <= 5u) ? C_CORAL : ((rem_sec <= 10u) ? C_AMBER : C_MINT);
        eco_fb_rectfill(fb, 14, 76, 13 + fill_w, 79, bar_col);
    }

    char tbuf[16];
    tbuf[0]  = (char)('0' + (rn[3] / 10u) % 10u);
    tbuf[1]  = (char)('0' + (rn[3] % 10u));
    tbuf[2]  = ':';
    tbuf[3]  = (char)('0' + (rn[4] / 10u) % 10u);
    tbuf[4]  = (char)('0' + (rn[4] % 10u));
    tbuf[5]  = ':';
    tbuf[6]  = (char)('0' + (rn[5] / 10u) % 10u);
    tbuf[7]  = (char)('0' + (rn[5] % 10u));
    tbuf[8]  = ' '; tbuf[9] = ' ';
    tbuf[10] = (char)('0' + (rem_sec / 10u));
    tbuf[11] = (char)('0' + (rem_sec % 10u));
    tbuf[12] = 'S'; tbuf[13] = '\0';
    eco_fb_text(fb, 12, 86, C_MUTED, 1u, tbuf);

    if (st->msg_timer > 0u) {
        const char *m = (st->msg_code == 1u) ? "SAVED TO FLASH!"
                      : (st->msg_code == 2u) ? "DELETED!"
                      : (st->msg_code == 3u) ? "PIN LOCK ENABLED"
                      : "PIN LOCK OFF";
        eco_fb_text(fb, 10, 104, C_MINT, 1u, m);
    } else {
        char ubuf[8];
        ubuf[0] = 'U'; ubuf[1] = 'T'; ubuf[2] = 'C';
        int32_t uo = (int32_t)v->utc_off;
        ubuf[3] = (uo < 0) ? '-' : '+';
        uint32_t au = (uint32_t)(uo < 0 ? -uo : uo);
        ubuf[4] = (char)('0' + (au / 10u));
        ubuf[5] = (char)('0' + (au % 10u));
        ubuf[6] = '\0';
        eco_fb_text(fb, 8, 104, C_CYAN, 1u, ubuf);
        eco_fb_text(fb, 46, 104, C_MUTED, 1u, "DIAL:NEXT  B:OPT");
    }
    eco_fb_text(fb, 8, 116, C_RIM, 1u, v->pin_enabled ? "C:LOCK & EXIT" : "C:EXIT");
}

#endif /* ECO_TOTP_H */
