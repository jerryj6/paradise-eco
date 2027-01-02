/*
 * Paradise Eco Programs Suite — Sonix SNC73410 Hardware AES-256 Engine (0x40029000)
 *
 * Verified register sequence and byte-reversal order against Capybara's
 * src/emulator/peripherals/crypto.rs (derived from MyLab bootloader AES-256-CTR):
 *   - key regs: 0x1C, 0x20, 0x24, 0x28, 0x40, 0x44, 0x80, 0x84
 *   - key bytes are reversed before writing as 8 LE u32 words
 *   - src/dst 16-byte blocks are byte-reversed by the hardware block
 *   - LENGTH = total_bytes - 16 (0 means 16 bytes)
 *   - CTRL = 1 starts; poll STATUS bit 0 until 0
 *
 * Also provides clean-room AES-256-CTR stream encryption over arbitrary lengths.
 */
#ifndef ECO_HW_AES_H
#define ECO_HW_AES_H

#include <stdint.h>

#define ECO_CRYPTO_BASE   0x40029000u
#define CR_CTRL           (*(volatile uint32_t *)(ECO_CRYPTO_BASE + 0x00u))
#define CR_STATUS         (*(volatile uint32_t *)(ECO_CRYPTO_BASE + 0x04u))
#define CR_SOURCE         (*(volatile uint32_t *)(ECO_CRYPTO_BASE + 0x10u))
#define CR_DEST           (*(volatile uint32_t *)(ECO_CRYPTO_BASE + 0x14u))
#define CR_LENGTH         (*(volatile uint32_t *)(ECO_CRYPTO_BASE + 0x18u))

static void eco_hw_aes256_load_key(const uint8_t key[32]) {
    uint8_t rev[32];
    for (uint32_t i = 0u; i < 32u; ++i) rev[i] = key[31u - i];
    static const uint8_t offs[8] = { 0x1Cu, 0x20u, 0x24u, 0x28u, 0x40u, 0x44u, 0x80u, 0x84u };
    for (uint32_t i = 0u; i < 8u; ++i) {
        uint32_t o = i * 4u;
        uint32_t w = ((uint32_t)rev[o])
                   | ((uint32_t)rev[o + 1u] << 8)
                   | ((uint32_t)rev[o + 2u] << 16)
                   | ((uint32_t)rev[o + 3u] << 24);
        *(volatile uint32_t *)(uintptr_t)(ECO_CRYPTO_BASE + offs[i]) = w;
    }
}

/* Encrypts one 16-byte FIPS 197 block in big-endian byte order using HW engine.
 * Caller provides aligned 16-byte scratch buffers in SRAM (src_sram, dst_sram). */
__attribute__((noinline))
static uint32_t eco_hw_aes256_ecb_block(const uint8_t key[32], const uint8_t in_blk[16],
                                        uint8_t out_blk[16], uint8_t scratch_in[16], uint8_t scratch_out[16]) {
    eco_hw_aes256_load_key(key);
    for (uint32_t i = 0u; i < 16u; ++i) scratch_in[i] = in_blk[15u - i];
    CR_SOURCE = (uint32_t)(uintptr_t)scratch_in;
    CR_DEST   = (uint32_t)(uintptr_t)scratch_out;
    CR_LENGTH = 0u; /* 1 block = 16 bytes -> len - 16 = 0 */
    CR_CTRL   = 1u;
    uint32_t ok = 0u;
    for (uint32_t i = 0u; i < 65536u; ++i) {
        if ((CR_STATUS & 1u) == 0u) { ok = 1u; break; }
    }
    if (!ok) return 0u;
    for (uint32_t i = 0u; i < 16u; ++i) out_blk[i] = scratch_out[15u - i];
    return 1u;
}

/* AES-256-CTR over arbitrary length (in/out may alias). Big-endian 128-bit counter increment. */
__attribute__((noinline))
static uint32_t eco_hw_aes256_ctr_xor(const uint8_t key[32], const uint8_t iv16[16],
                                      const uint8_t *src, uint8_t *dst, uint32_t len,
                                      uint8_t scratch_in[16], uint8_t scratch_out[16]) {
    uint8_t ctr[16];
    uint8_t ks[16];
    for (uint32_t i = 0u; i < 16u; ++i) ctr[i] = iv16[i];
    eco_hw_aes256_load_key(key);
    uint32_t off = 0u;
    while (off < len) {
        for (uint32_t i = 0u; i < 16u; ++i) scratch_in[i] = ctr[15u - i];
        CR_SOURCE = (uint32_t)(uintptr_t)scratch_in;
        CR_DEST   = (uint32_t)(uintptr_t)scratch_out;
        CR_LENGTH = 0u;
        CR_CTRL   = 1u;
        uint32_t ok = 0u;
        for (uint32_t i = 0u; i < 65536u; ++i) {
            if ((CR_STATUS & 1u) == 0u) { ok = 1u; break; }
        }
        if (!ok) return 0u;
        for (uint32_t i = 0u; i < 16u; ++i) ks[i] = scratch_out[15u - i];
        uint32_t chunk = len - off;
        if (chunk > 16u) chunk = 16u;
        for (uint32_t i = 0u; i < chunk; ++i) dst[off + i] = (uint8_t)(src[off + i] ^ ks[i]);
        off += chunk;
        for (int32_t c = 15; c >= 0; --c) {
            ctr[c] = (uint8_t)(ctr[c] + 1u);
            if (ctr[c] != 0u) break;
        }
    }
    return 1u;
}

#endif /* ECO_HW_AES_H */
