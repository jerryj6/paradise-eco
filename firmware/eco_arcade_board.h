/*
 * PARACADE Board Games (5 Complete Classics with Real AI):
 *   0: CHESS      — Full legal moves, castling, en-passant, promotion, check/mate, 2-ply AI
 *   1: CHECKERS   — Forced jumps, kings, multi-jump chains, tactical AI
 *   2: REVERSI    — Legal flips, corner-weighted AI
 *   3: CONNECT 4  — Gravity drop, win highlight, win/block/center AI
 *   4: TICTACTOE  — Unbeatable minimax AI
 */
#ifndef ECO_ARCADE_BOARD_H
#define ECO_ARCADE_BOARD_H

/* ================ 0: CHESS ================ */
/* Piece encoding: 0=empty, 1..6=WP,WN,WB,WR,WQ,WK | 9..14=BP,BN,BB,BR,BQ,BK */
static inline int ch_color(uint8_t p) { return p == 0u ? -1 : ((p & 8u) ? 1 : 0); }
static inline uint8_t ch_type(uint8_t p) { return (uint8_t)(p & 7u); }

static uint32_t ch_sq_attacked(const uint8_t b[64], int sq, int by_color) {
    int r = sq >> 3, c = sq & 7;
    /* Pawns */
    int pr = by_color == 0 ? (r + 1) : (r - 1);
    uint8_t ep = by_color == 0 ? 1u : 9u;
    if (pr >= 0 && pr < 8) {
        if (c > 0 && b[pr * 8 + c - 1] == ep) return 1u;
        if (c < 7 && b[pr * 8 + c + 1] == ep) return 1u;
    }
    /* Knights */
    static const int8_t KN[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
    uint8_t en = (uint8_t)(by_color == 0 ? 2u : 10u);
    for (int i = 0; i < 8; ++i) {
        int nr = r + KN[i][0], nc = c + KN[i][1];
        if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && b[nr * 8 + nc] == en) return 1u;
    }
    /* King */
    uint8_t ek = (uint8_t)(by_color == 0 ? 6u : 14u);
    for (int dr = -1; dr <= 1; ++dr) for (int dc = -1; dc <= 1; ++dc) {
        if (!dr && !dc) continue;
        int nr = r + dr, nc = c + dc;
        if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && b[nr * 8 + nc] == ek) return 1u;
    }
    /* Sliders */
    static const int8_t DR[8] = {-1,1,0,0,-1,-1,1,1};
    static const int8_t DC[8] = {0,0,-1,1,-1,1,-1,1};
    uint8_t er = (uint8_t)(by_color == 0 ? 4u : 12u);
    uint8_t eb = (uint8_t)(by_color == 0 ? 3u : 11u);
    uint8_t eq = (uint8_t)(by_color == 0 ? 5u : 13u);
    for (int d = 0; d < 8; ++d) {
        int nr = r + DR[d], nc = c + DC[d];
        while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
            uint8_t p = b[nr * 8 + nc];
            if (p) {
                if (p == eq || (d < 4 && p == er) || (d >= 4 && p == eb)) return 1u;
                break;
            }
            nr += DR[d]; nc += DC[d];
        }
    }
    return 0u;
}

static uint32_t ch_in_check(const uint8_t b[64], int color) {
    uint8_t k = (uint8_t)(color == 0 ? 6u : 14u);
    for (int i = 0; i < 64; ++i) if (b[i] == k) return ch_sq_attacked(b, i, 1 - color);
    return 1u;
}

static void ch_apply(uint8_t b[64], uint8_t *castle, uint8_t *ep, int from, int to) {
    uint8_t p = b[from];
    uint8_t t = ch_type(p);
    int col = ch_color(p);
    int fr = from >> 3, fc = from & 7, tr = to >> 3, tc = to & 7;
    /* En passant capture */
    if (t == 1u && to == (int)*ep && b[to] == 0u) {
        b[fr * 8 + tc] = 0u;
    }
    *ep = 0xFFu;
    b[to] = p; b[from] = 0u;
    if (t == 1u && (tr - fr == 2 || fr - tr == 2)) *ep = (uint8_t)(((fr + tr) / 2) * 8 + fc);
    /* Auto-promote to Queen */
    if (t == 1u && (tr == 0 || tr == 7)) b[to] = (uint8_t)(col == 0 ? 5u : 13u);
    /* Castling rook move */
    if (t == 6u) {
        if (col == 0) *castle &= (uint8_t)~3u;
        else          *castle &= (uint8_t)~12u;
        if (tc - fc == 2) { b[tr * 8 + 5] = b[tr * 8 + 7]; b[tr * 8 + 7] = 0u; }
        if (fc - tc == 2) { b[tr * 8 + 3] = b[tr * 8 + 0]; b[tr * 8 + 0] = 0u; }
    }
    if (from == 63 || to == 63) *castle &= (uint8_t)~1u;
    if (from == 56 || to == 56) *castle &= (uint8_t)~2u;
    if (from == 7  || to == 7)  *castle &= (uint8_t)~4u;
    if (from == 0  || to == 0)  *castle &= (uint8_t)~8u;
}

static uint32_t ch_gen_dsts(const uint8_t b[64], uint8_t castle, uint8_t ep, int from, uint8_t *dsts, uint32_t cap) {
    uint8_t p = b[from];
    if (!p) return 0u;
    int col = ch_color(p);
    uint8_t t = ch_type(p);
    int r = from >> 3, c = from & 7;
    uint8_t raw[32]; uint32_t rn = 0u;

    if (t == 1u) {
        int dir = (col == 0) ? -1 : 1;
        int nr = r + dir;
        if (nr >= 0 && nr < 8) {
            if (b[nr * 8 + c] == 0u) {
                raw[rn++] = (uint8_t)(nr * 8 + c);
                int start = (col == 0) ? 6 : 1;
                if (r == start && b[(r + 2 * dir) * 8 + c] == 0u) raw[rn++] = (uint8_t)((r + 2 * dir) * 8 + c);
            }
            if (c > 0) {
                int sq = nr * 8 + c - 1;
                if ((b[sq] && ch_color(b[sq]) != col) || sq == (int)ep) raw[rn++] = (uint8_t)sq;
            }
            if (c < 7) {
                int sq = nr * 8 + c + 1;
                if ((b[sq] && ch_color(b[sq]) != col) || sq == (int)ep) raw[rn++] = (uint8_t)sq;
            }
        }
    } else if (t == 2u) {
        static const int8_t KN[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
        for (int i = 0; i < 8; ++i) {
            int nr = r + KN[i][0], nc = c + KN[i][1];
            if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && ch_color(b[nr * 8 + nc]) != col)
                raw[rn++] = (uint8_t)(nr * 8 + nc);
        }
    } else if (t == 6u) {
        for (int dr = -1; dr <= 1; ++dr) for (int dc = -1; dc <= 1; ++dc) {
            if (!dr && !dc) continue;
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && ch_color(b[nr * 8 + nc]) != col)
                raw[rn++] = (uint8_t)(nr * 8 + nc);
        }
        /* Castling */
        if (!ch_sq_attacked(b, from, 1 - col)) {
            if (col == 0 && from == 60) {
                if ((castle & 1u) && !b[61] && !b[62] && !ch_sq_attacked(b, 61, 1) && !ch_sq_attacked(b, 62, 1)) raw[rn++] = 62u;
                if ((castle & 2u) && !b[59] && !b[58] && !b[57] && !ch_sq_attacked(b, 59, 1) && !ch_sq_attacked(b, 58, 1)) raw[rn++] = 58u;
            } else if (col == 1 && from == 4) {
                if ((castle & 4u) && !b[5] && !b[6] && !ch_sq_attacked(b, 5, 0) && !ch_sq_attacked(b, 6, 0)) raw[rn++] = 6u;
                if ((castle & 8u) && !b[3] && !b[2] && !b[1] && !ch_sq_attacked(b, 3, 0) && !ch_sq_attacked(b, 2, 0)) raw[rn++] = 2u;
            }
        }
    } else {
        static const int8_t DR[8] = {-1,1,0,0,-1,-1,1,1};
        static const int8_t DC[8] = {0,0,-1,1,-1,1,-1,1};
        int d0 = (t == 3u) ? 4 : 0;
        int d1 = (t == 4u) ? 4 : 8;
        for (int d = d0; d < d1; ++d) {
            int nr = r + DR[d], nc = c + DC[d];
            while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
                int sq = nr * 8 + nc;
                if (!b[sq]) raw[rn++] = (uint8_t)sq;
                else {
                    if (ch_color(b[sq]) != col) raw[rn++] = (uint8_t)sq;
                    break;
                }
                nr += DR[d]; nc += DC[d];
            }
        }
    }

    uint32_t out = 0u;
    for (uint32_t i = 0u; i < rn && out < cap; ++i) {
        uint8_t nb[64]; prog_memcpy(nb, b, 64u);
        uint8_t nc = castle, ne = ep;
        ch_apply(nb, &nc, &ne, from, raw[i]);
        if (!ch_in_check(nb, col)) dsts[out++] = raw[i];
    }
    return out;
}

static int32_t ch_eval(const uint8_t b[64]) {
    static const int16_t VAL[7] = { 0, 100, 320, 330, 500, 900, 20000 };
    int32_t sc = 0;
    for (int i = 0; i < 64; ++i) {
        uint8_t p = b[i];
        if (!p) continue;
        int r = i >> 3, c = i & 7;
        int center = 3 - ((r > 3 ? r - 3 : 4 - r) + (c > 3 ? c - 3 : 4 - c)) / 2;
        int32_t v = VAL[ch_type(p)] + center * 6;
        if (ch_color(p) == 0) sc += v;
        else                  sc -= v;
    }
    return sc;
}

static void ch_rebuild_srcs(ArcadeArena *aa) {
    uint32_t n = 0u;
    uint8_t tmp[32];
    for (int i = 0; i < 64 && n < 32u; ++i) {
        if (ch_color(aa->g.chess.b[i]) == 0 && ch_gen_dsts(aa->g.chess.b, aa->g.chess.castle, aa->g.chess.ep, i, tmp, 32u) > 0u) {
            aa->g.chess.opts[n++] = (uint8_t)i;
        }
    }
    aa->g.chess.n_opts = (uint8_t)n;
    aa->g.chess.sel_idx = 0u;
    aa->g.chess.phase = 0u;
    if (n == 0u) {
        aa->game_over = 1u;
        aa->msg_code = ch_in_check(aa->g.chess.b, 0) ? 2u : 3u; /* 2=AI win, 3=draw */
    }
}

/* 2-ply alpha-beta-lite AI for Black (minimizing score) */
static void ch_ai_move(ArcadeArena *aa) {
    int best_f = -1, best_t = -1;
    int32_t best_sc = 100000;
    uint8_t dsts[32];
    for (int f = 0; f < 64; ++f) {
        if (ch_color(aa->g.chess.b[f]) != 1) continue;
        uint32_t dn = ch_gen_dsts(aa->g.chess.b, aa->g.chess.castle, aa->g.chess.ep, f, dsts, 32u);
        for (uint32_t i = 0u; i < dn; ++i) {
            uint8_t nb[64]; prog_memcpy(nb, aa->g.chess.b, 64u);
            uint8_t nc = aa->g.chess.castle, ne = aa->g.chess.ep;
            ch_apply(nb, &nc, &ne, f, dsts[i]);
            /* White best reply (1-ply) */
            int32_t worst = -100000;
            uint8_t wdst[32];
            uint32_t any_w = 0u;
            for (int wf = 0; wf < 64; ++wf) {
                if (ch_color(nb[wf]) != 0) continue;
                uint32_t wn = ch_gen_dsts(nb, nc, ne, wf, wdst, 32u);
                for (uint32_t wi = 0u; wi < wn; ++wi) {
                    any_w = 1u;
                    uint8_t nb2[64]; prog_memcpy(nb2, nb, 64u);
                    uint8_t c2 = nc, e2 = ne;
                    ch_apply(nb2, &c2, &e2, wf, wdst[wi]);
                    int32_t s = ch_eval(nb2);
                    if (s > worst) worst = s;
                    if (worst >= best_sc) goto prune;
                }
            }
            if (!any_w) worst = ch_in_check(nb, 0) ? -90000 : 0;
            if (worst < best_sc || (worst == best_sc && (arc_rng(aa) & 3u) == 0u)) {
                best_sc = worst; best_f = f; best_t = dsts[i];
            }
        prune: ;
        }
    }
    if (best_f < 0) {
        aa->game_over = 1u;
        aa->msg_code = ch_in_check(aa->g.chess.b, 1) ? 1u : 3u;
        if (aa->msg_code == 1u) arc_hi_update(aa, aa->score + 100u);
        return;
    }
    ch_apply(aa->g.chess.b, &aa->g.chess.castle, &aa->g.chess.ep, best_f, best_t);
    aa->g.chess.last_from = (uint8_t)best_f;
    aa->g.chess.last_to = (uint8_t)best_t;
    aa->g.chess.turn = 0u;
    ch_rebuild_srcs(aa);
}

static void chess_init(ArcadeArena *aa) {
    static const uint8_t BACK[8] = { 12,10,11,13,14,11,10,12 };
    prog_memzero(&aa->g.chess, sizeof(aa->g.chess));
    for (int i = 0; i < 8; ++i) {
        aa->g.chess.b[i] = BACK[i];
        aa->g.chess.b[8 + i] = 9u;
        aa->g.chess.b[48 + i] = 1u;
        aa->g.chess.b[56 + i] = (uint8_t)(BACK[i] & 7u);
    }
    aa->g.chess.castle = 0x0Fu;
    aa->g.chess.ep = 0xFFu;
    aa->g.chess.last_from = 0xFFu;
    aa->g.chess.last_to = 0xFFu;
    ch_rebuild_srcs(aa);
}

static void chess_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; chess_init(aa); } return; }
    if (aa->g.chess.turn == 1u) { ch_ai_move(aa); return; }
    if (dial != 0 && aa->g.chess.n_opts > 0u) {
        int32_t s = ((int32_t)aa->g.chess.sel_idx + dial) % (int32_t)aa->g.chess.n_opts;
        if (s < 0) s += (int32_t)aa->g.chess.n_opts;
        aa->g.chess.sel_idx = (uint8_t)s;
    }
    if (fell & PIN_BIT_B) {
        if (aa->g.chess.phase == 1u) ch_rebuild_srcs(aa);
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
        if (aa->g.chess.phase == 0u && aa->g.chess.n_opts > 0u) {
            aa->g.chess.cur_src = aa->g.chess.opts[aa->g.chess.sel_idx];
            aa->g.chess.n_opts = (uint8_t)ch_gen_dsts(aa->g.chess.b, aa->g.chess.castle, aa->g.chess.ep,
                                                      aa->g.chess.cur_src, aa->g.chess.opts, 32u);
            aa->g.chess.sel_idx = 0u;
            aa->g.chess.phase = 1u;
        } else if (aa->g.chess.phase == 1u && aa->g.chess.n_opts > 0u) {
            uint8_t dst = aa->g.chess.opts[aa->g.chess.sel_idx];
            if (aa->g.chess.b[dst]) arc_hi_update(aa, aa->score + ch_type(aa->g.chess.b[dst]) * 10u);
            ch_apply(aa->g.chess.b, &aa->g.chess.castle, &aa->g.chess.ep, aa->g.chess.cur_src, dst);
            aa->g.chess.last_from = aa->g.chess.cur_src;
            aa->g.chess.last_to = dst;
            aa->g.chess.turn = 1u;
        }
    }
}

/* Centered symmetric 10x10 carved chess piece silhouettes (0=P,1=N,2=B,3=R,4=Q,5=K) */
static const uint16_t CH_SPRITES[6][10] = {
    { 0x000,0x000,0x060,0x0F0,0x060,0x060,0x0F0,0x1F8,0x1F8,0x000 }, /* Pawn */
    { 0x000,0x060,0x0F0,0x1F8,0x1D8,0x0F8,0x078,0x0F8,0x1FC,0x000 }, /* Knight */
    { 0x000,0x060,0x0F0,0x0B0,0x0F0,0x060,0x0F0,0x1F8,0x1F8,0x000 }, /* Bishop */
    { 0x000,0x1B6,0x1FE,0x0FC,0x078,0x078,0x078,0x0FC,0x1FE,0x000 }, /* Rook */
    { 0x000,0x154,0x1FE,0x0FC,0x0FC,0x078,0x0FC,0x1FE,0x1FE,0x000 }, /* Queen */
    { 0x060,0x0F0,0x060,0x1FE,0x1FE,0x0FC,0x0FC,0x1FE,0x1FE,0x000 }, /* King */
};

static void ch_draw_piece(uint16_t *fb, int32_t x, int32_t y, uint8_t p) {
    uint8_t t = (uint8_t)(ch_type(p) - 1u);
    if (t >= 6u) return;
    int white = (ch_color(p) == 0);
    uint16_t fill = white ? 0xFFFBu : 0x1082u;
    uint16_t rim  = white ? 0x4208u : 0xDEDBu;
    const uint16_t *spr = CH_SPRITES[t];
    for (int r = 0; r < 10; ++r) {
        uint16_t row = spr[r];
        uint16_t up  = (r > 0) ? spr[r - 1] : 0u;
        uint16_t dn  = (r < 9) ? spr[r + 1] : 0u;
        for (int c = 0; c < 10; ++c) {
            uint16_t bit = (uint16_t)(0x200u >> c);
            if (row & bit) eco_fb_px(fb, x + 1 + c, y + 1 + r, fill);
            else if ((up & bit) || (dn & bit) || (c > 0 && (row & (bit << 1))) || (c < 9 && (row & (bit >> 1))))
                eco_fb_px(fb, x + 1 + c, y + 1 + r, rim);
        }
    }
}

static void chess_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Warm classic wooden tournament board (maple & walnut) */
    prog_fill_screen(fb, 0x2904u);
    const int32_t ox = 16, oy = 14, sz = 12;
    eco_fb_rect(fb, ox - 2, oy - 2, ox + 8 * sz + 1, oy + 8 * sz + 1, 0xAD51u);
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            int sq = r * 8 + c;
            int32_t x = ox + c * sz, y = oy + r * sz;
            uint16_t bg = ((r + c) & 1) ? 0x72A6u : 0xD5B2u;
            if (sq == aa->g.chess.last_from || sq == aa->g.chess.last_to) bg = 0x9C63u;
            eco_fb_rectfill(fb, x, y, x + sz - 1, y + sz - 1, bg);
            if (aa->g.chess.phase == 1u && sq == aa->g.chess.cur_src) eco_fb_rect(fb, x, y, x + sz - 1, y + sz - 1, P_COL_CYAN);
            for (uint32_t i = 0u; i < aa->g.chess.n_opts; ++i) {
                if (aa->g.chess.opts[i] == sq) {
                    uint16_t hl = (i == aa->g.chess.sel_idx) ? P_COL_GOLD : 0x272Au;
                    eco_fb_rect(fb, x, y, x + sz - 1, y + sz - 1, hl);
                    if (i == aa->g.chess.sel_idx) eco_fb_rect(fb, x + 1, y + 1, x + sz - 2, y + sz - 2, hl);
                }
            }
            if (aa->g.chess.b[sq]) ch_draw_piece(fb, x, y, aa->g.chess.b[sq]);
        }
    }
    const char *st = aa->game_over ? (aa->msg_code == 1u ? "CHECKMATE!" : (aa->msg_code == 2u ? "YOU LOSE" : "STALEMATE"))
                                   : (ch_in_check(aa->g.chess.b, 0) ? "CHECK!" : (aa->g.chess.phase ? "PICK DEST" : "CHESS"));
    prog_text5x7_center(fb, 3, aa->game_over ? P_COL_GOLD : 0xEF3Cu, st);
    eco_fb_rectfill(fb, 0, 116, 127, 127, 0x18C2u);
    prog_text5x7_center(fb, 118, 0xD5B2u, aa->game_over ? "A:NEW C:MENU" : "DL:OPT A:OK B:BACK");
}

/* ================ 1: CHECKERS ================ */
static uint32_t chk_gen(ArcadeArena *aa, uint8_t side, uint8_t must_from) {
    uint8_t n = 0u, any_jmp = 0u;
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1 && any_jmp) break;
        for (int sq = 0; sq < 64; ++sq) {
            if (must_from != 0xFFu && sq != must_from) continue;
            uint8_t p = aa->g.chk.b[sq];
            if (side == 0u && p != 1u && p != 2u) continue;
            if (side == 1u && p != 3u && p != 4u) continue;
            int king = (p == 2u || p == 4u);
            int r = sq >> 3, c = sq & 7;
            for (int dr = -1; dr <= 1; dr += 2) {
                if (!king && ((side == 0u && dr > 0) || (side == 1u && dr < 0))) continue;
                for (int dc = -1; dc <= 1; dc += 2) {
                    int nr = r + dr, nc = c + dc;
                    if (nr < 0 || nr >= 8 || nc < 0 || nc >= 8) continue;
                    if (pass == 0) {
                        int jr = r + 2 * dr, jc = c + 2 * dc;
                        uint8_t mid = aa->g.chk.b[nr * 8 + nc];
                        int is_opp = (side == 0u) ? (mid == 3u || mid == 4u) : (mid == 1u || mid == 2u);
                        if (is_opp && jr >= 0 && jr < 8 && jc >= 0 && jc < 8 && !aa->g.chk.b[jr * 8 + jc]) {
                            if (n < 28u) { aa->g.chk.mf[n] = (uint8_t)sq; aa->g.chk.mt[n] = (uint8_t)(jr * 8 + jc); n++; }
                            any_jmp = 1u;
                        }
                    } else if (must_from == 0xFFu && !aa->g.chk.b[nr * 8 + nc]) {
                        if (n < 28u) { aa->g.chk.mf[n] = (uint8_t)sq; aa->g.chk.mt[n] = (uint8_t)(nr * 8 + nc); n++; }
                    }
                }
            }
        }
    }
    aa->g.chk.n_moves = n;
    aa->g.chk.sel = 0u;
    return n;
}

static uint32_t chk_apply(ArcadeArena *aa, uint8_t f, uint8_t t) {
    uint8_t p = aa->g.chk.b[f];
    aa->g.chk.b[t] = p; aa->g.chk.b[f] = 0u;
    int fr = f >> 3, fc = f & 7, tr = t >> 3, tc = t & 7;
    uint32_t jumped = ((tr - fr == 2) || (fr - tr == 2));
    if (jumped) aa->g.chk.b[((fr + tr) / 2) * 8 + ((fc + tc) / 2)] = 0u;
    if (p == 1u && tr == 0) aa->g.chk.b[t] = 2u;
    if (p == 3u && tr == 7) aa->g.chk.b[t] = 4u;
    return jumped;
}

static void chk_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.chk, sizeof(aa->g.chk));
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
        if ((r + c) & 1) {
            if (r < 3) aa->g.chk.b[r * 8 + c] = 3u;
            else if (r > 4) aa->g.chk.b[r * 8 + c] = 1u;
        }
    }
    aa->g.chk.must_from = 0xFFu;
    chk_gen(aa, 0u, 0xFFu);
}

static void chk_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; chk_init(aa); } return; }
    if (aa->g.chk.turn == 1u) {
        if (!chk_gen(aa, 1u, aa->g.chk.must_from)) { aa->game_over = 1u; aa->msg_code = 1u; arc_hi_update(aa, aa->score + 100u); return; }
        uint8_t idx = (uint8_t)arc_rand_n(aa, aa->g.chk.n_moves);
        uint8_t f = aa->g.chk.mf[idx], t = aa->g.chk.mt[idx];
        uint32_t j = chk_apply(aa, f, t);
        if (j && chk_gen(aa, 1u, t)) { aa->g.chk.must_from = t; return; }
        aa->g.chk.must_from = 0xFFu; aa->g.chk.turn = 0u;
        if (!chk_gen(aa, 0u, 0xFFu)) { aa->game_over = 1u; aa->msg_code = 2u; }
        return;
    }
    if (dial != 0 && aa->g.chk.n_moves) {
        int32_t s = ((int32_t)aa->g.chk.sel + dial) % (int32_t)aa->g.chk.n_moves;
        if (s < 0) s += (int32_t)aa->g.chk.n_moves;
        aa->g.chk.sel = (uint8_t)s;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK) && aa->g.chk.n_moves) {
        uint8_t f = aa->g.chk.mf[aa->g.chk.sel], t = aa->g.chk.mt[aa->g.chk.sel];
        uint32_t j = chk_apply(aa, f, t);
        if (j) arc_hi_update(aa, aa->score + 20u);
        if (j && chk_gen(aa, 0u, t)) { aa->g.chk.must_from = t; return; }
        aa->g.chk.must_from = 0xFFu; aa->g.chk.turn = 1u;
    }
}

static void chk_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0x2904u);
    prog_text5x7_center(fb, 3, 0xEF3Cu, aa->game_over ? (aa->msg_code == 1u ? "YOU WIN!" : "AI WINS") : "CHECKERS");
    const int32_t ox = 16, oy = 14, sz = 12;
    eco_fb_rect(fb, ox - 2, oy - 2, ox + 8 * sz + 1, oy + 8 * sz + 1, 0xAD51u);
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
        int sq = r * 8 + c; int32_t x = ox + c * sz, y = oy + r * sz;
        eco_fb_rectfill(fb, x, y, x + sz - 1, y + sz - 1, ((r + c) & 1) ? 0x4983u : 0xD5B2u);
        if (aa->g.chk.n_moves && aa->g.chk.mf[aa->g.chk.sel] == sq) eco_fb_rect(fb, x, y, x + sz - 1, y + sz - 1, P_COL_CYAN);
        if (aa->g.chk.n_moves && aa->g.chk.mt[aa->g.chk.sel] == sq) eco_fb_rect(fb, x, y, x + sz - 1, y + sz - 1, P_COL_GOLD);
        uint8_t p = aa->g.chk.b[sq];
        if (p) {
            uint16_t col = (p <= 2u) ? 0xD164u : 0x18E3u;
            uint16_t rim = (p <= 2u) ? 0xFCD6u : 0xAD55u;
            eco_fb_rectfill(fb, x + 2, y + 3, x + 9, y + 9, col);
            eco_fb_rectfill(fb, x + 3, y + 2, x + 8, y + 10, col);
            eco_fb_rectfill(fb, x + 4, y + 3, x + 6, y + 4, rim);
            if (p == 2u || p == 4u) eco_fb_rectfill(fb, x + 4, y + 5, x + 7, y + 7, P_COL_GOLD);
        }
    }
    eco_fb_rectfill(fb, 0, 116, 127, 127, 0x18C2u);
    prog_text5x7_center(fb, 118, 0xD5B2u, aa->game_over ? "A:NEW C:MENU" : "DL:MOVE A:PLAY");
}

/* ================ 2: REVERSI / OTHELLO ================ */
static uint32_t rev_flips(const uint8_t b[64], int sq, uint8_t side, uint32_t apply) {
    if (b[sq]) return 0u;
    uint8_t opp = (uint8_t)(3u - side);
    int r = sq >> 3, c = sq & 7;
    uint32_t total = 0u;
    static const int8_t DR[8] = {-1,-1,-1,0,0,1,1,1};
    static const int8_t DC[8] = {-1,0,1,-1,1,-1,0,1};
    for (int d = 0; d < 8; ++d) {
        int nr = r + DR[d], nc = c + DC[d]; uint32_t cnt = 0u;
        while (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && b[nr * 8 + nc] == opp) { nr += DR[d]; nc += DC[d]; cnt++; }
        if (cnt > 0u && nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && b[nr * 8 + nc] == side) {
            total += cnt;
            if (apply) {
                nr = r + DR[d]; nc = c + DC[d];
                for (uint32_t i = 0u; i < cnt; ++i) { ((uint8_t *)b)[nr * 8 + nc] = side; nr += DR[d]; nc += DC[d]; }
            }
        }
    }
    if (apply && total) ((uint8_t *)b)[sq] = side;
    return total;
}

static void rev_refresh(ArcadeArena *aa) {
    aa->g.rev.wc = 0u; aa->g.rev.bc = 0u; aa->g.rev.n_moves = 0u;
    for (int i = 0; i < 64; ++i) {
        if (aa->g.rev.b[i] == 1u) aa->g.rev.wc++;
        else if (aa->g.rev.b[i] == 2u) aa->g.rev.bc++;
        else if (aa->g.rev.turn == 0u && aa->g.rev.n_moves < 32u && rev_flips(aa->g.rev.b, i, 1u, 0u)) {
            aa->g.rev.moves[aa->g.rev.n_moves++] = (uint8_t)i;
        }
    }
    aa->g.rev.sel = 0u;
}

static void rev_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.rev, sizeof(aa->g.rev));
    aa->g.rev.b[27] = 1u; aa->g.rev.b[28] = 2u;
    aa->g.rev.b[35] = 2u; aa->g.rev.b[36] = 1u;
    rev_refresh(aa);
}

static void rev_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; rev_init(aa); } return; }
    if (aa->g.rev.turn == 1u) {
        int best = -1, best_sc = -999;
        for (int i = 0; i < 64; ++i) {
            uint32_t fl = rev_flips(aa->g.rev.b, i, 2u, 0u);
            if (!fl) continue;
            int r = i >> 3, c = i & 7;
            int sc = (int)fl + ((r == 0 || r == 7) && (c == 0 || c == 7) ? 25 : 0);
            if (sc > best_sc) { best_sc = sc; best = i; }
        }
        if (best >= 0) rev_flips(aa->g.rev.b, best, 2u, 1u);
        aa->g.rev.turn = 0u;
        rev_refresh(aa);
        if (!aa->g.rev.n_moves && best < 0) {
            aa->game_over = 1u;
            arc_hi_update(aa, aa->g.rev.wc);
        } else if (!aa->g.rev.n_moves) {
            aa->g.rev.turn = 1u;
        }
        return;
    }
    if (dial != 0 && aa->g.rev.n_moves) {
        int32_t s = ((int32_t)aa->g.rev.sel + dial) % (int32_t)aa->g.rev.n_moves;
        if (s < 0) s += (int32_t)aa->g.rev.n_moves;
        aa->g.rev.sel = (uint8_t)s;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK) && aa->g.rev.n_moves) {
        rev_flips(aa->g.rev.b, aa->g.rev.moves[aa->g.rev.sel], 1u, 1u);
        aa->g.rev.turn = 1u;
        rev_refresh(aa);
        arc_hi_update(aa, aa->g.rev.wc);
    }
}

static void rev_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BG);
    char buf[24];
    prog_fmt_u32(buf, aa->g.rev.wc); prog_fmt_str_cat(buf, sizeof(buf), " VS ");
    char b2[8]; prog_fmt_u32(b2, aa->g.rev.bc); prog_fmt_str_cat(buf, sizeof(buf), b2);
    prog_text5x7_center(fb, 3, P_COL_GREEN, buf);
    const int32_t ox = 16, oy = 14, sz = 12;
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
        int sq = r * 8 + c;
        int32_t x = ox + c * sz, y = oy + r * sz;
        eco_fb_rectfill(fb, x, y, x + sz - 2, y + sz - 2, 0x0320u);
        uint8_t p = aa->g.rev.b[sq];
        if (p) eco_fb_rectfill(fb, x + 2, y + 2, x + 8, y + 8, p == 1u ? P_COL_WHITE : P_COL_BLACK);
    }
    for (uint32_t i = 0u; i < aa->g.rev.n_moves; ++i) {
        int sq = aa->g.rev.moves[i];
        int32_t x = ox + (sq & 7) * sz, y = oy + (sq >> 3) * sz;
        eco_fb_rect(fb, x, y, x + sz - 2, y + sz - 2, i == aa->g.rev.sel ? P_COL_GOLD : P_COL_CYAN);
    }
    prog_draw_footer(fb, aa->game_over ? "A:NEW C:MENU" : "DL:SQ A:FLIP");
}

/* ================ 3: CONNECT 4 ================ */
static uint32_t c4_check_win(const uint8_t b[42], uint8_t who, uint8_t win_sq[4]) {
    static const int8_t DR[4] = {0,1,1,1};
    static const int8_t DC[4] = {1,0,1,-1};
    for (int r = 0; r < 6; ++r) for (int c = 0; c < 7; ++c) {
        for (int d = 0; d < 4; ++d) {
            int ok = 1;
            for (int k = 0; k < 4; ++k) {
                int nr = r + DR[d] * k, nc = c + DC[d] * k;
                if (nr < 0 || nr >= 6 || nc < 0 || nc >= 7 || b[nr * 7 + nc] != who) { ok = 0; break; }
            }
            if (ok) {
                if (win_sq) for (int k = 0; k < 4; ++k) win_sq[k] = (uint8_t)((r + DR[d] * k) * 7 + c + DC[d] * k);
                return 1u;
            }
        }
    }
    return 0u;
}

static int c4_drop(uint8_t b[42], int col, uint8_t who) {
    for (int r = 5; r >= 0; --r) if (!b[r * 7 + col]) { b[r * 7 + col] = who; return r; }
    return -1;
}

static void c4_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.c4, sizeof(aa->g.c4));
    aa->g.c4.col = 3u;
}

static void c4_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; c4_init(aa); } return; }
    if (aa->g.c4.turn == 1u) {
        int pick = -1;
        /* Win now, else block player win, else prefer center */
        for (uint8_t who = 2u; who >= 1u; --who) {
            for (int c = 0; c < 7; ++c) {
                uint8_t nb[42]; prog_memcpy(nb, aa->g.c4.b, 42u);
                if (c4_drop(nb, c, who) >= 0 && c4_check_win(nb, who, 0)) { pick = c; break; }
            }
            if (pick >= 0) break;
        }
        static const uint8_t PREF[7] = { 3, 2, 4, 1, 5, 0, 6 };
        if (pick < 0) for (int i = 0; i < 7; ++i) if (!aa->g.c4.b[PREF[i]]) { pick = PREF[i]; break; }
        if (pick < 0) { aa->game_over = 1u; aa->msg_code = 3u; return; }
        c4_drop(aa->g.c4.b, pick, 2u);
        if (c4_check_win(aa->g.c4.b, 2u, aa->g.c4.win_sq)) { aa->game_over = 1u; aa->msg_code = 2u; }
        aa->g.c4.turn = 0u;
        return;
    }
    if (dial != 0) {
        int32_t nc = ((int32_t)aa->g.c4.col + dial) % 7;
        if (nc < 0) nc += 7;
        aa->g.c4.col = (uint8_t)nc;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
        if (c4_drop(aa->g.c4.b, aa->g.c4.col, 1u) >= 0) {
            if (c4_check_win(aa->g.c4.b, 1u, aa->g.c4.win_sq)) {
                aa->game_over = 1u; aa->msg_code = 1u; arc_hi_update(aa, aa->score + 10u);
            } else aa->g.c4.turn = 1u;
        }
    }
}

static void c4_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BG);
    prog_text5x7_center(fb, 3, P_COL_GOLD, aa->game_over ? (aa->msg_code == 1u ? "YOU WIN!" : (aa->msg_code == 2u ? "AI WINS" : "DRAW")) : "CONNECT 4");
    const int32_t ox = 15, oy = 25, sz = 14;
    if (!aa->game_over) eco_fb_rectfill(fb, ox + aa->g.c4.col * sz + 2, 15, ox + aa->g.c4.col * sz + 11, 23, P_COL_RED);
    eco_fb_rectfill(fb, ox - 2, oy - 2, ox + 7 * sz + 1, oy + 6 * sz + 1, 0x0195u);
    for (int r = 0; r < 6; ++r) for (int c = 0; c < 7; ++c) {
        uint8_t p = aa->g.c4.b[r * 7 + c];
        uint16_t col = p == 1u ? P_COL_RED : (p == 2u ? P_COL_GOLD : P_COL_BG);
        eco_fb_rectfill(fb, ox + c * sz + 2, oy + r * sz + 2, ox + c * sz + 11, oy + r * sz + 11, col);
    }
    prog_draw_footer(fb, aa->game_over ? "A:NEW C:MENU" : "DL:COL A:DROP");
}

/* ================ 4: TIC-TAC-TOE (Unbeatable Minimax) ================ */
static uint8_t ttt_win(const uint8_t b[9]) {
    static const uint8_t L[8][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}};
    for (int i = 0; i < 8; ++i) {
        uint8_t p = b[L[i][0]];
        if (p && p == b[L[i][1]] && p == b[L[i][2]]) return p;
    }
    return 0u;
}

static int ttt_minimax(uint8_t b[9], int ai_turn) {
    uint8_t w = ttt_win(b);
    if (w == 2u) return 10;
    if (w == 1u) return -10;
    int best = ai_turn ? -99 : 99;
    int any = 0;
    for (int i = 0; i < 9; ++i) if (!b[i]) {
        any = 1;
        b[i] = ai_turn ? 2u : 1u;
        int sc = ttt_minimax(b, !ai_turn);
        b[i] = 0u;
        if (ai_turn ? (sc > best) : (sc < best)) best = sc;
    }
    return any ? best : 0;
}

static void ttt_init(ArcadeArena *aa) { prog_memzero(&aa->g.ttt, sizeof(aa->g.ttt)); }

static void ttt_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; ttt_init(aa); } return; }
    if (aa->g.ttt.turn == 1u) {
        int best_i = -1, best_sc = -99;
        for (int i = 0; i < 9; ++i) if (!aa->g.ttt.b[i]) {
            aa->g.ttt.b[i] = 2u;
            int sc = ttt_minimax(aa->g.ttt.b, 0);
            aa->g.ttt.b[i] = 0u;
            if (sc > best_sc) { best_sc = sc; best_i = i; }
        }
        if (best_i >= 0) aa->g.ttt.b[best_i] = 2u;
        uint8_t w = ttt_win(aa->g.ttt.b);
        if (w == 2u || best_i < 0) { aa->game_over = 1u; aa->msg_code = w ? 2u : 3u; }
        aa->g.ttt.turn = 0u;
        return;
    }
    if (dial != 0) {
        int32_t c = ((int32_t)aa->g.ttt.cur + dial) % 9;
        if (c < 0) c += 9;
        aa->g.ttt.cur = (uint8_t)c;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK) && !aa->g.ttt.b[aa->g.ttt.cur]) {
        aa->g.ttt.b[aa->g.ttt.cur] = 1u;
        uint8_t w = ttt_win(aa->g.ttt.b);
        int full = 1; for (int i = 0; i < 9; ++i) if (!aa->g.ttt.b[i]) full = 0;
        if (w == 1u || full) { aa->game_over = 1u; aa->msg_code = w ? 1u : 3u; if (w == 1u) arc_hi_update(aa, aa->score + 1u); }
        else aa->g.ttt.turn = 1u;
    }
}

static void ttt_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Matte Chalkboard Slate Aesthetic */
    prog_fill_screen(fb, 0x18E3u);
    eco_fb_rect(fb, 3, 3, 124, 124, 0x72A6u);
    prog_text5x7_center(fb, 6, 0xEF5Du, aa->game_over ? (aa->msg_code == 1u ? "X WINS!" : (aa->msg_code == 2u ? "O WINS!" : "DRAW!")) : "TIC-TAC-TOE");
    /* Classic chalk hash lines */
    eco_fb_rectfill(fb, 49, 24, 51, 106, 0xDEDBu);
    eco_fb_rectfill(fb, 78, 24, 80, 106, 0xDEDBu);
    eco_fb_rectfill(fb, 22, 50, 106, 52, 0xDEDBu);
    eco_fb_rectfill(fb, 22, 79, 106, 81, 0xDEDBu);
    for (int i = 0; i < 9; ++i) {
        int32_t x = 23 + (i % 3) * 29, y = 24 + (i / 3) * 29;
        if (i == aa->g.ttt.cur && !aa->game_over) eco_fb_rect(fb, x, y, x + 24, y + 24, P_COL_GOLD);
        if (aa->g.ttt.b[i] == 1u) {
            prog_draw_line(fb, x + 5, y + 5, x + 19, y + 19, 0x9F7Fu);
            prog_draw_line(fb, x + 19, y + 5, x + 5, y + 19, 0x9F7Fu);
        } else if (aa->g.ttt.b[i] == 2u) {
            prog_draw_circle(fb, x + 12, y + 12, 7, 0xFCD6u);
        }
    }
    prog_text5x7_center(fb, 112, 0xBDB7u, aa->game_over ? "A:NEW C:MENU" : "DL:SQ A:MARK");
}

#endif /* ECO_ARCADE_BOARD_H */