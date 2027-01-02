/*
 * Paradise Eco Programs Suite — Clean-Room FIPS 180-4 SHA-256 & HMAC-SHA256
 *
 * Shared across TAMAMINE (reference verifier + midstate self-test) and
 * PARACRYPT (FIPS 180-4 / RFC 4231 KATs, CSPRNG conditioning, EtM MAC).
 * Strictly PIC, 0 static mutable globals, 0 LDM/STM, 0 non-SP LDRD/STRD.
 */
#ifndef ECO_SHA256_H
#define ECO_SHA256_H

#include <stdint.h>

static const uint32_t ECO_SHA256_K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline uint32_t eco_rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

static inline uint32_t eco_bswap32(uint32_t x) {
    return ((x & 0x000000FFu) << 24)
         | ((x & 0x0000FF00u) << 8)
         | ((x & 0x00FF0000u) >> 8)
         | ((x & 0xFF000000u) >> 24);
}

__attribute__((noinline))
static void eco_sha256_compress(uint32_t h[8], const uint32_t w_in[16]) {
    uint32_t w[16];
    for (uint32_t i = 0u; i < 16u; ++i) w[i] = w_in[i];
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (uint32_t i = 0u; i < 64u; ++i) {
        uint32_t wi;
        if (i < 16u) {
            wi = w[i];
        } else {
            uint32_t w15 = w[(i + 1u) & 15u];
            uint32_t w2  = w[(i + 14u) & 15u];
            uint32_t s0  = eco_rotr32(w15, 7u) ^ eco_rotr32(w15, 18u) ^ (w15 >> 3);
            uint32_t s1  = eco_rotr32(w2, 17u) ^ eco_rotr32(w2, 19u) ^ (w2 >> 10);
            wi = w[i & 15u] + s0 + w[(i + 9u) & 15u] + s1;
            w[i & 15u] = wi;
        }
        uint32_t S1 = eco_rotr32(e, 6u) ^ eco_rotr32(e, 11u) ^ eco_rotr32(e, 25u);
        uint32_t ch = g ^ (e & (f ^ g));
        uint32_t t1 = hh + S1 + ch + ECO_SHA256_K[i] + wi;
        uint32_t S0 = eco_rotr32(a, 2u) ^ eco_rotr32(a, 13u) ^ eco_rotr32(a, 22u);
        uint32_t mj = (a & b) | (c & (a ^ b));
        uint32_t t2 = S0 + mj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static inline void eco_sha256_init_state(uint32_t h[8]) {
    h[0] = 0x6a09e667u; h[1] = 0xbb67ae85u; h[2] = 0x3c6ef372u; h[3] = 0xa54ff53au;
    h[4] = 0x510e527fu; h[5] = 0x9b05688cu; h[6] = 0x1f83d9abu; h[7] = 0x5be0cd19u;
}

__attribute__((noinline))
static void eco_sha256(const uint8_t *msg, uint32_t len, uint8_t out[32]) {
    uint32_t h[8];
    eco_sha256_init_state(h);
    uint8_t blk[64];
    uint32_t w[16];
    uint32_t pos = 0u;
    while (pos + 64u <= len) {
        for (uint32_t i = 0u; i < 16u; ++i) {
            uint32_t o = pos + i * 4u;
            w[i] = ((uint32_t)msg[o] << 24) | ((uint32_t)msg[o + 1u] << 16)
                 | ((uint32_t)msg[o + 2u] << 8) | ((uint32_t)msg[o + 3u]);
        }
        eco_sha256_compress(h, w);
        pos += 64u;
    }
    uint32_t rem = len - pos;
    for (uint32_t i = 0u; i < 64u; ++i) blk[i] = 0u;
    for (uint32_t i = 0u; i < rem; ++i) blk[i] = msg[pos + i];
    blk[rem] = 0x80u;
    if (rem >= 56u) {
        for (uint32_t i = 0u; i < 16u; ++i) {
            uint32_t o = i * 4u;
            w[i] = ((uint32_t)blk[o] << 24) | ((uint32_t)blk[o + 1u] << 16)
                 | ((uint32_t)blk[o + 2u] << 8) | ((uint32_t)blk[o + 3u]);
        }
        eco_sha256_compress(h, w);
        for (uint32_t i = 0u; i < 64u; ++i) blk[i] = 0u;
    }
    uint32_t bits_lo = len << 3;
    uint32_t bits_hi = len >> 29;
    blk[56] = (uint8_t)(bits_hi >> 24); blk[57] = (uint8_t)(bits_hi >> 16);
    blk[58] = (uint8_t)(bits_hi >> 8);  blk[59] = (uint8_t)(bits_hi);
    blk[60] = (uint8_t)(bits_lo >> 24); blk[61] = (uint8_t)(bits_lo >> 16);
    blk[62] = (uint8_t)(bits_lo >> 8);  blk[63] = (uint8_t)(bits_lo);
    for (uint32_t i = 0u; i < 16u; ++i) {
        uint32_t o = i * 4u;
        w[i] = ((uint32_t)blk[o] << 24) | ((uint32_t)blk[o + 1u] << 16)
             | ((uint32_t)blk[o + 2u] << 8) | ((uint32_t)blk[o + 3u]);
    }
    eco_sha256_compress(h, w);
    for (uint32_t i = 0u; i < 8u; ++i) {
        out[i * 4u + 0u] = (uint8_t)(h[i] >> 24);
        out[i * 4u + 1u] = (uint8_t)(h[i] >> 16);
        out[i * 4u + 2u] = (uint8_t)(h[i] >> 8);
        out[i * 4u + 3u] = (uint8_t)(h[i]);
    }
}

/* Streaming-free HMAC-SHA256 for messages <= 64 bytes (zero heap, tiny stack). */
__attribute__((noinline))
static void eco_hmac_sha256(const uint8_t *key, uint32_t key_len,
                            const uint8_t *msg, uint32_t msg_len, uint8_t out[32]) {
    uint8_t kbuf[64];
    for (uint32_t i = 0u; i < 64u; ++i) kbuf[i] = 0u;
    if (key_len > 64u) eco_sha256(key, key_len, kbuf);
    else for (uint32_t i = 0u; i < key_len; ++i) kbuf[i] = key[i];
    if (msg_len > 64u) msg_len = 64u;
    uint8_t inner[128];
    for (uint32_t i = 0u; i < 64u; ++i) inner[i] = (uint8_t)(kbuf[i] ^ 0x36u);
    for (uint32_t i = 0u; i < msg_len; ++i) inner[64u + i] = msg[i];
    uint8_t ih[32];
    eco_sha256(inner, 64u + msg_len, ih);
    uint8_t outer[96];
    for (uint32_t i = 0u; i < 64u; ++i) outer[i] = (uint8_t)(kbuf[i] ^ 0x5Cu);
    for (uint32_t i = 0u; i < 32u; ++i) outer[64u + i] = ih[i];
    eco_sha256(outer, 96u, out);
}

/* Portable C midstate double-SHA-256 reference for one nonce (big-endian header words).
 * tail[0..2] = BE32 words of bytes 64..75; nonce = BE32 word of bytes 76..79. */
static void eco_sha256d_midstate_one(const uint32_t mid[8], const uint32_t tail[3],
                                     uint32_t nonce_be, uint32_t out_h[8]) {
    uint32_t h1[8];
    for (uint32_t i = 0u; i < 8u; ++i) h1[i] = mid[i];
    uint32_t w1[16];
    w1[0] = tail[0]; w1[1] = tail[1]; w1[2] = tail[2]; w1[3] = nonce_be;
    w1[4] = 0x80000000u;
    for (uint32_t i = 5u; i < 15u; ++i) w1[i] = 0u;
    w1[15] = 640u; /* 80 bytes * 8 bits */
    eco_sha256_compress(h1, w1);

    uint32_t w2[16];
    for (uint32_t i = 0u; i < 8u; ++i) w2[i] = h1[i];
    w2[8] = 0x80000000u;
    for (uint32_t i = 9u; i < 15u; ++i) w2[i] = 0u;
    w2[15] = 256u; /* 32 bytes * 8 bits */
    eco_sha256_init_state(out_h);
    eco_sha256_compress(out_h, w2);
}

#endif /* ECO_SHA256_H */
