/*
 * TAMAMINE — Hand-Assembled ARMv7-M Thumb-2 Bitcoin SHA-256d Kernels (v5)
 *
 * Optimization Ladder (all verified vs hashlib + Genesis #0/#1/#170 + fuzzing):
 *   - v0_naive    (C -Os) : Full 80B double-SHA-256 (3 compressions)
 *   - v1_midstate (C -Os) : Midstate precomp (2 compressions)
 *   - v2_loop     (ASM)   : Compact Thumb-2 loop + PC-relative K[64]
 *   - v3_ldrk     (ASM)   : Unrolled + sparse + R0..2 skip + early60 + LDR K[i]
 *   - v4_movw     (ASM)   : Unrolled + sparse + MOVW/MOVT K[i] + r12(b^c) + early60
 *   - tamamine_mine_batch (v5 PRODUCTION):
 *       * Stack-cached K[64] (copied once/batch -> 16-bit Thumb-16 `ldr r1, [sp, #imm]`!)
 *       * Precomputed Block-1 Round 3 collapse (2 ADDs instead of 20 insns!)
 *       * Precomputed w19_const = s1(w17) + s0(0x80000000) (saves 6 insns/nonce!)
 *       * Pre-folded B1 K[4]/K[15] & B2 K[8]/K[15] in stack K-cache
 *       * Dead W-store elimination on B1 r62..63 and B2 r59..60
 *       * Sparse Block-1 (W[16..30]) & Block-2 (W[16..23]) zero-folding
 *       * Early-out at Block-2 Round 60 (H[7] = IV[7] + e_61; skips r61..63 + 7 adds!)
 *       * Zero literal-pool refs, 0 LDM/STM, 0 non-SP LDRD/STRD, 100% SRAM-copy safe!
 *
 * TamaJobCtx layout (120 bytes):
 *   +0x00 (32 B): state_r3[8]      (a..h after Block-1 rounds 0..2)
 *   +0x20 (32 B): mid[8]           (midstate after header bytes 0..63)
 *   +0x40 (12 B): tail[3]          (BE32 header bytes 64..75)
 *   +0x4C ( 4 B): w16_const        (tail[0] + s0(tail[1]))
 *   +0x50 ( 4 B): w17_const        (tail[1] + s0(tail[2]) + s1(640))
 *   +0x54 ( 4 B): target_h7_le     (early-reject threshold for hash_le[7])
 *   +0x58 ( 4 B): best_h7_le       (best hash_le[7] seen)
 *   +0x5C ( 4 B): found_flag       (set to 1 on candidate hit)
 *   +0x60 ( 4 B): found_nonce_le   (nonce_le of candidate hit)
 *   +0x64 ( 4 B): found_h7_le      (hash_le[7] of candidate hit)
 *   +0x68 ( 4 B): w19_const        (s1(w17_const) + s0(0x80000000))
 *   +0x6C ( 4 B): r3_e4_const      (d_3 + h_3 + S1(e_3) + Ch(e_3,f_3,g_3) + K[3])
 *   +0x70 ( 4 B): r3_a4_const      (t1_c3 + S0(a_3) + Maj(a_3,b_3,c_3))
 *   +0x74 ( 4 B): _reserved
 */

    .syntax unified
    .cpu cortex-m3
    .thumb

.macro LOAD_K reg, val
    movw \reg, #:lower16:\val
    movt \reg, #:upper16:\val
.endm

.macro ADD_H_S1 dst, h, e, tmp
    eor.w \tmp, \e, \e, ror #14
    eor.w \tmp, \e, \tmp, ror #5
    add.w \dst, \h, \tmp, ror #6
.endm

.macro ADD_CH dst, e, f, g, tmp
    eor.w \tmp, \f, \g
    and.w \tmp, \tmp, \e
    eor.w \tmp, \tmp, \g
    add.w \dst, \dst, \tmp
.endm

.macro ROUND_BODY_FINISH a, b, c, d, e, f, g, h, t1, t2, t3
    add.w \d, \d, \t1
    eor.w \t2, \a, \a, ror #9
    eor.w \t2, \a, \t2, ror #11
    eor.w \t3, \a, \b
    and.w \t3, \t3, \c
    and.w \h, \a, \b
    orr.w \h, \h, \t3
    add.w \h, \h, \t2, ror #2
    add.w \h, \t1, \h
.endm

/* ---- Stack-cached K[64] macros (K base at [sp, #KBASE]) ---- */
.set KBASE, 84

/* General schedule; if store_w == 0 skips final dead `str`! */
.macro SCHED_FULL_OPT s, store_w=1
    ldr    r2, [sp, #(((\s + 1) & 15) * 4)]
    lsrs   r3, r2, #3
    eor.w  r3, r3, r2, ror #7
    eor.w  r3, r3, r2, ror #18
    ldr    r2, [sp, #(((\s + 14) & 15) * 4)]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    add.w  r0, r0, r3
    ldr    r2, [sp, #(((\s + 9) & 15) * 4)]
    add.w  r0, r0, r2
    ldr    r2, [sp, #((\s & 15) * 4)]
    add.w  r0, r0, r2
  .if \store_w
    str    r0, [sp, #((\s & 15) * 4)]
  .endif
.endm

/* Stack-K round: W already in r0; k_off = byte offset from sp to pre-cached K word */
.macro RK_WREG a, b, c, d, e, f, g, h, k_off
    ldr    r1, [sp, #\k_off]      @ 16-bit Thumb-16 (2 B, 0 flash wait!)
    add.w  r0, r0, r1
    ADD_H_S1 r1, \h, \e, r2
    add.w  r0, r0, r1
    ADD_CH r0, \e, \f, \g, r2
    ROUND_BODY_FINISH \a, \b, \c, \d, \e, \f, \g, \h, r0, r1, r2
.endm

/* Stack-K round with W == 0 (skips W completely!) */
.macro RK_W0 a, b, c, d, e, f, g, h, k_off
    ldr    r0, [sp, #\k_off]      @ 16-bit Thumb-16!
    ADD_H_S1 r1, \h, \e, r2
    add.w  r0, r0, r1
    ADD_CH r0, \e, \f, \g, r2
    ROUND_BODY_FINISH \a, \b, \c, \d, \e, \f, \g, \h, r0, r1, r2
.endm

/* Stack-K round with W loaded from [sp, #slot*4] */
.macro RK_WSP a, b, c, d, e, f, g, h, slot, idx
    ldr    r0, [sp, #(\slot * 4)]
    RK_WREG \a, \b, \c, \d, \e, \f, \g, \h, (KBASE + \idx * 4)
.endm

/* Stack-K round with schedule (skips dead store when store_w == 0) */
.macro RK_SCHED a, b, c, d, e, f, g, h, idx, store_w=1
    SCHED_FULL_OPT \idx, \store_w
    RK_WREG \a, \b, \c, \d, \e, \f, \g, \h, (KBASE + \idx * 4)
.endm

/* Final early-exit round 60 (skips S0/Maj/dead W store -> r0 = e_61 == h_64!) */
.macro RK_EARLY60 a, b, c, d, e, f, g, h, idx
    SCHED_FULL_OPT \idx, 0
    ldr    r1, [sp, #(KBASE + \idx * 4)]
    add.w  r0, r0, r1
    ADD_H_S1 r1, \h, \e, r2
    add.w  r0, r0, r1
    ADD_CH r0, \e, \f, \g, r2
    add.w  r0, \d, r0
.endm

/* Sparse Block-1 helpers */
.macro S1_COMPUTE_W18
    ldr    r2, [sp, #(3 * 4)]     @ nonce_be
    lsrs   r3, r2, #3
    eor.w  r3, r3, r2, ror #7
    eor.w  r3, r3, r2, ror #18
    ldr    r2, [sp, #(0 * 4)]     @ W[16]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    add.w  r0, r0, r3
    ldr    r2, [sp, #(2 * 4)]     @ tail[2]
    add.w  r0, r0, r2
    str    r0, [sp, #(2 * 4)]     @ slot 2 = W[18]
.endm

.macro S1_COMPUTE_W19_FAST
    @ W[19] = nonce_be + w19_const (saves 6 insns/nonce!)
    ldr    r0, [sp, #(3 * 4)]     @ nonce_be
    ldr    r2, [sp, #356]         @ cached w19_const!
    add.w  r0, r0, r2
    str    r0, [sp, #(3 * 4)]     @ slot 3 = W[19]
.endm

.macro S1_COMPUTE_W20
    ldr    r2, [sp, #(2 * 4)]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    add.w  r0, r0, #0x80000000
    str    r0, [sp, #(4 * 4)]
.endm

.macro S1_COMPUTE_S1_ONLY src_slot, dst_slot
    ldr    r2, [sp, #(\src_slot * 4)]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    str    r0, [sp, #(\dst_slot * 4)]
.endm

.macro S1_COMPUTE_ADD_S1 add_slot, src_slot, dst_slot
    ldr    r2, [sp, #(\src_slot * 4)]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    ldr    r2, [sp, #(\add_slot * 4)]
    add.w  r0, r0, r2
    str    r0, [sp, #(\dst_slot * 4)]
.endm

.macro S1_COMPUTE_W30
    S1_COMPUTE_ADD_S1 7, 12, 14
    ldr    r2, [sp, #360]         @ cached s0(640) = 0x00A00055
    add.w  r0, r0, r2
    str    r0, [sp, #(14 * 4)]
.endm

/* Sparse Block-2 helpers */
.macro B2_SPARSE_W16
    ldr    r2, [sp, #(1 * 4)]
    lsrs   r3, r2, #3
    eor.w  r3, r3, r2, ror #7
    eor.w  r3, r3, r2, ror #18
    ldr    r2, [sp, #(0 * 4)]
    add.w  r0, r2, r3
    str    r0, [sp, #(0 * 4)]
.endm

.macro B2_SPARSE_W17
    ldr    r2, [sp, #(2 * 4)]
    lsrs   r3, r2, #3
    eor.w  r3, r3, r2, ror #7
    eor.w  r3, r3, r2, ror #18
    add.w  r0, r3, #0x00A00000    @ s1(256) fits Thumb-2 modified immediate!
    ldr    r2, [sp, #(1 * 4)]
    add.w  r0, r0, r2
    str    r0, [sp, #(1 * 4)]
.endm

.macro B2_SPARSE_W18_22 dst_slot, s0_slot, s1_slot
    ldr    r2, [sp, #(\s0_slot * 4)]
    lsrs   r3, r2, #3
    eor.w  r3, r3, r2, ror #7
    eor.w  r3, r3, r2, ror #18
    ldr    r2, [sp, #(\s1_slot * 4)]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    add.w  r0, r0, r3
    ldr    r2, [sp, #(\dst_slot * 4)]
    add.w  r0, r0, r2
    str    r0, [sp, #(\dst_slot * 4)]
.endm

.macro B2_SPARSE_W23
    ldr    r2, [sp, #(5 * 4)]
    lsrs   r0, r2, #10
    eor.w  r0, r0, r2, ror #17
    eor.w  r0, r0, r2, ror #19
    ldr    r3, [sp, #364]         @ cached s0(0x80000000) = 0x11002000
    add.w  r0, r0, r3
    ldr    r2, [sp, #(7 * 4)]
    add.w  r0, r0, r2
    ldr    r2, [sp, #(0 * 4)]
    add.w  r0, r0, r2
    str    r0, [sp, #(7 * 4)]
.endm

/* Store 1 constant word into stack K-cache using MOVW/MOVT (runs ONCE per batch!) */
.macro CACHE_K idx, val
    LOAD_K r2, \val
    str    r2, [sp, #(KBASE + \idx * 4)]
.endm

/* =========================================================================
 * PRODUCTION v5: Stack-Cached K[64] + Round-3 Collapse + w19_const + Early-60
 *
 * uint32_t tamamine_mine_batch(TamaJobCtx *ctx, uint32_t nonce_start_le, uint32_t count);
 *   0 literal-pool refs, 0 LDM/STM, 0 non-SP LDRD/STRD, 0 external calls.
 *   100% self-contained & SRAM-relocatable!
 * ========================================================================= */
    .section .text.tamamine_batch, "ax", %progbits
    .balign 4
    .global tamamine_mine_batch
    .type tamamine_mine_batch, %function
    .thumb_func
tamamine_mine_batch:
    push   {r4-r11, lr}
    sub    sp, sp, #376           @ [0..63]=W[16], [64..83]=ctx/nonce/cnt/scan/th7,
                                  @ [84..339]=K[64], [340..355]=folded K1_4/15,K2_8/15,
                                  @ [356]=w19_const, [360]=s0(640), [364]=s0(0x80000000),
                                  @ [368]=r3_e4_const, [372]=r3_a4_const
    str    r0, [sp, #64]
    str    r1, [sp, #68]
    str    r2, [sp, #72]
    movs   r3, #0
    str    r3, [sp, #76]
    cmp    r2, #0
    beq    .Lv5_done

    ldr    r3, [r0, #0x54]
    str    r3, [sp, #80]
    ldr    r3, [r0, #0x68]
    str    r3, [sp, #356]
    LOAD_K r3, 0x00A00055
    str    r3, [sp, #360]
    LOAD_K r3, 0x11002000
    str    r3, [sp, #364]
    ldr    r3, [r0, #0x6C]
    str    r3, [sp, #368]
    ldr    r3, [r0, #0x70]
    str    r3, [sp, #372]

    @ Populate stack K-cache ONCE per batch (amortized over 2048+ nonces!)
    CACHE_K  0, 0x428a2f98
    CACHE_K  1, 0x71374491
    CACHE_K  2, 0xb5c0fbcf
    CACHE_K  3, 0xe9b5dba5
    CACHE_K  4, 0x3956c25b
    CACHE_K  5, 0x59f111f1
    CACHE_K  6, 0x923f82a4
    CACHE_K  7, 0xab1c5ed5
    CACHE_K  8, 0xd807aa98
    CACHE_K  9, 0x12835b01
    CACHE_K 10, 0x243185be
    CACHE_K 11, 0x550c7dc3
    CACHE_K 12, 0x72be5d74
    CACHE_K 13, 0x80deb1fe
    CACHE_K 14, 0x9bdc06a7
    CACHE_K 15, 0xc19bf174
    CACHE_K 16, 0xe49b69c1
    CACHE_K 17, 0xefbe4786
    CACHE_K 18, 0x0fc19dc6
    CACHE_K 19, 0x240ca1cc
    CACHE_K 20, 0x2de92c6f
    CACHE_K 21, 0x4a7484aa
    CACHE_K 22, 0x5cb0a9dc
    CACHE_K 23, 0x76f988da
    CACHE_K 24, 0x983e5152
    CACHE_K 25, 0xa831c66d
    CACHE_K 26, 0xb00327c8
    CACHE_K 27, 0xbf597fc7
    CACHE_K 28, 0xc6e00bf3
    CACHE_K 29, 0xd5a79147
    CACHE_K 30, 0x06ca6351
    CACHE_K 31, 0x14292967
    CACHE_K 32, 0x27b70a85
    CACHE_K 33, 0x2e1b2138
    CACHE_K 34, 0x4d2c6dfc
    CACHE_K 35, 0x53380d13
    CACHE_K 36, 0x650a7354
    CACHE_K 37, 0x766a0abb
    CACHE_K 38, 0x81c2c92e
    CACHE_K 39, 0x92722c85
    CACHE_K 40, 0xa2bfe8a1
    CACHE_K 41, 0xa81a664b
    CACHE_K 42, 0xc24b8b70
    CACHE_K 43, 0xc76c51a3
    CACHE_K 44, 0xd192e819
    CACHE_K 45, 0xd6990624
    CACHE_K 46, 0xf40e3585
    CACHE_K 47, 0x106aa070
    CACHE_K 48, 0x19a4c116
    CACHE_K 49, 0x1e376c08
    CACHE_K 50, 0x2748774c
    CACHE_K 51, 0x34b0bcb5
    CACHE_K 52, 0x391c0cb3
    CACHE_K 53, 0x4ed8aa4a
    CACHE_K 54, 0x5b9cca4f
    CACHE_K 55, 0x682e6ff3
    CACHE_K 56, 0x748f82ee
    CACHE_K 57, 0x78a5636f
    CACHE_K 58, 0x84c87814
    CACHE_K 59, 0x8cc70208
    CACHE_K 60, 0x90befffa
    CACHE_K 61, 0xa4506ceb
    CACHE_K 62, 0xbef9a3f7
    CACHE_K 63, 0xc67178f2
    @ Pre-folded constants for sparse W=0x80000000 / W=640 / W=256 rounds
    LOAD_K r2, 0xB956C25B
    str    r2, [sp, #340]         @ B1 K[4] + 0x80000000
    LOAD_K r2, 0xC19BF3F4
    str    r2, [sp, #344]         @ B1 K[15] + 640
    LOAD_K r2, 0x5807AA98
    str    r2, [sp, #348]         @ B2 K[8] + 0x80000000
    LOAD_K r2, 0xC19BF274
    str    r2, [sp, #352]         @ B2 K[15] + 256

    .balign 4
.Lv5_loop:
    ldr    r0, [sp, #64]
    ldr    r1, [sp, #68]
    rev    r1, r1                 @ nonce_be
    ldr    r2, [r0, #0x4C]
    str    r2, [sp, #0]           @ w16_const
    ldr    r2, [r0, #0x50]
    str    r2, [sp, #4]           @ w17_const
    ldr    r2, [r0, #0x48]
    str    r2, [sp, #8]           @ tail[2]
    str    r1, [sp, #12]          @ nonce_be
    mov.w  r2, #0x80000000
    str    r2, [sp, #16]
    mov.w  r2, #640
    str    r2, [sp, #60]

    @ Load state_r3[0..7] into r4..r11 (note: skip r7=d_3 and r11=h_3 since Round 3 is collapsed!)
    ldr    r4,  [r0, #0x00]       @ a_3
    ldr    r5,  [r0, #0x04]       @ b_3
    ldr    r6,  [r0, #0x08]       @ c_3
    ldr    r8,  [r0, #0x10]       @ e_3
    ldr    r9,  [r0, #0x14]       @ f_3
    ldr    r10, [r0, #0x18]       @ g_3

    @ ROUND 3 COLLAPSED: only 2 ADDs!! (e_4 -> r7, a_4 -> r11)
    ldr    r2, [sp, #368]
    add.w  r7, r2, r1             @ e_4 = r3_e4_const + nonce_be
    ldr    r2, [sp, #372]
    add.w  r11, r2, r1            @ a_4 = r3_a4_const + nonce_be

    @ Block 1 Rounds 4..15 (W[4]=0x80000000 folded, 5..14=0, W[15]=640 folded!)
    RK_W0  r11,r4,r5,r6,r7,r8,r9,r10,     340
    RK_W0  r10,r11,r4,r5,r6,r7,r8,r9,     (KBASE +  5 * 4)
    RK_W0  r9,r10,r11,r4,r5,r6,r7,r8,     (KBASE +  6 * 4)
    RK_W0  r8,r9,r10,r11,r4,r5,r6,r7,     (KBASE +  7 * 4)
    RK_W0  r7,r8,r9,r10,r11,r4,r5,r6,     (KBASE +  8 * 4)
    RK_W0  r6,r7,r8,r9,r10,r11,r4,r5,     (KBASE +  9 * 4)
    RK_W0  r5,r6,r7,r8,r9,r10,r11,r4,     (KBASE + 10 * 4)
    RK_W0  r4,r5,r6,r7,r8,r9,r10,r11,     (KBASE + 11 * 4)
    RK_W0  r11,r4,r5,r6,r7,r8,r9,r10,     (KBASE + 12 * 4)
    RK_W0  r10,r11,r4,r5,r6,r7,r8,r9,     (KBASE + 13 * 4)
    RK_W0  r9,r10,r11,r4,r5,r6,r7,r8,     (KBASE + 14 * 4)
    RK_W0  r8,r9,r10,r11,r4,r5,r6,r7,     344

    @ Block 1 Rounds 16..30 (sparse + precomputed w19_const + cached s0(640)!)
    RK_WSP r7,r8,r9,r10,r11,r4,r5,r6,   0, 16
    RK_WSP r6,r7,r8,r9,r10,r11,r4,r5,   1, 17
    S1_COMPUTE_W18
    RK_WREG r5,r6,r7,r8,r9,r10,r11,r4,    (KBASE + 18 * 4)
    S1_COMPUTE_W19_FAST
    RK_WREG r4,r5,r6,r7,r8,r9,r10,r11,    (KBASE + 19 * 4)
    S1_COMPUTE_W20
    RK_WREG r11,r4,r5,r6,r7,r8,r9,r10,    (KBASE + 20 * 4)
    S1_COMPUTE_S1_ONLY 3, 5
    RK_WREG r10,r11,r4,r5,r6,r7,r8,r9,    (KBASE + 21 * 4)
    S1_COMPUTE_ADD_S1 15, 4, 6
    RK_WREG r9,r10,r11,r4,r5,r6,r7,r8,    (KBASE + 22 * 4)
    S1_COMPUTE_ADD_S1 0, 5, 7
    RK_WREG r8,r9,r10,r11,r4,r5,r6,r7,    (KBASE + 23 * 4)
    S1_COMPUTE_ADD_S1 1, 6, 8
    RK_WREG r7,r8,r9,r10,r11,r4,r5,r6,    (KBASE + 24 * 4)
    S1_COMPUTE_ADD_S1 2, 7, 9
    RK_WREG r6,r7,r8,r9,r10,r11,r4,r5,    (KBASE + 25 * 4)
    S1_COMPUTE_ADD_S1 3, 8, 10
    RK_WREG r5,r6,r7,r8,r9,r10,r11,r4,    (KBASE + 26 * 4)
    S1_COMPUTE_ADD_S1 4, 9, 11
    RK_WREG r4,r5,r6,r7,r8,r9,r10,r11,    (KBASE + 27 * 4)
    S1_COMPUTE_ADD_S1 5, 10, 12
    RK_WREG r11,r4,r5,r6,r7,r8,r9,r10,    (KBASE + 28 * 4)
    S1_COMPUTE_ADD_S1 6, 11, 13
    RK_WREG r10,r11,r4,r5,r6,r7,r8,r9,    (KBASE + 29 * 4)
    S1_COMPUTE_W30
    RK_WREG r9,r10,r11,r4,r5,r6,r7,r8,    (KBASE + 30 * 4)

    @ Block 1 Rounds 31..63 (skip dead W stores on r62..63!)
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   31
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   32
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   33
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   34
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   35
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   36
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   37
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   38
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   39
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   40
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   41
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   42
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   43
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   44
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   45
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   46
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   47
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   48
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   49
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   50
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   51
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   52
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   53
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   54
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   55
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   56
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   57
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   58
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   59
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   60
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   61
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   62, 0
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   63, 0

    @ Add midstate -> H1[0..7] at [sp, #0..#28]
    ldr    r0, [sp, #64]
    ldr    r1, [r0, #0x20]
    adds   r1, r1, r7
    str    r1, [sp, #0]
    ldr    r1, [r0, #0x24]
    adds   r1, r1, r8
    str    r1, [sp, #4]
    ldr    r1, [r0, #0x28]
    adds   r1, r1, r9
    str    r1, [sp, #8]
    ldr    r1, [r0, #0x2C]
    adds   r1, r1, r10
    str    r1, [sp, #12]
    ldr    r1, [r0, #0x30]
    adds   r1, r1, r11
    str    r1, [sp, #16]
    ldr    r1, [r0, #0x34]
    adds   r1, r1, r4
    str    r1, [sp, #20]
    ldr    r1, [r0, #0x38]
    adds   r1, r1, r5
    str    r1, [sp, #24]
    ldr    r1, [r0, #0x3C]
    adds   r1, r1, r6
    str    r1, [sp, #28]
    mov.w  r1, #0x80000000
    str    r1, [sp, #32]
    movs   r1, #0
    str    r1, [sp, #36]
    str    r1, [sp, #40]
    str    r1, [sp, #44]
    str    r1, [sp, #48]
    str    r1, [sp, #52]
    str    r1, [sp, #56]
    mov.w  r1, #256
    str    r1, [sp, #60]

    @ Block 2 IV
    LOAD_K r4,  0x6A09E667
    LOAD_K r5,  0xBB67AE85
    LOAD_K r6,  0x3C6EF372
    LOAD_K r7,  0xA54FF53A
    LOAD_K r8,  0x510E527F
    LOAD_K r9,  0x9B05688C
    LOAD_K r10, 0x1F83D9AB
    LOAD_K r11, 0x5BE0CD19

    RK_WSP r4,r5,r6,r7,r8,r9,r10,r11,   0,  0
    RK_WSP r11,r4,r5,r6,r7,r8,r9,r10,   1,  1
    RK_WSP r10,r11,r4,r5,r6,r7,r8,r9,   2,  2
    RK_WSP r9,r10,r11,r4,r5,r6,r7,r8,   3,  3
    RK_WSP r8,r9,r10,r11,r4,r5,r6,r7,   4,  4
    RK_WSP r7,r8,r9,r10,r11,r4,r5,r6,   5,  5
    RK_WSP r6,r7,r8,r9,r10,r11,r4,r5,   6,  6
    RK_WSP r5,r6,r7,r8,r9,r10,r11,r4,   7,  7
    RK_W0  r4,r5,r6,r7,r8,r9,r10,r11,     348
    RK_W0  r11,r4,r5,r6,r7,r8,r9,r10,     (KBASE +  9 * 4)
    RK_W0  r10,r11,r4,r5,r6,r7,r8,r9,     (KBASE + 10 * 4)
    RK_W0  r9,r10,r11,r4,r5,r6,r7,r8,     (KBASE + 11 * 4)
    RK_W0  r8,r9,r10,r11,r4,r5,r6,r7,     (KBASE + 12 * 4)
    RK_W0  r7,r8,r9,r10,r11,r4,r5,r6,     (KBASE + 13 * 4)
    RK_W0  r6,r7,r8,r9,r10,r11,r4,r5,     (KBASE + 14 * 4)
    RK_W0  r5,r6,r7,r8,r9,r10,r11,r4,     352

    B2_SPARSE_W16
    RK_WREG r4,r5,r6,r7,r8,r9,r10,r11,    (KBASE + 16 * 4)
    B2_SPARSE_W17
    RK_WREG r11,r4,r5,r6,r7,r8,r9,r10,    (KBASE + 17 * 4)
    B2_SPARSE_W18_22 2, 3, 0
    RK_WREG r10,r11,r4,r5,r6,r7,r8,r9,    (KBASE + 18 * 4)
    B2_SPARSE_W18_22 3, 4, 1
    RK_WREG r9,r10,r11,r4,r5,r6,r7,r8,    (KBASE + 19 * 4)
    B2_SPARSE_W18_22 4, 5, 2
    RK_WREG r8,r9,r10,r11,r4,r5,r6,r7,    (KBASE + 20 * 4)
    B2_SPARSE_W18_22 5, 6, 3
    RK_WREG r7,r8,r9,r10,r11,r4,r5,r6,    (KBASE + 21 * 4)
    B2_SPARSE_W18_22 6, 7, 4
    add.w  r0, r0, #256
    str    r0, [sp, #(6 * 4)]
    RK_WREG r6,r7,r8,r9,r10,r11,r4,r5,    (KBASE + 22 * 4)
    B2_SPARSE_W23
    RK_WREG r5,r6,r7,r8,r9,r10,r11,r4,    (KBASE + 23 * 4)

    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   24
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   25
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   26
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   27
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   28
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   29
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   30
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   31
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   32
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   33
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   34
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   35
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   36
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   37
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   38
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   39
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   40
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   41
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   42
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   43
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   44
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   45
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   46
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   47
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   48
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   49
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   50
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   51
    RK_SCHED r8,r9,r10,r11,r4,r5,r6,r7,   52
    RK_SCHED r7,r8,r9,r10,r11,r4,r5,r6,   53
    RK_SCHED r6,r7,r8,r9,r10,r11,r4,r5,   54
    RK_SCHED r5,r6,r7,r8,r9,r10,r11,r4,   55
    RK_SCHED r4,r5,r6,r7,r8,r9,r10,r11,   56
    RK_SCHED r11,r4,r5,r6,r7,r8,r9,r10,   57
    RK_SCHED r10,r11,r4,r5,r6,r7,r8,r9,   58
    RK_SCHED r9,r10,r11,r4,r5,r6,r7,r8,   59, 0
    RK_EARLY60 r8,r9,r10,r11,r4,r5,r6,r7, 60

    LOAD_K r1, 0x5BE0CD19
    add.w  r0, r0, r1
    rev    r0, r0                 @ hash_le[7]

    ldr    r2, [sp, #76]
    adds   r2, r2, #1
    str    r2, [sp, #76]

    ldr    r1, [sp, #80]
    cmp    r0, r1
    bls    .Lv5_hit

    ldr    r1, [sp, #68]
    adds   r1, r1, #1
    str    r1, [sp, #68]
    ldr    r2, [sp, #72]
    subs   r2, r2, #1
    str    r2, [sp, #72]
    bne    .Lv5_loop
    b      .Lv5_done

.Lv5_hit:
    ldr    r3, [sp, #64]
    movs   r1, #1
    str    r1, [r3, #0x5C]
    ldr    r1, [sp, #68]
    str    r1, [r3, #0x60]
    str    r0, [r3, #0x64]
    ldr    r2, [r3, #0x58]
    cmp    r0, r2
    bhs    .Lv5_done
    str    r0, [r3, #0x58]

.Lv5_done:
    ldr    r0, [sp, #76]
    add    sp, sp, #376
    pop    {r4-r11, pc}
    .size tamamine_mine_batch, .-tamamine_mine_batch

    .global tamamine_mine_batch_end
    .balign 4
tamamine_mine_batch_end:
    .size tamamine_mine_batch_end, 0

/* =========================================================================
 * BENCHMARK VARIANT v2: Compact Thumb-2 Loop + PC-relative K[64] table
 * ========================================================================= */
    .section .text.tm_bench, "ax", %progbits
    .balign 4
    .global tm_sha256d_v2_loop
    .type tm_sha256d_v2_loop, %function
    .thumb_func
tm_sha256d_v2_loop:
    push   {r4-r11, lr}
    sub    sp, sp, #72
    str    r0, [sp, #64]
    movs   r3, #0
    str    r3, [sp, #68]
    ldr    r2, [r0, #0x40]
    str    r2, [sp, #0]
    ldr    r2, [r0, #0x44]
    str    r2, [sp, #4]
    ldr    r2, [r0, #0x48]
    str    r2, [sp, #8]
    rev    r1, r1
    str    r1, [sp, #12]
    mov.w  r2, #0x80000000
    str    r2, [sp, #16]
    movs   r2, #0
    str    r2, [sp, #20]
    str    r2, [sp, #24]
    str    r2, [sp, #28]
    str    r2, [sp, #32]
    str    r2, [sp, #36]
    str    r2, [sp, #40]
    str    r2, [sp, #44]
    str    r2, [sp, #48]
    str    r2, [sp, #52]
    str    r2, [sp, #56]
    mov.w  r2, #640
    str    r2, [sp, #60]
    ldr    r4,  [r0, #0x20]
    ldr    r5,  [r0, #0x24]
    ldr    r6,  [r0, #0x28]
    ldr    r7,  [r0, #0x2C]
    ldr    r8,  [r0, #0x30]
    ldr    r9,  [r0, #0x34]
    ldr    r10, [r0, #0x38]
    ldr    r11, [r0, #0x3C]
.Lv2_compress:
    adr.w  r12, .Lv2_K
    movs   r3, #0
.Lv2_rnd:
    cmp    r3, #16
    bhs    .Lv2_sched
    lsls   r0, r3, #2
    add    r0, sp, r0
    ldr    r0, [r0]
    b      .Lv2_math
.Lv2_sched:
    add    r1, r3, #1
    and    r1, r1, #15
    lsls   r1, r1, #2
    add    r1, sp, r1
    ldr    r2, [r1]
    lsrs   r0, r2, #3
    eor.w  r0, r0, r2, ror #7
    eor.w  r0, r0, r2, ror #18
    add    r1, r3, #14
    and    r1, r1, #15
    lsls   r1, r1, #2
    add    r1, sp, r1
    ldr    r2, [r1]
    lsrs   r1, r2, #10
    eor.w  r1, r1, r2, ror #17
    eor.w  r1, r1, r2, ror #19
    add.w  r0, r0, r1
    add    r1, r3, #9
    and    r1, r1, #15
    lsls   r1, r1, #2
    add    r1, sp, r1
    ldr    r2, [r1]
    add.w  r0, r0, r2
    and    r1, r3, #15
    lsls   r1, r1, #2
    add    r1, sp, r1
    ldr    r2, [r1]
    add.w  r0, r0, r2
    str    r0, [r1]
.Lv2_math:
    ldr    r1, [r12], #4
    add.w  r0, r0, r1
    ADD_H_S1 r1, r11, r8, r2
    add.w  r0, r0, r1
    ADD_CH r0, r8, r9, r10, r2
    add.w  r1, r7, r0
    eor.w  r2, r4, r4, ror #9
    eor.w  r2, r4, r2, ror #11
    and.w  r11, r4, r5
    eor.w  r7, r4, r5
    and.w  r7, r7, r6
    orr.w  r11, r11, r7
    add.w  r11, r11, r2, ror #2
    add.w  r0, r0, r11
    mov    r11, r10
    mov    r10, r9
    mov    r9, r8
    mov    r8, r1
    mov    r7, r6
    mov    r6, r5
    mov    r5, r4
    mov    r4, r0
    adds   r3, r3, #1
    cmp    r3, #64
    blo    .Lv2_rnd
    ldr    r0, [sp, #68]
    cmp    r0, #0
    bne    .Lv2_done
    movs   r0, #1
    str    r0, [sp, #68]
    ldr    r0, [sp, #64]
    ldr    r1, [r0, #0x20]
    adds   r1, r1, r4
    str    r1, [sp, #0]
    ldr    r1, [r0, #0x24]
    adds   r1, r1, r5
    str    r1, [sp, #4]
    ldr    r1, [r0, #0x28]
    adds   r1, r1, r6
    str    r1, [sp, #8]
    ldr    r1, [r0, #0x2C]
    adds   r1, r1, r7
    str    r1, [sp, #12]
    ldr    r1, [r0, #0x30]
    adds   r1, r1, r8
    str    r1, [sp, #16]
    ldr    r1, [r0, #0x34]
    adds   r1, r1, r9
    str    r1, [sp, #20]
    ldr    r1, [r0, #0x38]
    adds   r1, r1, r10
    str    r1, [sp, #24]
    ldr    r1, [r0, #0x3C]
    adds   r1, r1, r11
    str    r1, [sp, #28]
    mov.w  r1, #0x80000000
    str    r1, [sp, #32]
    movs   r1, #0
    str    r1, [sp, #36]
    str    r1, [sp, #40]
    str    r1, [sp, #44]
    str    r1, [sp, #48]
    str    r1, [sp, #52]
    str    r1, [sp, #56]
    mov.w  r1, #256
    str    r1, [sp, #60]
    LOAD_K r4,  0x6A09E667
    LOAD_K r5,  0xBB67AE85
    LOAD_K r6,  0x3C6EF372
    LOAD_K r7,  0xA54FF53A
    LOAD_K r8,  0x510E527F
    LOAD_K r9,  0x9B05688C
    LOAD_K r10, 0x1F83D9AB
    LOAD_K r11, 0x5BE0CD19
    b      .Lv2_compress
.Lv2_done:
    LOAD_K r0, 0x5BE0CD19
    add.w  r0, r0, r11
    rev    r0, r0
    add    sp, sp, #72
    pop    {r4-r11, pc}
    .size tm_sha256d_v2_loop, .-tm_sha256d_v2_loop

    .balign 4
.Lv2_K:
    .word 0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5
    .word 0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174
    .word 0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da
    .word 0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967
    .word 0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85
    .word 0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070
    .word 0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3
    .word 0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
