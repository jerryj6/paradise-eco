/*
 * PARASCREEN — Live Mac Sub-Display Streamer over UART1 (State 0xC08)
 *
 * Bespoke Aesthetic: Minimalist Graphite Studio Display Monitor
 *   - Matte space-gray chassis, macOS traffic-light dots, 4-bar baud signal meter
 *   - Animated optical pulse connecting mini Studio Display to Tama
 *   - Translucent-style floating corner HUD pill with live FPS, baud & bitrate sparkline
 *   - PSC1 protocol (COBS + CRC-16/CCITT-FALSE), 8x8 dirty-tile FILL/RLE16/RAW, 460k->2M bps
 *
 * HARDWARE SAFETY: UART1 header is 3.3 V TTL ONLY!
 */
#ifndef ECO_SCREEN_H
#define ECO_SCREEN_H

#include <stdint.h>

#define PSC_VER              0x01u
#define PSC_HELLO            0x01u
#define PSC_SET_BAUD         0x02u
#define PSC_TILE_DELTA       0x03u
#define PSC_PING             0x04u

#define PSC_HELLO_ACK        0x81u
#define PSC_BAUD_ACK         0x82u
#define PSC_INPUT_EVT        0x83u
#define PSC_PONG             0x84u
#define PSC_STATS            0x85u

#define PSC_TILE_RAW         0u
#define PSC_TILE_RLE16       1u
#define PSC_TILE_FILL        2u

#define PSC_RX_CAP           2304u
#define PSC_RAW_CAP          2304u

typedef struct {
    EcoUartBackup uart_bak;
    uint8_t  rx_cobs[PSC_RX_CAP];
    uint8_t  rx_raw[PSC_RAW_CAP];
    uint8_t  tx_raw[48];
    uint8_t  tx_cobs[64];
    uint16_t kbs_hist[12];
    uint32_t rx_len;
    uint32_t rx_overflow;
    uint32_t baud;
    uint32_t frames_rx;
    uint32_t bytes_rx;
    uint32_t tiles_rx;
    uint16_t crc_errs;
    uint16_t tx_seq;
    uint16_t next_rx_seq;
    uint16_t last_rx_frame;
    uint16_t fps_x10;
    uint16_t kbps;
    uint16_t win_frames;
    uint16_t win_ticks;
    uint32_t win_bytes;
    uint8_t  baud_code;
    uint8_t  connected;
    uint8_t  has_frame;
    uint8_t  show_hud;
    uint8_t  need_keyframe;
    uint8_t  hist_head;
    uint8_t  sync_protocol;
    uint8_t  receiving_keyframe;
    /* Each 8x8 tile retains eight RGB565 colors and 64 three-bit indices.
     * The stock renderer clears the display buffer between packets. */
    struct { uint16_t palette[8]; uint8_t indices[24]; } tiles[256];
} ScreenArena;

_Static_assert(sizeof(ScreenArena) <= PROG_ARENA_MAX, "ScreenArena must fit inside 16 KiB arena");

static uint32_t psc_baud_from_code(uint8_t code) {
    if (code == 1u) return 921600u;
    if (code == 2u) return 1500000u;
    if (code == 3u) return 2000000u;
    return 460800u;
}
static inline void psc_write_u16le(uint8_t *p, uint16_t v) { p[0]=(uint8_t)(v&0xFFu); p[1]=(uint8_t)(v>>8); }
static inline void psc_write_u32le(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
static inline uint16_t psc_read_u16le(const uint8_t *p) { return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8)); }

static void psc_send_pkt(ScreenArena *sa, uint8_t type, const uint8_t *payload, uint16_t plen) {
    eco_tmm_send(type, sa->tx_seq++, payload, plen, sa->tx_raw, sizeof(sa->tx_raw), sa->tx_cobs, sizeof(sa->tx_cobs));
}
static void psc_send_hello_ack(ScreenArena *sa) {
    uint8_t pl[6] = { 128u, 128u, 8u, sa->baud_code, PSC_VER, sa->need_keyframe };
    psc_send_pkt(sa, PSC_HELLO_ACK, pl, sizeof(pl));
}
static void psc_send_stats(ScreenArena *sa, uint16_t flags) {
    uint8_t pl[16];
    psc_write_u32le(&pl[0], sa->frames_rx);
    psc_write_u32le(&pl[4], sa->bytes_rx);
    psc_write_u32le(&pl[8], sa->tiles_rx);
    psc_write_u16le(&pl[12], sa->crc_errs);
    psc_write_u16le(&pl[14], flags);
    psc_send_pkt(sa, PSC_STATS, pl, sizeof(pl));
}
static void psc_send_input(ScreenArena *sa, int8_t dial_delta, uint8_t edges, uint8_t held, uint8_t view) {
    uint8_t pl[4] = { (uint8_t)dial_delta, edges, held, view };
    psc_send_pkt(sa, PSC_INPUT_EVT, pl, sizeof(pl));
}

static void psc_cache_tile(ScreenArena *sa, const uint16_t *fb, uint32_t tile) {
    const uint16_t *src = fb + (tile >> 4) * 1024u + (tile & 15u) * 8u;
    uint16_t *colors = sa->tiles[tile].palette;
    uint32_t count = 0u;
    for (uint32_t y = 0; y < 8; ++y) {
        uint32_t bits = 0;
        for (uint32_t x = 0; x < 8; ++x) {
            uint16_t color = src[y*128+x];
            uint32_t best = 0, distance = ~0u;
            for (uint32_t j = 0; j < count; ++j) {
                int r = (color >> 11) - (colors[j] >> 11);
                int g = ((color >> 5) & 63) - ((colors[j] >> 5) & 63);
                int b = (color & 31) - (colors[j] & 31);
                uint32_t d = 4*(r*r+b*b)+g*g;
                if (d < distance) { distance = d; best = j; }
                if (!d) break;
            }
            if (distance && count < 8) { best = count++; colors[best] = color; }
            bits |= best << (3*x);
        }
        for (uint32_t k = 0; k < 3; ++k) sa->tiles[tile].indices[3*y+k] = bits >> (8*k);
    }
}

static uint32_t psc_apply_tile(uint16_t *fb, uint8_t tile_idx, uint8_t enc,
                               const uint8_t *src, uint32_t avail, uint32_t *consumed) {
    uint32_t tx = (uint32_t)(tile_idx & 0x0Fu) * 8u;
    uint32_t ty = (uint32_t)(tile_idx >> 4) * 8u;
    if (enc == PSC_TILE_RAW) {
        if (avail < 128u) return 0u;
        for (uint32_t ry = 0u; ry < 8u; ++ry) {
            uint16_t *row = fb + (ty + ry) * 128u + tx;
            const uint8_t *sp = src + ry * 16u;
            for (uint32_t rx = 0u; rx < 8u; ++rx) row[rx] = psc_read_u16le(sp + rx * 2u);
        }
        *consumed = 128u; return 1u;
    }
    if (enc == PSC_TILE_FILL) {
        if (avail < 2u) return 0u;
        uint16_t col = psc_read_u16le(src);
        for (uint32_t ry = 0u; ry < 8u; ++ry) {
            uint16_t *row = fb + (ty + ry) * 128u + tx;
            for (uint32_t rx = 0u; rx < 8u; ++rx) row[rx] = col;
        }
        *consumed = 2u; return 1u;
    }
    if (enc == PSC_TILE_RLE16) {
        if (avail < 1u) return 0u;
        uint32_t npairs = src[0], need = 1u + npairs * 3u;
        if (avail < need) return 0u;
        uint32_t pos = 1u, px = 0u;
        for (uint32_t i = 0u; i < npairs; ++i) {
            uint32_t run = src[pos++]; uint16_t col = psc_read_u16le(src + pos); pos += 2u;
            while (run-- > 0u && px < 64u) { fb[(ty + (px >> 3)) * 128u + tx + (px & 7u)] = col; px++; }
        }
        *consumed = need; return (px == 64u) ? 1u : 0u;
    }
    return 0u;
}

static void psc_handle_frame(const EcoConfig *c, ScreenArena *sa, uint32_t raw_len, uint16_t frame) {
    if (raw_len < 8u || sa->rx_raw[0] != PSC_VER) { sa->crc_errs++; return; }
    uint8_t typ = sa->rx_raw[1];
    uint16_t plen = psc_read_u16le(&sa->rx_raw[4]);
    if ((uint32_t)plen + 8u != raw_len || psc_read_u16le(&sa->rx_raw[6u + plen]) != eco_crc16_ccitt(sa->rx_raw, 6u + plen)) {
        sa->crc_errs++; return;
    }
    const uint8_t *pl = &sa->rx_raw[6];
    if (typ == PSC_HELLO) {
        sa->connected = 1u; sa->need_keyframe = 1u; sa->has_frame = 0u;
        sa->sync_protocol = plen && (pl[0] & 1u);
        sa->receiving_keyframe = 0u;
        psc_send_hello_ack(sa);
    } else if (!sa->connected) {
        return;
    } else if (typ == PSC_SET_BAUD && plen >= 1u) {
        uint8_t code = pl[0] & 3u, ack[1] = { code };
        psc_send_pkt(sa, PSC_BAUD_ACK, ack, 1u);
        for (uint32_t i = 0u; i < 65536u; ++i) if (U1_LSR & U1_LSR_TEMT) break;
        sa->baud_code = code; sa->baud = psc_baud_from_code(code); eco_uart1_set_baud(sa->baud);
    } else if (typ == PSC_TILE_DELTA && plen >= 2u) {
        uint16_t *fb = prog_fb(c);
        uint32_t n_tiles = pl[0], frame_end = pl[1] & 1u, off = 2u, valid = 1u;
        uint16_t seq = psc_read_u16le(sa->rx_raw + 2);
        if (sa->sync_protocol) {
            if (pl[1] & 2u) {
                sa->receiving_keyframe = 1u;
            } else if (seq != sa->next_rx_seq) {
                sa->need_keyframe = 1u;
                sa->receiving_keyframe = 0u;
                sa->has_frame = 0u;
            }
            sa->next_rx_seq = (uint16_t)(seq + 1u);
            sa->last_rx_frame = frame;
            if (sa->need_keyframe && !sa->receiving_keyframe) return;
        }
        for (uint32_t i = 0u; i < n_tiles; ++i) {
            if (off + 2u > plen) { sa->crc_errs++; valid = 0u; break; }
            uint8_t tidx = pl[off++], enc = pl[off++]; uint32_t used = 0u;
            if (!psc_apply_tile(fb, tidx, enc, &pl[off], plen - off, &used)) { sa->crc_errs++; valid = 0u; break; }
            psc_cache_tile(sa, fb, tidx);
            off += used; sa->tiles_rx++;
        }
        sa->bytes_rx += raw_len; sa->win_bytes += raw_len;
        if (!valid || off != plen) {
            sa->need_keyframe = 1u;
            sa->receiving_keyframe = 0u;
            sa->has_frame = 0u;
        } else if (frame_end) {
            sa->frames_rx++; sa->win_frames++; sa->has_frame = 1u;
            sa->need_keyframe = 0u; sa->receiving_keyframe = 0u;
        }
    } else if (typ == PSC_PING && plen >= 4u) psc_send_pkt(sa, PSC_PONG, pl, 4u);
    sa->last_rx_frame = frame;
}

static uint32_t screen_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c); prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(ScreenArena));
    if (!mem) return 0u;
    ScreenArena *sa = (ScreenArena *)(uintptr_t)mem;
    sa->baud_code = 0u; sa->baud = 460800u; sa->show_hud = 1u; sa->need_keyframe = 1u;
    eco_uart1_open(&sa->uart_bak, sa->baud);
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void screen_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    ScreenArena *sa = (ScreenArena *)(uintptr_t)ps->arena_ptr;
    if (sa) { if (sa->connected) psc_send_input(sa, 0, 0x04u, 0u, 0xFFu); eco_uart1_close(&sa->uart_bak); }
    prog_arena_free(c, ps, 0u); prog_exit_to_menu(c, obj);
}

static void screen_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    ScreenArena *sa = (ScreenArena *)(uintptr_t)ps->arena_ptr;
    if (!sa) { screen_app_exit(c, obj); return; }
    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);
    if (fell & PIN_BIT_C) { screen_app_exit(c, obj); return; }
    uint8_t edges = 0u;
    if (fell & PIN_BIT_A) edges |= 0x01u;
    if (fell & PIN_BIT_B) { edges |= 0x02u; sa->show_hud ^= 1u; }
    if (fell & PIN_BIT_DIAL_CLICK) edges |= 0x08u;
    uint32_t p0 = REG_GPIO_P0_DATA;
    uint8_t held = ((!(p0 & PIN_BIT_A)) ? 1u : 0u) | ((!(p0 & PIN_BIT_B)) ? 2u : 0u) | ((!(p0 & PIN_BIT_DIAL_CLICK)) ? 8u : 0u);
    if (sa->connected && (dial != 0 || edges != 0u)) {
        int8_t d = (dial > 127) ? 127 : (dial < -128 ? -128 : (int8_t)dial);
        psc_send_input(sa, d, edges, held, sa->show_hud);
    }
    uint32_t budget = 16384u;
    while (budget-- > 0u && eco_uart1_rx_ready()) {
        uint8_t b = eco_uart1_rx_get();
        if (b == 0u) {
            if (!sa->rx_overflow && sa->rx_len > 0u) {
                uint32_t rlen = eco_cobs_decode(sa->rx_cobs, sa->rx_len, sa->rx_raw, PSC_RAW_CAP);
                if (rlen > 0u) psc_handle_frame(c, sa, rlen, ps->frame_cnt); else sa->crc_errs++;
            }
            sa->rx_len = 0u; sa->rx_overflow = 0u;
        } else if (sa->rx_len < PSC_RX_CAP) sa->rx_cobs[sa->rx_len++] = b;
        else sa->rx_overflow = 1u;
    }
    if (sa->connected && sa->sync_protocol && (uint16_t)(ps->frame_cnt - sa->last_rx_frame) >= 160u) {
        sa->connected = 0u; sa->has_frame = 0u; sa->rx_len = 0u; sa->rx_overflow = 0u;
        sa->baud_code = 0u; sa->baud = 460800u;
        eco_uart1_set_baud(sa->baud);
    }
    sa->win_ticks++;
    if (sa->win_ticks >= 30u) {
        sa->fps_x10 = (uint16_t)(sa->win_frames * 10u);
        sa->kbps = (uint16_t)(sa->win_bytes / 1024u);
        sa->kbs_hist[sa->hist_head % 12u] = sa->kbps;
        sa->hist_head = (uint8_t)((sa->hist_head + 1u) % 12u);
        if (sa->connected) psc_send_stats(sa, sa->need_keyframe && !sa->receiving_keyframe);
        sa->win_ticks = 0u; sa->win_frames = 0u; sa->win_bytes = 0u;
    }
    ps->frame_cnt++;
}

static void screen_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    ScreenArena *sa = (ScreenArena *)(uintptr_t)ps->arena_ptr;
    if (!sa) return;

    if (!sa->has_frame) {
        /* Minimalist Matte Space-Gray macOS Studio Display Aesthetic */
        prog_fill_screen(fb, 0x18E3u);
        eco_fb_rectfill(fb, 4, 4, 123, 123, 0x2104u);
        eco_fb_rect(fb, 4, 4, 123, 123, 0x528Au);
        /* Classic macOS traffic-light dots */
        eco_fb_rectfill(fb, 10, 10, 13, 13, 0xF989u);
        eco_fb_rectfill(fb, 17, 10, 20, 13, 0xFE44u);
        eco_fb_rectfill(fb, 24, 10, 27, 13, 0x272Au);
        /* 4-bar baud signal meter */
        uint8_t bars = (uint8_t)(sa->baud_code + 1u);
        for (int i = 0; i < 4; ++i) {
            int32_t bx = 104 + i * 4, bh = 3 + i * 2;
            eco_fb_rectfill(fb, bx, 17 - bh, bx + 2, 16, i < bars ? P_COL_GREEN : 0x4208u);
        }
        prog_text5x7_center(fb, 22, 0xE71Cu, "ParaScreen");

        /* Studio Display <-> Tama optical cable with animated pulse dot */
        eco_fb_rectfill(fb, 16, 40, 56, 66, 0x0842u);
        eco_fb_rect(fb, 16, 40, 56, 66, 0xDEDBu);
        eco_fb_rectfill(fb, 30, 67, 42, 70, 0x9CD3u);
        eco_fb_rectfill(fb, 24, 70, 48, 71, 0xDEDBu);
        eco_fb_rectfill(fb, 57, 53, 76, 54, 0x4208u);
        int32_t px = 57 + (int32_t)((ps->frame_cnt * 2u) % 18u);
        eco_fb_rectfill(fb, px, 52, px + 3, 55, sa->connected ? P_COL_GREEN : 0xE71Cu);
        eco_fb_rectfill(fb, 77, 38, 111, 70, 0x10A4u);
        eco_fb_rect(fb, 77, 38, 111, 70, 0xDEDBu);
        eco_fb_rectfill(fb, 83, 44, 105, 62, 0x0000u);
        prog_text5x7(fb, 85, 50, P_COL_CYAN, 0u, 0u, "128");

        prog_text5x7_center(fb, 80, sa->connected ? P_COL_GREEN : 0xFFFFu, sa->connected ? "LINKING" : "WAITING FOR HOST");
        char buf[20]; prog_fmt_u32(buf, sa->baud / 1000u); prog_fmt_str_cat(buf, sizeof(buf), "k  8x OSR");
        prog_text5x7_center(fb, 92, 0x9CD3u, buf);
        eco_fb_rectfill(fb, 14, 105, 113, 116, 0x3140u);
        prog_text5x7_center(fb, 107, 0xFE44u, "3.3V TTL ONLY");
        return;
    }

    for (uint32_t tile = 0; tile < 256; ++tile) {
        uint16_t *dst = fb + (tile >> 4) * 1024u + (tile & 15u) * 8u;
        for (uint32_t y = 0; y < 8; ++y) {
            const uint8_t *p = &sa->tiles[tile].indices[3*y];
            uint32_t bits = p[0] | (p[1] << 8) | (p[2] << 16);
            for (uint32_t x = 0; x < 8; ++x)
                dst[y*128+x] = sa->tiles[tile].palette[(bits >> (3*x)) & 7u];
        }
    }

    /* Live floating pill overlay (tiny, non-intrusive Studio HUD!) */
    if (sa->show_hud) {
        eco_fb_rectfill(fb, 2, 2, 82, 12, 0x1082u);
        eco_fb_rect(fb, 2, 2, 82, 12, 0x4208u);
        char buf[16]; prog_fmt_u32(buf, sa->fps_x10 / 10u); prog_fmt_str_cat(buf, sizeof(buf), "f ");
        char t[8]; prog_fmt_u32(t, sa->baud / 1000u); prog_fmt_str_cat(buf, sizeof(buf), t); prog_fmt_str_cat(buf, sizeof(buf), "k");
        prog_text5x7(fb, 5, 4, P_COL_GREEN, 0u, 0u, buf);
        /* 12-sample bitrate micro-bars on right side of pill */
        for (uint32_t i = 0u; i < 12u; ++i) {
            uint16_t kv = sa->kbs_hist[(sa->hist_head + i) % 12u];
            int32_t h = (int32_t)(kv > 64u ? 7u : (kv / 9u));
            if (h > 0) eco_fb_rectfill(fb, 57 + (int32_t)i * 2, 10 - h, 57 + (int32_t)i * 2, 10, P_COL_CYAN);
        }
    }
}

#endif /* ECO_SCREEN_H */
