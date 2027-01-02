/*
 * PARACADE Puzzle Games (6 Complete Classics):
 *  18: 2048       — Slide/merge/spawn, colored tiles, 1-step undo (B)
 *  19: MINESWEEP  — 8x8, 10 mines, safe first click, BFS flood-fill, flags
 *  20: SUDOKU     — 3 verified 9x9 puzzles, conflict highlight, dial cell/digit
 *  21: 15-PUZZLE  — Solvable shuffle, move counter, dial legal-tile selector
 *  22: SIMON      — 4-color memory sequence + optional CT32B7 tones
 *  23: WORDLE     — 128 real 5-letter English words, green/yellow/gray clues
 */
#ifndef ECO_ARCADE_PUZZLE_H
#define ECO_ARCADE_PUZZLE_H

/* ================ 18: 2048 ================ */
static void t48_spawn(ArcadeArena *aa) {
    uint8_t empty[16]; uint32_t n = 0u;
    for (uint32_t i = 0u; i < 16u; ++i) if (!aa->g.t48.g[i]) empty[n++] = (uint8_t)i;
    if (n) aa->g.t48.g[empty[arc_rand_n(aa, n)]] = (arc_rand_n(aa, 10u) == 0u) ? 4u : 2u;
}
static uint32_t t48_slide_line(uint16_t line[4], uint32_t *pts) {
    uint16_t out[4] = {0,0,0,0}; uint32_t k = 0u, moved = 0u;
    for (int i = 0; i < 4; ++i) if (line[i]) out[k++] = line[i];
    for (int i = 0; i < 3; ++i) {
        if (out[i] && out[i] == out[i + 1]) {
            out[i] = (uint16_t)(out[i] * 2u);
            *pts += out[i];
            for (int j = i + 1; j < 3; ++j) out[j] = out[j + 1];
            out[3] = 0u;
        }
    }
    for (int i = 0; i < 4; ++i) { if (line[i] != out[i]) moved = 1u; line[i] = out[i]; }
    return moved;
}
static uint32_t t48_move(ArcadeArena *aa, uint8_t dir) {
    uint16_t snap[16]; prog_memcpy(snap, aa->g.t48.g, sizeof(snap));
    uint32_t pscore = aa->score, pts = 0u, moved = 0u;
    for (int i = 0; i < 4; ++i) {
        uint16_t ln[4];
        for (int j = 0; j < 4; ++j) {
            int idx = (dir == 0u) ? (i * 4 + (3 - j)) : (dir == 2u) ? (i * 4 + j) :
                      (dir == 1u) ? ((3 - j) * 4 + i) : (j * 4 + i);
            ln[j] = aa->g.t48.g[idx];
        }
        moved |= t48_slide_line(ln, &pts);
        for (int j = 0; j < 4; ++j) {
            int idx = (dir == 0u) ? (i * 4 + (3 - j)) : (dir == 2u) ? (i * 4 + j) :
                      (dir == 1u) ? ((3 - j) * 4 + i) : (j * 4 + i);
            aa->g.t48.g[idx] = ln[j];
        }
    }
    if (moved) {
        prog_memcpy(aa->g.t48.prev, snap, sizeof(snap));
        aa->g.t48.prev_score = pscore;
        aa->g.t48.can_undo = 1u;
        arc_hi_update(aa, aa->score + pts);
        t48_spawn(aa);
    }
    return moved;
}
static void t48_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.t48, sizeof(aa->g.t48));
    t48_spawn(aa); t48_spawn(aa);
}
static void t48_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (dial != 0) aa->g.t48.dir = (uint8_t)(((int32_t)aa->g.t48.dir + dial) & 3);
    if (fell & PIN_BIT_B && aa->g.t48.can_undo) {
        prog_memcpy(aa->g.t48.g, aa->g.t48.prev, sizeof(aa->g.t48.g));
        aa->score = aa->g.t48.prev_score; aa->g.t48.can_undo = 0u;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) t48_move(aa, aa->g.t48.dir);
}
static void t48_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Authentic Warm-Sand Gabriel-Cirulli 2048 Aesthetic! */
    static const char DN[4][2] = { ">", "v", "<", "^" };
    prog_fill_screen(fb, 0xF7BEu);
    char buf[12]; prog_fmt_u32(buf, aa->score);
    prog_text5x7(fb, 12, 4, 0x736Cu, 0u, 0u, "2048");
    eco_fb_rectfill(fb, 84, 2, 118, 12, 0xBD74u);
    prog_text5x7(fb, 88, 4, 0xFFFFu, 0u, 0u, buf);
    eco_fb_rectfill(fb, 11, 14, 115, 113, 0xBD74u);
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) {
        uint16_t v = aa->g.t48.g[r * 4 + c];
        int32_t x = 14 + c * 25, y = 17 + r * 24;
        uint16_t bg = v == 0u ? 0xCE17u : (v == 2u ? 0xEF3Bu : (v == 4u ? 0xEF19u : (v == 8u ? 0xF58Fu : (v <= 32u ? 0xF329u : (v <= 64u ? 0xF2E7u : 0xEE05u)))));
        uint16_t fg = v <= 4u ? 0x736Cu : 0xFFFFu;
        eco_fb_rectfill(fb, x, y, x + 22, y + 21, bg);
        if (v) { prog_fmt_u32(buf, v); prog_text5x7(fb, x + (v < 10u ? 8 : (v < 100u ? 5 : 2)), y + 7, fg, 0u, 0u, buf); }
    }
    prog_text5x7(fb, 119, 58, 0x736Cu, 0u, 0u, DN[aa->g.t48.dir & 3u]);
    prog_text5x7_center(fb, 118, 0x736Cu, "DL:DIR A:SLD B:UNDO");
}

/* ================ 19: MINESWEEPER (8x8, 10 mines, safe 1st click, BFS flood) ================ */
static uint8_t mn_adj(const ArcadeArena *aa, int sq) {
    int r = sq >> 3, c = sq & 7; uint8_t n = 0u;
    for (int dr = -1; dr <= 1; ++dr) for (int dc = -1; dc <= 1; ++dc) {
        if (!dr && !dc) continue;
        int nr = r + dr, nc = c + dc;
        if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && aa->g.mn.mine[nr * 8 + nc]) n++;
    }
    return n;
}
static void mn_place_mines(ArcadeArena *aa, int safe_sq) {
    int placed = 0;
    while (placed < 10) {
        int sq = (int)arc_rand_n(aa, 64u);
        if (sq != safe_sq && !aa->g.mn.mine[sq]) { aa->g.mn.mine[sq] = 1u; placed++; }
    }
}
static void mn_reveal(ArcadeArena *aa, int start) {
    if (aa->g.mn.vis[start]) return;
    if (aa->g.mn.first) { aa->g.mn.first = 0u; mn_place_mines(aa, start); }
    if (aa->g.mn.mine[start]) { aa->g.mn.vis[start] = 1u; aa->game_over = 1u; aa->msg_code = 2u; return; }
    uint8_t q[64]; uint32_t qh = 0u, qt = 0u;
    q[qt++] = (uint8_t)start; aa->g.mn.vis[start] = 1u;
    while (qh < qt) {
        int sq = q[qh++];
        arc_hi_update(aa, aa->score + 1u);
        if (mn_adj(aa, sq) == 0u) {
            int r = sq >> 3, c = sq & 7;
            for (int dr = -1; dr <= 1; ++dr) for (int dc = -1; dc <= 1; ++dc) {
                int nr = r + dr, nc = c + dc;
                if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8) {
                    int nsq = nr * 8 + nc;
                    if (!aa->g.mn.vis[nsq] && !aa->g.mn.mine[nsq] && qt < 64u) { aa->g.mn.vis[nsq] = 1u; q[qt++] = (uint8_t)nsq; }
                }
            }
        }
    }
    int hidden_safe = 0;
    for (int i = 0; i < 64; ++i) if (!aa->g.mn.mine[i] && aa->g.mn.vis[i] != 1u) hidden_safe++;
    if (!hidden_safe) { aa->game_over = 1u; aa->msg_code = 1u; arc_hi_update(aa, aa->score + 50u); }
}
static void mn_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.mn, sizeof(aa->g.mn)); aa->g.mn.first = 1u;
}
static void mn_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; mn_init(aa); } return; }
    if (dial != 0) aa->g.mn.cur = (uint8_t)(((int32_t)aa->g.mn.cur + dial) & 63);
    if (fell & PIN_BIT_B) {
        uint8_t *v = &aa->g.mn.vis[aa->g.mn.cur];
        if (*v == 0u) { *v = 2u; aa->g.mn.flags++; }
        else if (*v == 2u) { *v = 0u; aa->g.mn.flags--; }
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) mn_reveal(aa, aa->g.mn.cur);
}
static void mn_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Classic Windows 95 Beveled 3D Gray Minesweeper! */
    static const uint16_t NCOL[9] = { 0x8410u, 0x001Fu, 0x03E0u, 0xF800u, 0x0010u, 0x8000u, 0x03EFu, 0x0000u, 0x8410u };
    prog_fill_screen(fb, 0xC618u);
    eco_fb_rectfill(fb, 16, 2, 111, 12, 0x0000u);
    prog_text5x7(fb, 20, 4, 0xF800u, 0u, 0u, "010");
    eco_fb_rectfill(fb, 59, 3, 68, 11, 0xFFE0u);
    prog_char5x7(fb, 61, 4, aa->game_over ? (aa->msg_code == 1u ? 'B' : 'X') : 'O', 0x0000u, 0u, 0u);
    prog_text5x7(fb, 86, 4, 0xF800u, 0u, 0u, aa->game_over ? (aa->msg_code == 1u ? "WIN" : "END") : "RUN");
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
        int sq = r * 8 + c; int32_t x = 16 + c * 12, y = 16 + r * 12;
        uint8_t v = aa->g.mn.vis[sq];
        if (v == 1u || (aa->game_over && aa->g.mn.mine[sq])) {
            eco_fb_rectfill(fb, x, y, x + 11, y + 11, aa->g.mn.mine[sq] ? 0xF800u : 0xBDF7u);
            eco_fb_rect(fb, x, y, x + 11, y + 11, 0x8410u);
            if (aa->g.mn.mine[sq]) eco_fb_rectfill(fb, x + 3, y + 3, x + 8, y + 8, 0x0000u);
            else { uint8_t a = mn_adj(aa, sq); if (a) prog_char5x7(fb, x + 3, y + 2, (char)('0' + a), NCOL[a], 0u, 0u); }
        } else {
            /* 3D raised bevel tile */
            eco_fb_rectfill(fb, x, y, x + 11, y + 11, 0xC618u);
            eco_fb_rectfill(fb, x, y, x + 10, y, 0xFFFFu); eco_fb_rectfill(fb, x, y, x, y + 10, 0xFFFFu);
            eco_fb_rectfill(fb, x + 1, y + 11, x + 11, y + 11, 0x7BEFu); eco_fb_rectfill(fb, x + 11, y + 1, x + 11, y + 11, 0x7BEFu);
            if (v == 2u) { eco_fb_rectfill(fb, x + 4, y + 3, x + 8, y + 6, 0xF800u); eco_fb_rectfill(fb, x + 4, y + 3, x + 4, y + 9, 0x0000u); }
        }
        if (sq == aa->g.mn.cur) eco_fb_rect(fb, x, y, x + 11, y + 11, 0x001Fu);
    }
    prog_text5x7_center(fb, 118, 0x0000u, aa->game_over ? "A:NEW C:MENU" : "DL:CUR A:DIG B:FLG");
}

/* ================ 20: SUDOKU (3 verified 9x9 puzzles) ================ */
static const char SUD_PUZ[3][82] = {
    "530070000600195000098000060800060003400803001700020006060000280000419005000080079",
    "009748000700000000020109000007000240064010590098000300000803020000000006000275900",
    "800000000003600000070090200050007000000045700000100030001000068008500010090000400",
};
static uint32_t sud_conflict(const uint8_t g[81], int idx) {
    uint8_t v = g[idx]; if (!v) return 0u;
    int r = idx / 9, c = idx % 9;
    for (int i = 0; i < 9; ++i) {
        if (i != c && g[r * 9 + i] == v) return 1u;
        if (i != r && g[i * 9 + c] == v) return 1u;
    }
    int br = (r / 3) * 3, bc = (c / 3) * 3;
    for (int dr = 0; dr < 3; ++dr) for (int dc = 0; dc < 3; ++dc) {
        int j = (br + dr) * 9 + bc + dc;
        if (j != idx && g[j] == v) return 1u;
    }
    return 0u;
}
static void sud_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.sud, sizeof(aa->g.sud));
    aa->g.sud.puz = (uint8_t)arc_rand_n(aa, 3u);
    for (int i = 0; i < 81; ++i) {
        uint8_t v = (uint8_t)(SUD_PUZ[aa->g.sud.puz][i] - '0');
        aa->g.sud.g[i] = v; aa->g.sud.fixed[i] = v ? 1u : 0u;
    }
}
static void sud_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (dial != 0) {
        int32_t c = ((int32_t)aa->g.sud.cur + dial) % 81;
        if (c < 0) c += 81; aa->g.sud.cur = (uint8_t)c;
    }
    if ((fell & PIN_BIT_A) && !aa->g.sud.fixed[aa->g.sud.cur]) {
        aa->g.sud.g[aa->g.sud.cur] = (uint8_t)((aa->g.sud.g[aa->g.sud.cur] + 1u) % 10u);
        int solved = 1;
        for (int i = 0; i < 81; ++i) if (!aa->g.sud.g[i] || sud_conflict(aa->g.sud.g, i)) solved = 0;
        if (solved) { aa->game_over = 1u; arc_hi_update(aa, aa->score + 100u); }
    }
    if (fell & PIN_BIT_B) { aa->g.sud.puz = (uint8_t)((aa->g.sud.puz + 1u) % 3u); for (int i = 0; i < 81; ++i) { uint8_t v = (uint8_t)(SUD_PUZ[aa->g.sud.puz][i] - '0'); aa->g.sud.g[i] = v; aa->g.sud.fixed[i] = v ? 1u : 0u; } }
}
static void sud_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Crisp White Newspaper Crossword Sudoku */
    prog_fill_screen(fb, 0xFFFFu);
    prog_text5x7_center(fb, 2, 0x0000u, aa->game_over ? "SOLVED!" : "SUDOKU");
    for (int r = 0; r < 9; ++r) for (int c = 0; c < 9; ++c) {
        int i = r * 9 + c;
        int32_t x = 13 + c * 11 + (c / 3) * 2, y = 12 + r * 11 + (r / 3) * 2;
        uint16_t bg = (i == aa->g.sud.cur) ? 0xD6FFu : 0xFFFFu;
        eco_fb_rectfill(fb, x, y, x + 10, y + 10, bg);
        eco_fb_rect(fb, x, y, x + 10, y + 10, 0xCE79u);
        uint8_t v = aa->g.sud.g[i];
        if (v) {
            uint16_t fg = sud_conflict(aa->g.sud.g, i) ? 0xD000u : (aa->g.sud.fixed[i] ? 0x0000u : 0x1B98u);
            prog_char5x7(fb, x + 3, y + 2, (char)('0' + v), fg, 0u, 0u);
        }
    }
    /* Bold black 3x3 grid dividers */
    for (int k = 0; k <= 3; ++k) {
        eco_fb_rectfill(fb, 12 + k * 35, 11, 13 + k * 35, 116, 0x0000u);
        eco_fb_rectfill(fb, 12, 11 + k * 35, 118, 12 + k * 35, 0x0000u);
    }
    prog_text5x7_center(fb, 119, 0x4208u, "DL:CELL A:NUM B:NEW");
}

/* ================ 21: 15-PUZZLE ================ */
static void f15_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.f15, sizeof(aa->g.f15));
    for (int i = 0; i < 15; ++i) aa->g.f15.g[i] = (uint8_t)(i + 1);
    int blank = 15;
    for (int s = 0; s < 60; ++s) {
        int r = blank >> 2, c = blank & 3, nb = blank;
        uint32_t d = arc_rand_n(aa, 4u);
        if (d == 0u && r > 0) nb = blank - 4;
        else if (d == 1u && r < 3) nb = blank + 4;
        else if (d == 2u && c > 0) nb = blank - 1;
        else if (d == 3u && c < 3) nb = blank + 1;
        aa->g.f15.g[blank] = aa->g.f15.g[nb]; aa->g.f15.g[nb] = 0u; blank = nb;
    }
}
static void f15_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    int blank = 0; for (int i = 0; i < 16; ++i) if (!aa->g.f15.g[i]) blank = i;
    int opts[4]; int no = 0; int br = blank >> 2, bc = blank & 3;
    if (br > 0) opts[no++] = blank - 4; if (br < 3) opts[no++] = blank + 4;
    if (bc > 0) opts[no++] = blank - 1; if (bc < 3) opts[no++] = blank + 1;
    if (dial != 0) {
        int32_t s = ((int32_t)aa->g.f15.sel + dial) % no; if (s < 0) s += no;
        aa->g.f15.sel = (uint8_t)s;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
        int pick = opts[aa->g.f15.sel % no];
        aa->g.f15.g[blank] = aa->g.f15.g[pick]; aa->g.f15.g[pick] = 0u; aa->g.f15.moves++;
        int ok = 1; for (int i = 0; i < 15; ++i) if (aa->g.f15.g[i] != (uint8_t)(i + 1)) ok = 0;
        if (ok) { aa->game_over = 1u; arc_hi_update(aa, 1000u > aa->g.f15.moves ? 1000u - aa->g.f15.moves : 1u); }
    }
}
static void f15_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BG);
    char buf[12]; prog_fmt_u32(buf, aa->g.f15.moves); prog_draw_header(fb, "15-PUZZLE", buf, P_COL_CYAN);
    int blank = 0; for (int i = 0; i < 16; ++i) if (!aa->g.f15.g[i]) blank = i;
    int opts[4]; int no = 0; int br = blank >> 2, bc = blank & 3;
    if (br > 0) opts[no++] = blank - 4; if (br < 3) opts[no++] = blank + 4;
    if (bc > 0) opts[no++] = blank - 1; if (bc < 3) opts[no++] = blank + 1;
    int hi_sq = opts[aa->g.f15.sel % no];
    for (int i = 0; i < 16; ++i) {
        int32_t x = 16 + (i & 3) * 24, y = 18 + (i >> 2) * 24;
        uint8_t v = aa->g.f15.g[i];
        if (!v) continue;
        eco_fb_rectfill(fb, x, y, x + 21, y + 21, v == (uint8_t)(i + 1) ? 0x0320u : P_COL_PANEL2);
        eco_fb_rect(fb, x, y, x + 21, y + 21, i == hi_sq ? P_COL_GOLD : P_COL_BORDER);
        prog_fmt_u32(buf, v); prog_text5x7(fb, x + (v < 10 ? 8 : 5), y + 7, P_COL_WHITE, 0u, 0u, buf);
    }
    prog_draw_footer(fb, aa->game_over ? "SOLVED!" : "DL:TILE A:SLIDE");
}

/* ================ 22: SIMON MEMORY ================ */
static void sim_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.sim, sizeof(aa->g.sim));
    aa->g.sim.seq[0] = (uint8_t)arc_rand_n(aa, 4u);
    aa->g.sim.len = 1u; aa->g.sim.state = 0u; aa->g.sim.timer = 14u;
}
static void sim_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; sim_init(aa); } return; }
    if (aa->g.sim.state == 0u) {
        aa->g.sim.lit = aa->g.sim.seq[aa->g.sim.pos];
        if (--aa->g.sim.timer == 0u) {
            aa->g.sim.lit = 0xFFu;
            aa->g.sim.pos++;
            if (aa->g.sim.pos >= aa->g.sim.len) { aa->g.sim.state = 1u; aa->g.sim.pos = 0u; }
            else aa->g.sim.timer = 12u;
        }
        return;
    }
    if (dial != 0) aa->g.sim.cur_btn = (uint8_t)(((int32_t)aa->g.sim.cur_btn + dial) & 3);
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
        aa->g.sim.lit = aa->g.sim.cur_btn;
        if (aa->g.sim.cur_btn == aa->g.sim.seq[aa->g.sim.pos]) {
            aa->g.sim.pos++;
            if (aa->g.sim.pos >= aa->g.sim.len) {
                arc_hi_update(aa, aa->g.sim.len);
                if (aa->g.sim.len < 24u) aa->g.sim.seq[aa->g.sim.len++] = (uint8_t)arc_rand_n(aa, 4u);
                aa->g.sim.state = 0u; aa->g.sim.pos = 0u; aa->g.sim.timer = 14u;
            }
        } else aa->game_over = 1u;
    }
}
static void sim_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const uint16_t DIM[4] = { 0x0320u, 0x6000u, 0x6280u, 0x0192u };
    static const uint16_t BRT[4] = { P_COL_GREEN, P_COL_RED, P_COL_GOLD, P_COL_CYAN };
    prog_fill_screen(fb, P_COL_BG);
    char buf[12]; prog_fmt_u32(buf, aa->g.sim.len); prog_draw_header(fb, "SIMON", buf, P_COL_PINK);
    for (int i = 0; i < 4; ++i) {
        int32_t x = 20 + (i & 1) * 46, y = 20 + (i >> 1) * 46;
        uint16_t col = (aa->g.sim.lit == (uint8_t)i) ? BRT[i] : DIM[i];
        eco_fb_rectfill(fb, x, y, x + 40, y + 40, col);
        if (aa->g.sim.state == 1u && i == aa->g.sim.cur_btn) eco_fb_rect(fb, x, y, x + 40, y + 40, P_COL_WHITE);
    }
    prog_draw_footer(fb, aa->game_over ? "MISS! A:RETRY" : (aa->g.sim.state ? "DL:PAD A:PRESS" : "WATCH..."));
}

/* ================ 23: WORDLE (128 built-in 5-letter English words) ================ */
static const char WRD_BANK[128][6] = {
    "APPLE","BRAVE","CLOUD","DREAM","EARTH","FLAME","GHOST","HEART","INDEX","JELLY","KNIFE","LIGHT","MAGIC","NIGHT","OCEAN","PIANO",
    "QUEEN","RIVER","STORM","TABLE","UNITY","VALUE","WATER","YOUTH","ZEBRA","ADAPT","BOARD","CHESS","DANCE","EPOCH","FLASH","GRAPH",
    "HAPPY","INPUT","JUDGE","KNOCK","LOGIC","MINER","NERVE","ORBIT","PIXEL","QUEST","RADIO","SHELL","TIMER","ULTRA","VOICE","WORLD",
    "ALERT","BYTES","CLOCK","DELTA","EMBER","FRAME","GREEN","HONEY","IMAGE","LAYER","MOUSE","NOISE","POWER","SCALE","TOUCH","VIDEO",
    "AUDIO","BASIC","CLEAN","DRIVE","EMAIL","FLOAT","GUIDE","HOUSE","JOINT","KNOWN","LASER","MATCH","NORTH","OLIVE","PLANT","QUICK",
    "RESET","SCORE","STACK","TRACE","UPPER","VALID","WHEEL","XYLEM","YOUNG","ZESTY","ANGLE","BUILD","CACHE","DEBUG","EXACT","FIBER",
    "GLASS","HELLO","IVORY","JOKER","KARMA","LEMON","MODEL","NOBLE","OFFER","PRESS","QUIET","ROUTE","SMART","TOKEN","USAGE","VAULT",
    "WATCH","YIELD","ALPHA","BLOCK","CHART","DRAFT","ERROR","FETCH","GRAIN","HATCH","ISSUE","LABEL","MEDIA","NODES","PATCH","SPACE"
};
static void wrd_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.wrd, sizeof(aa->g.wrd));
    aa->g.wrd.secret = (uint8_t)arc_rand_n(aa, 128u);
    aa->g.wrd.letter = (uint8_t)'A';
}
static void wrd_submit(ArcadeArena *aa) {
    const char *sec = WRD_BANK[aa->g.wrd.secret & 127u];
    uint8_t r = aa->g.wrd.row;
    uint8_t used[5] = {0};
    int greens = 0;
    for (int i = 0; i < 5; ++i) {
        if (aa->g.wrd.guesses[r][i] == sec[i]) { aa->g.wrd.marks[r][i] = 3u; used[i] = 1u; greens++; }
        else aa->g.wrd.marks[r][i] = 1u;
    }
    for (int i = 0; i < 5; ++i) if (aa->g.wrd.marks[r][i] == 1u) {
        for (int j = 0; j < 5; ++j) if (!used[j] && aa->g.wrd.guesses[r][i] == sec[j]) {
            aa->g.wrd.marks[r][i] = 2u; used[j] = 1u; break;
        }
    }
    if (greens == 5) { aa->game_over = 1u; aa->msg_code = 1u; arc_hi_update(aa, 7u - r); return; }
    aa->g.wrd.row++; aa->g.wrd.col = 0u;
    if (aa->g.wrd.row >= 6u) { aa->game_over = 1u; aa->msg_code = 2u; }
}
static void wrd_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; wrd_init(aa); } return; }
    if (dial != 0) {
        int32_t ch = ((int32_t)(aa->g.wrd.letter - 'A') + dial) % 26;
        if (ch < 0) ch += 26;
        aa->g.wrd.letter = (uint8_t)('A' + ch);
    }
    if (fell & PIN_BIT_A && aa->g.wrd.col < 5u) {
        aa->g.wrd.guesses[aa->g.wrd.row][aa->g.wrd.col++] = (char)aa->g.wrd.letter;
        if (aa->g.wrd.col == 5u) wrd_submit(aa);
    }
    if (fell & PIN_BIT_B && aa->g.wrd.col > 0u) {
        aa->g.wrd.guesses[aa->g.wrd.row][--aa->g.wrd.col] = '\0';
    }
}
static void wrd_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Authentic NYT Crisp White Wordle Sheet + A-Z Letter Status Bar */
    prog_fill_screen(fb, 0xFFFFu);
    prog_text5x7_center(fb, 2, 0x1082u, aa->game_over ? (aa->msg_code == 1u ? "SPLENDID!" : WRD_BANK[aa->g.wrd.secret & 127u]) : "WORDLE");
    eco_fb_rectfill(fb, 10, 11, 117, 11, 0xDEDBu);
    for (int r = 0; r < 6; ++r) for (int c = 0; c < 5; ++c) {
        int32_t x = 25 + c * 16, y = 14 + r * 15;
        uint8_t mk = aa->g.wrd.marks[r][c];
        uint16_t bg = mk == 3u ? 0x6549u : (mk == 2u ? 0xCD46u : (mk == 1u ? 0x7BCFu : 0xFFFFu));
        uint16_t bd = mk ? bg : ((r == aa->g.wrd.row && c == aa->g.wrd.col) ? 0x0000u : 0xBDF7u);
        eco_fb_rectfill(fb, x, y, x + 13, y + 12, bg);
        eco_fb_rect(fb, x, y, x + 13, y + 12, bd);
        char ch = aa->g.wrd.guesses[r][c];
        if (!ch && !aa->game_over && r == aa->g.wrd.row && c == aa->g.wrd.col) ch = (char)aa->g.wrd.letter;
        if (ch) prog_char5x7(fb, x + 4, y + 3, ch, mk ? 0xFFFFu : 0x0000u, 0u, 0u);
    }
    /* Mini A..Z keyboard status bar */
    for (int i = 0; i < 26; ++i) {
        char ch = (char)('A' + i); uint8_t best = 0u;
        for (int r = 0; r < aa->g.wrd.row; ++r) for (int c = 0; c < 5; ++c)
            if (aa->g.wrd.guesses[r][c] == ch && aa->g.wrd.marks[r][c] > best) best = aa->g.wrd.marks[r][c];
        uint16_t kc = best == 3u ? 0x6549u : (best == 2u ? 0xCD46u : (best == 1u ? 0x630Cu : 0xDEDBu));
        int32_t kx = (i < 13) ? (6 + i * 9) : (6 + (i - 13) * 9);
        int32_t ky = (i < 13) ? 108 : 117;
        eco_fb_rectfill(fb, kx, ky, kx + 7, ky + 7, (ch == (char)aa->g.wrd.letter) ? 0x1B98u : kc);
        prog_char5x7(fb, kx + 1, ky, ch, (best || ch == (char)aa->g.wrd.letter) ? 0xFFFFu : 0x0000u, 0u, 0u);
    }
}

#endif /* ECO_ARCADE_PUZZLE_H */