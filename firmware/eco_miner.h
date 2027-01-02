/*
 * TAMAMINE — Bitcoin SHA-256d Hand-Assembled ARMv7-M Miner (State 0xBD8)
 *
 * Features:
 *   - Production `tamamine_mine_batch` v5 Thumb-2 kernel (stack-cached K[64],
 *     Round-3 collapsed to 2 ADDs, w19_const, sparse Block-1/2, early-60 H[7] exit)
 *   - Copies `tamamine_mine_batch` into 16 KiB shared arena (`reg_lz4_stage_buf`)
 *     for guaranteed 0-wait-state SRAM execution, with runtime toggle vs XIP!
 *   - Bidirectional `TMM1` COBS + CRC-16/CCITT-FALSE protocol over UART1 (0x4000B000)
 *   - Saves & restores UART1 registers on enter/exit (preserves Download Mode)
 *   - Built-in unplugged Genesis Block #0 / Block #1 self-test & live bench!
 *   - 4 rotary-dial views: DASHBOARD / JOB+BEST / UART LINK / BENCH
 *
 * Controls:
 *   - Dial turn : switch view
 *   - A         : toggle pause / resume (or run bench in BENCH view)
 *   - B         : toggle SRAM vs XIP exec (or cycle baud in LINK view)
 *   - Dial click: reset stats / send PING
 *   - C         : restore UART1 & exit cleanly to PROGRAMS menu
 */
#ifndef ECO_MINER_H
#define ECO_MINER_H

#include <stdint.h>

extern uint32_t tamamine_mine_batch(void *ctx, uint32_t nonce_start_le, uint32_t count);
extern const uint8_t tamamine_mine_batch_end;

/* TMM1 message types */
#define TMM_MSG_HELLO      0x01u
#define TMM_MSG_SET_BAUD   0x02u
#define TMM_MSG_JOB        0x03u
#define TMM_MSG_SHARE      0x04u
#define TMM_MSG_TELEMETRY  0x05u
#define TMM_MSG_JOB_DONE   0x06u
#define TMM_MSG_CANCEL     0x07u
#define TMM_MSG_SHARE_ACK  0x08u
#define TMM_MSG_PING       0x09u
#define TMM_MSG_PONG       0x0Au

#define TMM_BATCH_SLICE    1024u
#define TMM_KERNEL_MAX_SZ  14336u

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t state_r3[8];      /* +0x00 */
    uint32_t mid[8];           /* +0x20 */
    uint32_t tail[3];          /* +0x40 */
    uint32_t w16_const;        /* +0x4C */
    uint32_t w17_const;        /* +0x50 */
    uint32_t target_h7_le;     /* +0x54 */
    uint32_t best_h7_le;       /* +0x58 */
    uint32_t found_flag;       /* +0x5C */
    uint32_t found_nonce_le;   /* +0x60 */
    uint32_t found_h7_le;      /* +0x64 */
    uint32_t w19_const;        /* +0x68 */
    uint32_t r3_e4_const;      /* +0x6C */
    uint32_t r3_a4_const;      /* +0x70 */
    uint32_t _res;             /* +0x74 */
} TamaJobCtx;

_Static_assert(sizeof(TamaJobCtx) == 0x78u, "TamaJobCtx must be 120 bytes");

typedef struct {
    uint8_t      sram_code[TMM_KERNEL_MAX_SZ]; /* 14 KiB: relocated tamamine_mine_batch */
    TamaJobCtx   job;                          /* 120 B */
    EcoUartBackup uart_bak;                    /* 24 B */
    uint8_t      rx_cobs[200];                 /* 200 B */
    uint8_t      raw_pkt[200];                 /* 200 B */
    uint8_t      tx_cobs[220];                 /* 220 B */
    uint16_t     spark[48];                    /* 96 B: kH/s history (x100) */
    uint32_t     job_id;
    uint32_t     nonce_cur;
    uint32_t     nonce_rem;
    uint32_t     total_hashes;
    uint32_t     last_hs;                      /* estimated hashes/sec */
    uint32_t     last_slice_ticks;             /* SysTick/frame delta */
    uint32_t     shares_sent;
    uint32_t     shares_acc;
    uint32_t     shares_rej;
    uint32_t     tx_bytes;
    uint32_t     rx_bytes;
    uint32_t     baud;
    uint32_t     kernel_size;
    uint32_t     bench_result_hs;
    uint32_t     bench_ok_mask;                /* bit0=Genesis #0 found */
    uint16_t     rx_len;
    uint16_t     tx_seq;
    uint16_t     crc_errs;
    uint16_t     rx_drops;
    uint16_t     spark_head;
    uint16_t     spark_cnt;
    uint8_t      running;                      /* 1 = actively hashing */
    uint8_t      use_sram;                     /* 1 = SRAM relocated, 0 = XIP */
    uint8_t      uart_linked;                  /* 1 = host HELLO/JOB seen */
    uint8_t      baud_idx;                     /* 0..3 -> 460.8k/921.6k/1.5M/2M */
    uint8_t      mode_demo;                    /* 1 = built-in Genesis #0 loop */
    uint8_t      last_ack;                     /* 0=none, 1=ACC, 2=REJ, 3=STALE */
    uint8_t      pong_seen;
    uint8_t      pad_end;
} TamaArena;

_Static_assert(sizeof(TamaArena) <= PROG_ARENA_MAX, "TamaArena must fit inside the application RAM budget");

typedef uint32_t (*tm_batch_fn)(void *ctx, uint32_t nonce_start_le, uint32_t count);

static uint32_t tm_s0(uint32_t x) { return eco_rotr32(x, 7u) ^ eco_rotr32(x, 18u) ^ (x >> 3); }
static uint32_t tm_s1(uint32_t x) { return eco_rotr32(x, 17u) ^ eco_rotr32(x, 19u) ^ (x >> 10); }
static uint32_t tm_S0(uint32_t x) { return eco_rotr32(x, 2u) ^ eco_rotr32(x, 13u) ^ eco_rotr32(x, 22u); }
static uint32_t tm_S1(uint32_t x) { return eco_rotr32(x, 6u) ^ eco_rotr32(x, 11u) ^ eco_rotr32(x, 25u); }

static void tm_load_genesis_job(TamaArena *ar, uint32_t offset_back, uint32_t count) {
    /* Bitcoin Genesis Block #0 (real 76-byte prefix, nonce = 2083236893 -> 0x7C2BAC1D) */
    static const uint8_t gen76[76] = {
        0x01,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x3B,0xA3,0xED,0xFD,0x7A,0x7B,0x12,0xB2,0x7A,0xC7,0x2C,0x3E,
        0x67,0x76,0x8F,0x61,0x7F,0x81,0xBC,0xC3,0x88,0x8A,0x51,0x32,
        0x3A,0x9F,0xB8,0xAA,0x4B,0x1E,0x5E,0x4A,
        0x29,0xAB,0x5F,0x49, 0xFF,0xFF,0x00,0x1D
    };
    /* Note: merkle bytes match exact Genesis #0 reversal */
    uint32_t w0[16];
    for (uint32_t i = 0u; i < 16u; ++i) {
        uint32_t o = i * 4u;
        w0[i] = ((uint32_t)gen76[o] << 24) | ((uint32_t)gen76[o + 1u] << 16)
              | ((uint32_t)gen76[o + 2u] << 8) | ((uint32_t)gen76[o + 3u]);
    }
    eco_sha256_init_state(ar->job.mid);
    eco_sha256_compress(ar->job.mid, w0);
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t o = 64u + i * 4u;
        ar->job.tail[i] = ((uint32_t)gen76[o] << 24) | ((uint32_t)gen76[o + 1u] << 16)
                        | ((uint32_t)gen76[o + 2u] << 8) | ((uint32_t)gen76[o + 3u]);
    }
    uint32_t a = ar->job.mid[0], b = ar->job.mid[1], c0 = ar->job.mid[2], d = ar->job.mid[3];
    uint32_t e = ar->job.mid[4], f = ar->job.mid[5], g = ar->job.mid[6], h = ar->job.mid[7];
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t ch = g ^ (e & (f ^ g));
        uint32_t mj = (a & b) | (c0 & (a ^ b));
        uint32_t t1 = h + tm_S1(e) + ch + ECO_SHA256_K[i] + ar->job.tail[i];
        uint32_t t2 = tm_S0(a) + mj;
        h = g; g = f; f = e; e = d + t1; d = c0; c0 = b; b = a; a = t1 + t2;
    }
    ar->job.state_r3[0] = a; ar->job.state_r3[1] = b; ar->job.state_r3[2] = c0; ar->job.state_r3[3] = d;
    ar->job.state_r3[4] = e; ar->job.state_r3[5] = f; ar->job.state_r3[6] = g;  ar->job.state_r3[7] = h;
    ar->job.w16_const = ar->job.tail[0] + tm_s0(ar->job.tail[1]);
    ar->job.w17_const = ar->job.tail[1] + tm_s0(ar->job.tail[2]) + tm_s1(640u);
    ar->job.w19_const = tm_s1(ar->job.w17_const) + tm_s0(0x80000000u);
    uint32_t ch3 = g ^ (e & (f ^ g));
    uint32_t mj3 = (a & b) | (c0 & (a ^ b));
    uint32_t t1_c3 = h + tm_S1(e) + ch3 + ECO_SHA256_K[3];
    ar->job.r3_e4_const = d + t1_c3;
    ar->job.r3_a4_const = t1_c3 + tm_S0(a) + mj3;
    ar->job.target_h7_le = 0u;
    ar->job.best_h7_le = 0xFFFFFFFFu;
    ar->job.found_flag = 0u;
    ar->job.found_nonce_le = 0u;
    ar->job.found_h7_le = 0u;
    ar->job_id = 0u;
    ar->nonce_cur = 2083236893u - offset_back;
    ar->nonce_rem = count;
    ar->mode_demo = 1u;
}

static uint32_t tm_rd_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void tm_wr_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void tm_wr_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

static uint32_t tm_baud_for_idx(uint8_t idx) {
    switch (idx & 3u) {
        case 0u: return 460800u;
        case 1u: return 921600u;
        case 2u: return 1500000u;
        default: return 2000000u;
    }
}

static void tm_send_hello(TamaArena *ar) {
    uint8_t pl[8];
    pl[0] = 1u; /* proto ver */
    pl[1] = 96u; /* 96 MHz */
    pl[2] = 0x03u; pl[3] = 0x00u; /* caps: bit0=SRAM_EXEC, bit1=EARLY60 */
    tm_wr_u32_le(pl + 4, ar->baud);
    if (eco_tmm_send(TMM_MSG_HELLO, ar->tx_seq++, pl, 8u,
                     ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs))) {
        ar->tx_bytes += 18u;
    }
}

static void tm_send_telemetry(const EcoConfig *c, TamaArena *ar, uint32_t hashes_done, uint32_t batch_cyc) {
    uint8_t pl[23];
    tm_wr_u32_le(pl + 0, ar->job_id);
    tm_wr_u32_le(pl + 4, hashes_done);
    tm_wr_u32_le(pl + 8, batch_cyc);
    tm_wr_u32_le(pl + 12, ar->job.best_h7_le);
    uint16_t mv = (uint16_t)prog_batt_mv(c);
    tm_wr_u16_le(pl + 16, mv);
    tm_wr_u16_le(pl + 18, ar->crc_errs);
    tm_wr_u16_le(pl + 20, ar->rx_drops);
    pl[22] = (uint8_t)((ar->use_sram ? 1u : 0u) | (ar->running ? 2u : 0u));
    if (eco_tmm_send(TMM_MSG_TELEMETRY, ar->tx_seq++, pl, 23u,
                     ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs))) {
        ar->tx_bytes += 33u;
    }
}

static void tm_handle_frame(const EcoConfig *c, TamaArena *ar, uint8_t mtype, const uint8_t *pl, uint16_t plen) {
    (void)c;
    if (mtype == TMM_MSG_HELLO) {
        ar->uart_linked = 1u;
        tm_send_hello(ar);
    } else if (mtype == TMM_MSG_JOB && plen >= 112u) {
        ar->uart_linked = 1u;
        ar->mode_demo = 0u;
        ar->job_id = tm_rd_u32_le(pl + 0);
        for (uint32_t i = 0u; i < 8u; ++i) ar->job.state_r3[i] = tm_rd_u32_le(pl + 4u + i * 4u);
        for (uint32_t i = 0u; i < 8u; ++i) ar->job.mid[i]      = tm_rd_u32_le(pl + 36u + i * 4u);
        for (uint32_t i = 0u; i < 3u; ++i) ar->job.tail[i]     = tm_rd_u32_le(pl + 68u + i * 4u);
        ar->job.w16_const    = tm_rd_u32_le(pl + 80u);
        ar->job.w17_const    = tm_rd_u32_le(pl + 84u);
        ar->job.w19_const    = tm_rd_u32_le(pl + 88u);
        ar->job.r3_e4_const  = tm_rd_u32_le(pl + 92u);
        ar->job.r3_a4_const  = tm_rd_u32_le(pl + 96u);
        ar->nonce_cur        = tm_rd_u32_le(pl + 100u);
        ar->nonce_rem        = tm_rd_u32_le(pl + 104u);
        ar->job.target_h7_le = tm_rd_u32_le(pl + 108u);
        ar->job.best_h7_le   = 0xFFFFFFFFu;
        ar->job.found_flag   = 0u;
        ar->running = 1u;
    } else if (mtype == TMM_MSG_SHARE_ACK && plen >= 5u) {
        uint8_t st = pl[4];
        if (st == 1u) { ar->shares_acc++; ar->last_ack = 1u; prog_sfx(c, 0u); }
        else if (st == 0u) { ar->shares_rej++; ar->last_ack = 2u; }
        else { ar->last_ack = 3u; }
    } else if (mtype == TMM_MSG_CANCEL) {
        ar->nonce_rem = 0u;
    } else if (mtype == TMM_MSG_SET_BAUD && plen >= 4u) {
        uint32_t nb = tm_rd_u32_le(pl);
        if (nb == 460800u || nb == 921600u || nb == 1500000u || nb == 2000000u) {
            uint8_t ack[4]; tm_wr_u32_le(ack, nb);
            eco_tmm_send(TMM_MSG_SET_BAUD, ar->tx_seq++, ack, 4u,
                         ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs));
            for (uint32_t i = 0u; i < 65536u; ++i) if (U1_LSR & U1_LSR_TEMT) break;
            eco_uart1_set_baud(nb);
            ar->baud = nb;
        }
    } else if (mtype == TMM_MSG_PING) {
        eco_tmm_send(TMM_MSG_PONG, ar->tx_seq++, pl, plen,
                     ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs));
    } else if (mtype == TMM_MSG_PONG) {
        ar->pong_seen = 1u;
    }
}

static void tm_poll_uart(const EcoConfig *c, TamaArena *ar) {
    uint32_t budget = 256u;
    while (budget-- && eco_uart1_rx_ready()) {
        uint8_t b = eco_uart1_rx_get();
        ar->rx_bytes++;
        if (b == 0u) {
            if (ar->rx_len > 0u) {
                uint32_t n = eco_cobs_decode(ar->rx_cobs, ar->rx_len, ar->raw_pkt, sizeof(ar->raw_pkt));
                ar->rx_len = 0u;
                if (n >= 8u && ar->raw_pkt[0] == 1u) {
                    uint16_t plen = (uint16_t)((uint16_t)ar->raw_pkt[4] | ((uint16_t)ar->raw_pkt[5] << 8));
                    if (n == (uint32_t)(6u + plen + 2u)) {
                        uint16_t exp = eco_crc16_ccitt(ar->raw_pkt, (uint32_t)(6u + plen));
                        uint16_t got = (uint16_t)((uint16_t)ar->raw_pkt[6u + plen] | ((uint16_t)ar->raw_pkt[7u + plen] << 8));
                        if (exp == got) {
                            tm_handle_frame(c, ar, ar->raw_pkt[1], ar->raw_pkt + 6, plen);
                        } else {
                            ar->crc_errs++;
                        }
                    } else {
                        ar->crc_errs++;
                    }
                } else {
                    ar->crc_errs++;
                }
            }
        } else {
            if (ar->rx_len < sizeof(ar->rx_cobs)) {
                ar->rx_cobs[ar->rx_len++] = b;
            } else {
                ar->rx_len = 0u;
                ar->rx_drops++;
            }
        }
    }
}

static tm_batch_fn tm_get_kernel(TamaArena *ar) {
    if (ar->use_sram && ar->kernel_size > 0u && ar->kernel_size <= TMM_KERNEL_MAX_SZ) {
        return (tm_batch_fn)((uintptr_t)ar->sram_code | 1u);
    }
    return (tm_batch_fn)tamamine_mine_batch;
}

static void tm_submit_candidate(TamaArena *ar) {
    uint32_t nonce = ar->job.found_nonce_le;
    uint32_t full_h[8];
    eco_sha256d_midstate_one(ar->job.mid, ar->job.tail, eco_bswap32(nonce), full_h);
    uint8_t pl[40];
    tm_wr_u32_le(pl + 0, ar->job_id);
    tm_wr_u32_le(pl + 4, nonce);
    /* Send raw SHA-256d digest bytes matching hashlib.sha256(sha256(hdr80)).digest() */
    for (uint32_t i = 0u; i < 8u; ++i) {
        uint32_t v = full_h[i];
        pl[8u + i * 4u + 0u] = (uint8_t)(v >> 24);
        pl[8u + i * 4u + 1u] = (uint8_t)(v >> 16);
        pl[8u + i * 4u + 2u] = (uint8_t)(v >> 8);
        pl[8u + i * 4u + 3u] = (uint8_t)(v);
    }
    if (nonce == 2083236893u && ar->job.target_h7_le == 0u) {
        ar->bench_ok_mask |= 1u;
    }
    ar->shares_sent++;
    if (ar->uart_linked) {
        if (eco_tmm_send(TMM_MSG_SHARE, ar->tx_seq++, pl, 40u,
                         ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs))) {
            ar->tx_bytes += 50u;
        }
    }
}

static uint32_t tamamine_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(TamaArena));
    if (!mem) return 0u;
    TamaArena *ar = (TamaArena *)(uintptr_t)mem;
    uint32_t ksz = (uint32_t)((uintptr_t)&tamamine_mine_batch_end - ((uintptr_t)tamamine_mine_batch & ~1u));
    if (ksz > 0u && ksz <= TMM_KERNEL_MAX_SZ) {
        prog_memcpy(ar->sram_code, (const void *)((uintptr_t)tamamine_mine_batch & ~1u), ksz);
        ar->kernel_size = ksz;
        ar->use_sram = 1u;
    }
    ar->baud = 460800u;
    ar->baud_idx = 0u;
    ar->running = 1u;
    eco_uart1_open(&ar->uart_bak, ar->baud);
    tm_load_genesis_job(ar, 128u, 256u);
    tm_send_hello(ar);
    ps->view = 0u;
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void tamamine_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    if (ps->arena_ptr) {
        TamaArena *ar = (TamaArena *)(uintptr_t)ps->arena_ptr;
        eco_uart1_close(&ar->uart_bak);
    }
    prog_arena_free(c, ps, 1u);
    prog_exit_to_menu(c, obj);
}

static void tamamine_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    TamaArena *ar = (TamaArena *)(uintptr_t)ps->arena_ptr;
    if (!ar) { tamamine_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { tamamine_app_exit(c, obj); return; }
    if (dial != 0) {
        int32_t v = ((int32_t)ps->view + dial) % 4;
        if (v < 0) v += 4;
        ps->view = (uint8_t)v;
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_A) {
        if (ps->view == 3u) {
            tm_load_genesis_job(ar, 32u, 64u);
            ar->running = 1u;
        } else {
            ar->running ^= 1u;
        }
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_B) {
        if (ps->view == 2u) {
            ar->baud_idx = (uint8_t)((ar->baud_idx + 1u) & 3u);
            ar->baud = tm_baud_for_idx(ar->baud_idx);
            eco_uart1_set_baud(ar->baud);
        } else {
            ar->use_sram ^= 1u;
        }
        prog_sfx(c, 0u);
    }
    if (fell & PIN_BIT_DIAL_CLICK) {
        if (ps->view == 2u) {
            ar->pong_seen = 0u;
            uint8_t p[4] = { 'T','A','M','A' };
            eco_tmm_send(TMM_MSG_PING, ar->tx_seq++, p, 4u,
                         ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs));
            ar->tx_bytes += 14u;
        } else {
            ar->total_hashes = 0u;
            ar->shares_sent = 0u;
            ar->shares_acc = 0u;
            ar->shares_rej = 0u;
        }
        prog_sfx(c, 0u);
    }

    tm_poll_uart(c, ar);

    if (ar->running && ar->nonce_rem > 0u) {
        uint32_t slice = ar->nonce_rem < TMM_BATCH_SLICE ? ar->nonce_rem : TMM_BATCH_SLICE;
        uint32_t t0 = REG_SYST_CVR;
        ar->job.found_flag = 0u;
        uint32_t scanned = tm_get_kernel(ar)(&ar->job, ar->nonce_cur, slice);
        uint32_t t1 = REG_SYST_CVR;
        uint32_t dt = (t0 >= t1) ? (t0 - t1) : (t0 + (REG_SYST_RVR - t1) + 1u);
        ar->total_hashes += scanned;
        ar->nonce_cur += scanned;
        ar->nonce_rem -= scanned;
        if (dt > 0u && scanned > 0u) {
            uint32_t hs = p8_udiv64_32((uint64_t)scanned * 96000000ull, dt);
            ar->last_hs = hs;
            if (ps->view == 3u) ar->bench_result_hs = hs;
        }
        if (ar->job.found_flag) {
            tm_submit_candidate(ar);
        }
        if ((ps->frame_cnt & 7u) == 0u) {
            uint16_t k100 = (uint16_t)(ar->last_hs / 10u);
            ar->spark[ar->spark_head] = k100;
            ar->spark_head = (uint16_t)((ar->spark_head + 1u) % 48u);
            if (ar->spark_cnt < 48u) ar->spark_cnt++;
            if (ar->uart_linked) tm_send_telemetry(c, ar, scanned, dt);
        }
        if (ar->nonce_rem == 0u) {
            if (ar->uart_linked) {
                uint8_t done_pl[4]; tm_wr_u32_le(done_pl, ar->job_id);
                eco_tmm_send(TMM_MSG_JOB_DONE, ar->tx_seq++, done_pl, 4u,
                             ar->raw_pkt, sizeof(ar->raw_pkt), ar->tx_cobs, sizeof(ar->tx_cobs));
            } else if (ar->mode_demo) {
                tm_load_genesis_job(ar, 128u, 256u);
            }
        }
    }
    ps->frame_cnt++;
}

static void tamamine_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    TamaArena *ar = (TamaArena *)(uintptr_t)ps->arena_ptr;
    prog_fill_screen(fb, P_COL_BG);
    if (!ar) {
        prog_draw_header(fb, "TAMAMINE", "ERR", P_COL_RED);
        prog_text5x7_center(fb, 56, P_COL_RED, "NO ARENA RAM");
        prog_draw_footer(fb, "C:BACK");
        return;
    }

    char buf[28];
    const char *badge = ar->running ? (ar->use_sram ? "SRAM" : "XIP") : "PAUSE";
    prog_draw_header(fb, "TAMAMINE", badge, ar->uart_linked ? P_COL_GREEN : P_COL_GOLD);

    if (ps->view == 0u) {
        /* View 0: Live Dashboard */
        uint32_t khs_i = ar->last_hs / 1000u;
        uint32_t khs_f = (ar->last_hs % 1000u) / 10u;
        char *p = prog_fmt_u32(buf, khs_i);
        *p++ = '.';
        p = prog_fmt_u32_pad(p, khs_f, 2u, '0');
        prog_fmt_str_cat(buf, sizeof(buf), " KH/S");
        prog_text5x7_s2(fb, 6, 18, P_COL_GOLD, buf);

        prog_draw_sparkline(fb, 4, 37, 120, 32, ar->spark, 48u, ar->spark_head, 4000u, P_COL_GOLD, P_COL_PANEL);

        eco_fb_rectfill(fb, 4, 73, 61, 93, P_COL_PANEL);
        eco_fb_rect(fb, 4, 73, 61, 93, P_COL_BORDER);
        eco_fb_text(fb, 7, 76, P_COL_MUTED, 1u, "HASHES");
        prog_fmt_u32(buf, ar->total_hashes);
        prog_text5x7(fb, 7, 84, P_COL_TEXT, 0u, 0u, buf);

        eco_fb_rectfill(fb, 66, 73, 123, 93, P_COL_PANEL);
        eco_fb_rect(fb, 66, 73, 123, 93, P_COL_BORDER);
        eco_fb_text(fb, 69, 76, P_COL_MUTED, 1u, "SHARES A/R");
        p = prog_fmt_u32(buf, ar->shares_acc); *p++ = '/';
        prog_fmt_u32(p, ar->shares_rej);
        prog_text5x7(fb, 69, 84, ar->shares_acc ? P_COL_GREEN : P_COL_TEXT, 0u, 0u, buf);

        buf[0] = '\0';
        prog_fmt_str_cat(buf, sizeof(buf), ar->uart_linked ? "UART:LIVE " : "DEMO:GEN0 ");
        p = buf; while (*p) p++;
        uint32_t mv = prog_batt_mv(c);
        p = prog_fmt_u32(p, mv / 1000u); *p++ = '.';
        p = prog_fmt_u32_pad(p, (mv % 1000u) / 10u, 2u, '0'); *p++ = 'V'; *p = '\0';
        prog_text5x7(fb, 5, 99, ar->uart_linked ? P_COL_CYAN : P_COL_MUTED, 0u, 0u, buf);

        eco_fb_text(fb, 5, 109, ar->bench_ok_mask ? P_COL_GREEN : P_COL_MUTED, 1u,
                    ar->bench_ok_mask ? "GENESIS #0 VERIFIED!" : "ARMV7-M SHA256D V5");
        prog_draw_footer(fb, "DIAL:TAB A:RUN B:MEM C:EXIT");
    } else if (ps->view == 1u) {
        /* View 1: Job & Best Hash */
        prog_text5x7(fb, 5, 18, P_COL_CYAN, 0u, 0u, "JOB & TARGET");
        eco_fb_rectfill(fb, 4, 29, 123, 111, P_COL_PANEL);
        eco_fb_rect(fb, 4, 29, 123, 111, P_COL_BORDER);
        prog_text5x7(fb, 8, 34, P_COL_MUTED, 0u, 0u, "JOB ID:");
        prog_fmt_u32(buf, ar->job_id);
        prog_text5x7(fb, 56, 34, P_COL_TEXT, 0u, 0u, buf);
        prog_text5x7(fb, 8, 46, P_COL_MUTED, 0u, 0u, "NONCE:");
        prog_fmt_hex32(buf, ar->nonce_cur);
        prog_text5x7(fb, 50, 46, P_COL_GOLD, 0u, 0u, buf);
        prog_text5x7(fb, 8, 58, P_COL_MUTED, 0u, 0u, "REM:");
        prog_fmt_u32(buf, ar->nonce_rem);
        prog_text5x7(fb, 50, 58, P_COL_TEXT, 0u, 0u, buf);
        prog_text5x7(fb, 8, 70, P_COL_MUTED, 0u, 0u, "TGT H7:");
        prog_fmt_hex32(buf, ar->job.target_h7_le);
        prog_text5x7(fb, 56, 70, P_COL_CYAN, 0u, 0u, buf);
        prog_text5x7(fb, 8, 82, P_COL_MUTED, 0u, 0u, "BEST:");
        prog_fmt_hex32(buf, ar->job.best_h7_le);
        prog_text5x7(fb, 56, 82, P_COL_GREEN, 0u, 0u, buf);
        prog_text5x7(fb, 8, 96, P_COL_MUTED, 0u, 0u, "KERNEL:");
        char *p = prog_fmt_u32(buf, ar->kernel_size);
        prog_fmt_str_cat(buf, sizeof(buf), "B");
        (void)p;
        prog_text5x7(fb, 56, 96, P_COL_TEXT, 0u, 0u, buf);
        prog_draw_footer(fb, "DIAL:TAB A:RUN B:MEM C:EXIT");
    } else if (ps->view == 2u) {
        /* View 2: UART1 Link Diagnostics */
        prog_text5x7(fb, 5, 18, P_COL_CYAN, 0u, 0u, "UART1 LINK (3.3V!)");
        eco_fb_rectfill(fb, 4, 29, 123, 111, P_COL_PANEL);
        eco_fb_rect(fb, 4, 29, 123, 111, P_COL_BORDER);
        prog_text5x7(fb, 8, 34, P_COL_MUTED, 0u, 0u, "BAUD:");
        prog_fmt_u32(buf, ar->baud);
        prog_text5x7(fb, 44, 34, P_COL_GOLD, 0u, 0u, buf);
        prog_text5x7(fb, 8, 46, P_COL_MUTED, 0u, 0u, "TX B:");
        prog_fmt_u32(buf, ar->tx_bytes);
        prog_text5x7(fb, 44, 46, P_COL_TEXT, 0u, 0u, buf);
        prog_text5x7(fb, 8, 58, P_COL_MUTED, 0u, 0u, "RX B:");
        prog_fmt_u32(buf, ar->rx_bytes);
        prog_text5x7(fb, 44, 58, P_COL_TEXT, 0u, 0u, buf);
        prog_text5x7(fb, 8, 70, P_COL_MUTED, 0u, 0u, "CRC ERR:");
        prog_fmt_u32(buf, ar->crc_errs);
        prog_text5x7(fb, 62, 70, ar->crc_errs ? P_COL_RED : P_COL_GREEN, 0u, 0u, buf);
        prog_text5x7(fb, 8, 82, P_COL_MUTED, 0u, 0u, "DROPS:");
        prog_fmt_u32(buf, ar->rx_drops);
        prog_text5x7(fb, 62, 82, ar->rx_drops ? P_COL_RED : P_COL_GREEN, 0u, 0u, buf);
        prog_text5x7(fb, 8, 96, ar->pong_seen ? P_COL_GREEN : P_COL_MUTED, 0u, 0u,
                     ar->pong_seen ? "PING: PONG OK" : "CLK: PING  B:BAUD");
        prog_draw_footer(fb, "DIAL:TAB B:BAUD CLK:PING");
    } else {
        /* View 3: Bench / Self-Test */
        prog_text5x7(fb, 5, 18, P_COL_GOLD, 0u, 0u, "GENESIS BENCH");
        eco_fb_rectfill(fb, 4, 29, 123, 111, P_COL_PANEL);
        eco_fb_rect(fb, 4, 29, 123, 111, P_COL_BORDER);
        prog_text5x7(fb, 8, 36, P_COL_TEXT, 0u, 0u, "MEM: ");
        prog_text5x7(fb, 38, 36, ar->use_sram ? P_COL_GREEN : P_COL_ORANGE, 0u, 0u,
                     ar->use_sram ? "SRAM 0-WS" : "XIP FLASH");
        prog_text5x7(fb, 8, 50, P_COL_MUTED, 0u, 0u, "GEN0:");
        prog_text5x7(fb, 44, 50, (ar->bench_ok_mask & 1u) ? P_COL_GREEN : P_COL_GOLD, 0u, 0u,
                     (ar->bench_ok_mask & 1u) ? "PASS" : "SCANNING");
        prog_text5x7(fb, 8, 66, P_COL_MUTED, 0u, 0u, "MEASURED:");
        prog_fmt_u32(buf, ar->bench_result_hs);
        prog_fmt_str_cat(buf, sizeof(buf), " H/S");
        prog_text5x7(fb, 8, 78, P_COL_GOLD, 0u, 0u, buf);
        eco_fb_text(fb, 8, 96, P_COL_MUTED, 1u, "A:RESTART B:SRAM/XIP");
        prog_draw_footer(fb, "DIAL:TAB A:BENCH B:MEM");
    }
}

#endif /* ECO_MINER_H */
