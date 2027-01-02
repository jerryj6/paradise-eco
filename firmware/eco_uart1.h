/*
 * Paradise Eco Programs Suite — Safe UART1 Driver, COBS Framing & CRC-16/CCITT
 *
 * Targets Sonix SNC73410 UART1 (0x4000B000, 16-byte TX/RX FIFOs, 96 MHz PCLK,
 * 8x oversampling when FDR = 0x100: divisor = 96_000_000 / (8 * baud)).
 * Matches Capybara src/emulator/peripherals/uart.rs and Paramix flashapp.bin.
 *
 * Always snapshots registers on open and restores them on close so stock
 * Download Mode / Playdate UART state is preserved.
 */
#ifndef ECO_UART1_H
#define ECO_UART1_H

#include <stdint.h>

#define ECO_UART1_BASE   0x4000B000u
#define U1_DATA          (*(volatile uint32_t *)(ECO_UART1_BASE + 0x00u))
#define U1_IER           (*(volatile uint32_t *)(ECO_UART1_BASE + 0x04u))
#define U1_FCR           (*(volatile uint32_t *)(ECO_UART1_BASE + 0x08u))
#define U1_LCR           (*(volatile uint32_t *)(ECO_UART1_BASE + 0x0Cu))
#define U1_LSR           (*(volatile uint32_t *)(ECO_UART1_BASE + 0x14u))
#define U1_SCR           (*(volatile uint32_t *)(ECO_UART1_BASE + 0x1Cu))
#define U1_FDR           (*(volatile uint32_t *)(ECO_UART1_BASE + 0x28u))
#define U1_CTRL          (*(volatile uint32_t *)(ECO_UART1_BASE + 0x30u))
#define U1_HDEN          (*(volatile uint32_t *)(ECO_UART1_BASE + 0x34u))

#define U1_LSR_RDR       (1u << 0)
#define U1_LSR_THRE      (1u << 5)
#define U1_LSR_TEMT      (1u << 6)
#define U1_LSR_TX_FULL   (1u << 10)
#define U1_LSR_RX_EMPTY  (1u << 11)
#define U1_LSR_OVERRUN   (1u << 1)
#define U1_LSR_PARITY    (1u << 2)
#define U1_LSR_FRAME     (1u << 3)
#define U1_LSR_BREAK     (1u << 4)

typedef struct {
    uint8_t  dll;
    uint8_t  dlm;
    uint8_t  saved;
    uint8_t  pad0;
    uint32_t ier;
    uint32_t lcr;
    uint32_t fdr;
    uint32_t ctrl;
    uint32_t hden;
} EcoUartBackup;

/* Exact divisor for 96 MHz PCLK, 8x oversampling (FDR = 0x100) */
static uint32_t eco_uart1_divisor(uint32_t baud) {
    if (baud == 0u) return 26u;
    switch (baud) {
        case 2000000u: return 6u;
        case 1500000u: return 8u;
        case 921600u:  return 13u;
        case 460800u:  return 26u;
        case 230400u:  return 52u;
        case 115200u:  return 104u;
        case 57600u:   return 208u;
        case 38400u:   return 313u;
        case 19200u:   return 625u;
        case 9600u:    return 1250u;
        default: {
            uint32_t d = (12000000u + (baud >> 1)) / baud;
            if (d == 0u) d = 1u;
            if (d > 65535u) d = 65535u;
            return d;
        }
    }
}

static void eco_uart1_set_baud(uint32_t baud) {
    uint32_t div = eco_uart1_divisor(baud);
    U1_LCR = 0x83u; /* DLAB = 1, 8N1 */
    U1_DATA = div & 0xFFu;
    U1_IER  = (div >> 8) & 0xFFu;
    U1_LCR = 0x03u; /* DLAB = 0, 8N1 */
    U1_FDR = 0x100u; /* 8x oversampling */
}

static void eco_uart1_open(EcoUartBackup *bak, uint32_t baud) {
    if (bak && !bak->saved) {
        bak->lcr  = U1_LCR;
        bak->fdr  = U1_FDR;
        bak->ctrl = U1_CTRL;
        bak->hden = U1_HDEN;
        U1_LCR = bak->lcr | 0x80u;
        bak->dll = (uint8_t)(U1_DATA & 0xFFu);
        bak->dlm = (uint8_t)(U1_IER & 0xFFu);
        U1_LCR = bak->lcr & ~0x80u;
        bak->ier = U1_IER;
        bak->saved = 1u;
    }
    U1_CTRL = 0x00u;
    U1_IER  = 0x00u;
    U1_HDEN = 0x00u;
    eco_uart1_set_baud(baud);
    U1_FCR  = 0x07u; /* FIFO enable + reset TX/RX */
    U1_CTRL = 0xC1u; /* Enable UART + TX + RX */
}

static void eco_uart1_close(EcoUartBackup *bak) {
    if (!bak || !bak->saved) return;
    /* Bounded wait for TX shift register empty */
    for (uint32_t i = 0u; i < 65536u; ++i) {
        if ((U1_LSR & U1_LSR_TEMT) != 0u) break;
    }
    U1_CTRL = 0x00u;
    U1_LCR = bak->lcr | 0x80u;
    U1_DATA = bak->dll;
    U1_IER  = bak->dlm;
    U1_LCR = bak->lcr & ~0x80u;
    U1_IER  = bak->ier;
    U1_FDR  = bak->fdr;
    U1_HDEN = bak->hden;
    U1_FCR  = 0x07u;
    U1_CTRL = bak->ctrl;
    bak->saved = 0u;
}

static inline uint32_t eco_uart1_rx_ready(void) {
    return (U1_LSR & U1_LSR_RDR) != 0u;
}

static inline uint32_t eco_uart1_tx_ready(void) {
    return (U1_LSR & U1_LSR_THRE) != 0u;
}

static inline uint8_t eco_uart1_rx_get(void) {
    return (uint8_t)(U1_DATA & 0xFFu);
}

static inline void eco_uart1_tx_put_blocking(uint8_t b, uint32_t spin_limit) {
    for (uint32_t i = 0u; i < spin_limit; ++i) {
        if ((U1_LSR & U1_LSR_THRE) != 0u) {
            U1_DATA = (uint32_t)b;
            return;
        }
    }
}

static uint32_t eco_uart1_tx_buf(const uint8_t *buf, uint32_t len, uint32_t spin_limit) {
    uint32_t sent = 0u;
    for (uint32_t i = 0u; i < len; ++i) {
        uint32_t ok = 0u;
        for (uint32_t w = 0u; w < spin_limit; ++w) {
            if ((U1_LSR & U1_LSR_THRE) != 0u) {
                U1_DATA = (uint32_t)buf[i];
                ok = 1u;
                break;
            }
        }
        if (!ok) break;
        sent++;
    }
    return sent;
}

/* ---- Clean-Room CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, tableless PIC) ---- */
static uint16_t eco_crc16_ccitt(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFu;
    for (uint32_t i = 0u; i < len; ++i) {
        crc ^= ((uint32_t)data[i] << 8);
        for (uint32_t b = 0u; b < 8u; ++b) {
            if (crc & 0x8000u) crc = ((crc << 1) ^ 0x1021u) & 0xFFFFu;
            else               crc = (crc << 1) & 0xFFFFu;
        }
    }
    return (uint16_t)crc;
}

/* ---- SNC73410 Hardware Checksum Accelerator (0x40038000, reflected CRC-16/ARC) ---- */
#define ECO_HWCRC_BASE 0x40038000u
static uint32_t eco_hw_crc16_arc(const void *src, uint32_t len) {
    if (len == 0u) return 0u;
    volatile uint32_t *r = (volatile uint32_t *)ECO_HWCRC_BASE;
    r[0x18 / 4] = 0xA001u;
    r[0x14 / 4] = 0xF0u; /* 16-bit reflected, init 0, xor 0 */
    r[0x04 / 4] = (uint32_t)(uintptr_t)src;
    r[0x08 / 4] = len;
    r[0x0C / 4] = 1u;
    r[0x10 / 4] = 1u;
    r[0x00 / 4] = 0x00u;
    r[0x00 / 4] = 0x10u; /* CTRL_START rising edge */
    for (uint32_t i = 0u; i < 65536u; ++i) {
        if ((r[0x00 / 4] & (1u << 9)) != 0u) break;
    }
    return r[0x1C / 4] & 0xFFFFu;
}

/* ---- Clean-Room COBS Encode / Decode (zero heap, delimiter = 0x00) ---- */
static uint32_t eco_cobs_encode(const uint8_t *src, uint32_t len, uint8_t *dst, uint32_t dst_cap) {
    if (dst_cap < 2u) return 0u;
    uint32_t read_i = 0u;
    uint32_t write_i = 1u;
    uint32_t code_i = 0u;
    uint8_t  code = 1u;
    while (read_i < len) {
        if (write_i >= dst_cap) return 0u;
        uint8_t b = src[read_i++];
        if (b == 0u) {
            dst[code_i] = code;
            code_i = write_i++;
            code = 1u;
        } else {
            dst[write_i++] = b;
            code++;
            if (code == 0xFFu) {
                dst[code_i] = code;
                code_i = write_i++;
                code = 1u;
            }
        }
    }
    if (code_i >= dst_cap) return 0u;
    dst[code_i] = code;
    return write_i;
}

static uint32_t eco_cobs_decode(const uint8_t *src, uint32_t len, uint8_t *dst, uint32_t dst_cap) {
    uint32_t read_i = 0u;
    uint32_t write_i = 0u;
    while (read_i < len) {
        uint8_t code = src[read_i++];
        if (code == 0u) return 0u;
        if (read_i + (uint32_t)(code - 1u) > len) return 0u;
        for (uint8_t i = 1u; i < code; ++i) {
            if (write_i >= dst_cap) return 0u;
            dst[write_i++] = src[read_i++];
        }
        if (code < 0xFFu && read_i < len) {
            if (write_i >= dst_cap) return 0u;
            dst[write_i++] = 0u;
        }
    }
    return write_i;
}

/* Pack & send one framed TMM1 packet: [ver=1][type][seq:u16LE][len:u16LE][payload][crc16:u16LE] -> COBS + 0x00 */
static uint32_t eco_tmm_send(uint8_t type, uint16_t seq, const uint8_t *payload, uint16_t plen,
                             uint8_t *raw_tmp, uint32_t raw_cap, uint8_t *cobs_tmp, uint32_t cobs_cap) {
    uint32_t raw_len = 6u + (uint32_t)plen + 2u;
    if (raw_len > raw_cap) return 0u;
    raw_tmp[0] = 0x01u;
    raw_tmp[1] = type;
    raw_tmp[2] = (uint8_t)(seq & 0xFFu);
    raw_tmp[3] = (uint8_t)(seq >> 8);
    raw_tmp[4] = (uint8_t)(plen & 0xFFu);
    raw_tmp[5] = (uint8_t)(plen >> 8);
    for (uint32_t i = 0u; i < plen; ++i) raw_tmp[6u + i] = payload[i];
    uint16_t crc = eco_crc16_ccitt(raw_tmp, 6u + (uint32_t)plen);
    raw_tmp[6u + plen] = (uint8_t)(crc & 0xFFu);
    raw_tmp[7u + plen] = (uint8_t)(crc >> 8);
    uint32_t clen = eco_cobs_encode(raw_tmp, raw_len, cobs_tmp, cobs_cap - 1u);
    if (clen == 0u) return 0u;
    cobs_tmp[clen++] = 0x00u;
    return eco_uart1_tx_buf(cobs_tmp, clen, 200000u) == clen ? 1u : 0u;
}

#endif /* ECO_UART1_H */
