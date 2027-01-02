/*
 * PARACADE Expansion Pack — 12 More Complete Classic & Signature Games (24..35)
 *   24: PAC-TAMA   25: FROGGER    26: LUNAR     27: MISSILE
 *   28: BATTLESHIP 29: MINI-GOLF  30: NONOGRAM  31: SOKOBAN
 *   32: MASTERMIND 33: YAHTZEE    34: MAHJONG   35: PARAROGUE
 */
#ifndef ECO_ARCADE_MORE_H
#define ECO_ARCADE_MORE_H

/* ================ 24: PAC-TAMA ================ */
static const char PAC_MAP[11][14] = {
    "#############",
    "#o..#...#..o#",
    "#.#.#.#.#.#.#",
    "#...........#",
    "#.##.###.##.#",
    "#..... .....#",
    "#.##.###.##.#",
    "#..#.....#..#",
    "#.#..###..#.#",
    "#o....P....o#",
    "#############"
};
static void pac_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.pac, sizeof(aa->g.pac));
    aa->g.pac.lives = 3u;
    for (int r = 0; r < 11; ++r) for (int c = 0; c < 13; ++c) {
        char ch = PAC_MAP[r][c];
        if (ch == 'P') { aa->g.pac.px = (int8_t)c; aa->g.pac.py = (int8_t)r; aa->g.pac.map[r * 13 + c] = 0u; }
        else if (ch == '#') aa->g.pac.map[r * 13 + c] = 1u;
        else if (ch == '.') { aa->g.pac.map[r * 13 + c] = 2u; aa->g.pac.pellets++; }
        else if (ch == 'o') { aa->g.pac.map[r * 13 + c] = 3u; aa->g.pac.pellets++; }
    }
    aa->g.pac.gx[0] = 5; aa->g.pac.gy[0] = 5;
    aa->g.pac.gx[1] = 6; aa->g.pac.gy[1] = 5;
    aa->g.pac.gx[2] = 7; aa->g.pac.gy[2] = 5;
}
static void pac_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; pac_init(aa); } return; }
    if (dial != 0) aa->g.pac.dir = (int8_t)(((int32_t)aa->g.pac.dir + dial) & 3);
    if (++aa->g.pac.acc < 4u) return;
    aa->g.pac.acc = 0u;
    static const int8_t DX[4] = {1,0,-1,0}, DY[4] = {0,1,0,-1};
    int nx = aa->g.pac.px + DX[aa->g.pac.dir & 3], ny = aa->g.pac.py + DY[aa->g.pac.dir & 3];
    if (nx >= 0 && nx < 13 && ny >= 0 && ny < 11 && aa->g.pac.map[ny * 13 + nx] != 1u) {
        aa->g.pac.px = (int8_t)nx; aa->g.pac.py = (int8_t)ny;
        uint8_t *cell = &aa->g.pac.map[ny * 13 + nx];
        if (*cell == 2u) { *cell = 0u; aa->g.pac.pellets--; arc_hi_update(aa, aa->score + 10u); }
        else if (*cell == 3u) { *cell = 0u; aa->g.pac.pellets--; aa->g.pac.fright = 20u; arc_hi_update(aa, aa->score + 50u); }
    }
    if (aa->g.pac.fright > 0u) aa->g.pac.fright--;
    for (int i = 0; i < 3; ++i) {
        int best_d = aa->g.pac.fright ? -999 : 999, bx = aa->g.pac.gx[i], by = aa->g.pac.gy[i];
        for (int d = 0; d < 4; ++d) {
            int cx = aa->g.pac.gx[i] + DX[d], cy = aa->g.pac.gy[i] + DY[d];
            if (cx < 0 || cx >= 13 || cy < 0 || cy >= 11 || aa->g.pac.map[cy * 13 + cx] == 1u) continue;
            int dist = (cx > aa->g.pac.px ? cx - aa->g.pac.px : aa->g.pac.px - cx) + (cy > aa->g.pac.py ? cy - aa->g.pac.py : aa->g.pac.py - cy);
            if (aa->g.pac.fright ? (dist > best_d) : (dist < best_d)) { best_d = dist; bx = cx; by = cy; }
        }
        aa->g.pac.gx[i] = (int8_t)bx; aa->g.pac.gy[i] = (int8_t)by;
        if (bx == aa->g.pac.px && by == aa->g.pac.py) {
            if (aa->g.pac.fright) { aa->g.pac.gx[i] = 6; aa->g.pac.gy[i] = 5; arc_hi_update(aa, aa->score + 100u); }
            else if (--aa->g.pac.lives == 0u) aa->game_over = 1u;
            else { aa->g.pac.px = 6; aa->g.pac.py = 9; }
        }
    }
    if (aa->g.pac.pellets == 0u) pac_init(aa);
}
static void pac_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BLACK);
    char b[12]; prog_fmt_u32(b, aa->score); prog_text5x7(fb, 4, 2, P_COL_GOLD, 0u, 0u, "PAC-TAMA"); prog_text5x7(fb, 94, 2, P_COL_WHITE, 0u, 0u, b);
    for (int r = 0; r < 11; ++r) for (int c = 0; c < 13; ++c) {
        int32_t x = 6 + c * 9, y = 14 + r * 9;
        uint8_t v = aa->g.pac.map[r * 13 + c];
        if (v == 1u) eco_fb_rectfill(fb, x, y, x + 7, y + 7, 0x0195u);
        else if (v == 2u) eco_fb_rectfill(fb, x + 3, y + 3, x + 4, y + 4, 0xFCD6u);
        else if (v == 3u) eco_fb_rectfill(fb, x + 2, y + 2, x + 5, y + 5, P_COL_WHITE);
    }
    int32_t px = 6 + aa->g.pac.px * 9, py = 14 + aa->g.pac.py * 9;
    eco_fb_rectfill(fb, px + 1, py + 1, px + 6, py + 6, P_COL_GOLD);
    static const uint16_t GC[3] = { P_COL_RED, P_COL_PINK, P_COL_CYAN };
    for (int i = 0; i < 3; ++i) {
        int32_t gx = 6 + aa->g.pac.gx[i] * 9, gy = 14 + aa->g.pac.gy[i] * 9;
        eco_fb_rectfill(fb, gx + 1, gy + 1, gx + 6, gy + 6, aa->g.pac.fright ? 0x001Fu : GC[i]);
    }
    prog_text5x7_center(fb, 117, P_COL_GOLD, aa->game_over ? "A:RETRY C:MENU" : "DL:TURN C:MENU");
}

/* ================ 25: FROGGER ================ */
static void frg_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.frg, sizeof(aa->g.frg));
    aa->g.frg.fx = 6; aa->g.frg.fy = 9; aa->g.frg.lives = 3u;
    for (int i = 0; i < 5; ++i) aa->g.frg.lane_x[i] = (int8_t)((i * 29) & 127);
}
static void frg_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; frg_init(aa); } return; }
    aa->g.frg.fx = (int8_t)(aa->g.frg.fx + dial);
    if (aa->g.frg.fx < 0) aa->g.frg.fx = 0; if (aa->g.frg.fx > 12) aa->g.frg.fx = 12;
    if (fell & PIN_BIT_A) { aa->g.frg.fy--; if (aa->g.frg.fy < 0) { aa->g.frg.home++; arc_hi_update(aa, aa->score + 100u); aa->g.frg.fy = 9; aa->g.frg.fx = 6; } }
    if (fell & PIN_BIT_B && aa->g.frg.fy < 9) aa->g.frg.fy++;
    for (int i = 0; i < 5; ++i) {
        int dir = (i & 1) ? -2 : 2;
        aa->g.frg.lane_x[i] = (int8_t)((aa->g.frg.lane_x[i] + dir + 128) & 127);
    }
    int fx_px = aa->g.frg.fx * 9 + 6;
    if (aa->g.frg.fy >= 5 && aa->g.frg.fy <= 7) {
        int cx = aa->g.frg.lane_x[aa->g.frg.fy - 5];
        if (fx_px >= cx && fx_px <= cx + 18) { aa->g.frg.fy = 9; if (--aa->g.frg.lives == 0u) aa->game_over = 1u; }
    }
}
static void frg_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BLACK);
    eco_fb_rectfill(fb, 0, 12, 127, 22, 0x0320u); /* lily-pad bank */
    eco_fb_rectfill(fb, 0, 23, 127, 50, 0x0195u); /* river */
    eco_fb_rectfill(fb, 0, 51, 127, 59, 0x39E7u); /* median */
    eco_fb_rectfill(fb, 0, 90, 127, 114, 0x0320u);/* start grass */
    for (int i = 0; i < 2; ++i) { int x = aa->g.frg.lane_x[i + 3]; eco_fb_rectfill(fb, x, 26 + i * 11, x + 28, 34 + i * 11, 0x72A6u); }
    for (int i = 0; i < 3; ++i) { int x = aa->g.frg.lane_x[i]; eco_fb_rectfill(fb, x, 62 + i * 9, x + 18, 69 + i * 9, i == 1 ? P_COL_GOLD : P_COL_RED); }
    int fx = 6 + aa->g.frg.fx * 9, fy = 14 + aa->g.frg.fy * 9;
    eco_fb_rectfill(fb, fx, fy, fx + 7, fy + 7, 0x272Au);
    char b[12]; prog_fmt_u32(b, aa->score); prog_text5x7(fb, 4, 2, P_COL_GREEN, 0u, 0u, "FROGGER"); prog_text5x7(fb, 94, 2, P_COL_GOLD, 0u, 0u, b);
    prog_text5x7_center(fb, 117, P_COL_WHITE, aa->game_over ? "A:RETRY C:MENU" : "DL:LR A:HOP B:BACK");
}

/* ================ 26: LUNAR LANDER ================ */
static void lun_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.lun, sizeof(aa->g.lun));
    aa->g.lun.x = 24 * 8; aa->g.lun.y = 22 * 8; aa->g.lun.vx = 6; aa->g.lun.vy = 0; aa->g.lun.fuel = 100u;
}
static void lun_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; lun_init(aa); } return; }
    aa->g.lun.ang = (int8_t)(aa->g.lun.ang + dial * 4);
    if (aa->g.lun.ang < -32) aa->g.lun.ang = -32; if (aa->g.lun.ang > 32) aa->g.lun.ang = 32;
    if ((fell & PIN_BIT_A) && aa->g.lun.fuel > 0u) {
        aa->g.lun.vy = (int16_t)(aa->g.lun.vy - 8);
        aa->g.lun.vx = (int16_t)(aa->g.lun.vx + aa->g.lun.ang / 8);
        aa->g.lun.fuel = (uint8_t)(aa->g.lun.fuel > 4u ? aa->g.lun.fuel - 4u : 0u);
    }
    aa->g.lun.vy = (int16_t)(aa->g.lun.vy + 1);
    aa->g.lun.x = (int16_t)(aa->g.lun.x + aa->g.lun.vx);
    aa->g.lun.y = (int16_t)(aa->g.lun.y + aa->g.lun.vy);
    int py = aa->g.lun.y >> 3, px = aa->g.lun.x >> 3;
    if (py >= 102) {
        aa->game_over = 1u;
        aa->g.lun.landed = (px >= 52 && px <= 80 && aa->g.lun.vy < 18) ? 1u : 2u;
        if (aa->g.lun.landed == 1u) arc_hi_update(aa, aa->score + 100u + aa->g.lun.fuel);
    }
}
static void lun_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BLACK);
    for (int i = 0; i < 16; ++i) eco_fb_px(fb, (i * 23) & 127, (i * 19 + 15) & 63, P_COL_WHITE);
    prog_draw_line(fb, 0, 108, 50, 96, P_COL_MUTED);
    eco_fb_rectfill(fb, 50, 106, 82, 108, P_COL_GREEN); /* landing pad */
    prog_draw_line(fb, 82, 106, 127, 94, P_COL_MUTED);
    int lx = aa->g.lun.x >> 3, ly = aa->g.lun.y >> 3;
    eco_fb_rectfill(fb, lx - 4, ly - 4, lx + 4, ly + 2, P_COL_WHITE);
    prog_draw_line(fb, lx - 4, ly + 2, lx - 6, ly + 6, P_COL_GOLD);
    prog_draw_line(fb, lx + 4, ly + 2, lx + 6, ly + 6, P_COL_GOLD);
    char b[16]; prog_fmt_u32(b, aa->g.lun.fuel); prog_text5x7(fb, 4, 2, P_COL_GOLD, 0u, 0u, "FUEL:"); prog_text5x7(fb, 36, 2, P_COL_WHITE, 0u, 0u, b);
    if (aa->game_over) prog_text5x7_center(fb, 48, aa->g.lun.landed == 1u ? P_COL_GREEN : P_COL_RED, aa->g.lun.landed == 1u ? "TOUCHDOWN!" : "CRASHED!");
    prog_text5x7_center(fb, 117, P_COL_MUTED, aa->game_over ? "A:LAUNCH C:MENU" : "DL:TILT A:THRUST");
}

/* ================ 27: MISSILE COMMAND ================ */
static void mis_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.mis, sizeof(aa->g.mis));
    aa->g.mis.aim_x = 64u; aa->g.mis.aim_y = 52u; aa->g.mis.cities = 0x0Fu; aa->g.mis.ammo = 20u;
    for (int i = 0; i < 3; ++i) {
        aa->g.mis.mx[i] = (int16_t)((20 + i * 40) * 4); aa->g.mis.my[i] = 12 * 4;
        aa->g.mis.mvx[i] = (int16_t)(i == 1 ? 0 : (i == 0 ? 1 : -1)); aa->g.mis.mvy[i] = 4; aa->g.mis.ma[i] = 1u;
    }
}
static void mis_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; mis_init(aa); } return; }
    aa->g.mis.aim_x = (uint8_t)(((int32_t)aa->g.mis.aim_x + dial * 8) & 127);
    if ((fell & PIN_BIT_A) && aa->g.mis.ammo > 0u) {
        for (int i = 0; i < 4; ++i) if (!aa->g.mis.ba[i]) {
            aa->g.mis.bx[i] = aa->g.mis.aim_x; aa->g.mis.by[i] = aa->g.mis.aim_y;
            aa->g.mis.br[i] = 3u; aa->g.mis.ba[i] = 1u; aa->g.mis.ammo--; break;
        }
    }
    for (int i = 0; i < 4; ++i) if (aa->g.mis.ba[i]) {
        if (++aa->g.mis.br[i] > 16u) aa->g.mis.ba[i] = 0u;
    }
    for (int i = 0; i < 5; ++i) if (aa->g.mis.ma[i]) {
        aa->g.mis.mx[i] = (int16_t)(aa->g.mis.mx[i] + aa->g.mis.mvx[i]);
        aa->g.mis.my[i] = (int16_t)(aa->g.mis.my[i] + aa->g.mis.mvy[i]);
        int px = aa->g.mis.mx[i] >> 2, py = aa->g.mis.my[i] >> 2;
        for (int b = 0; b < 4; ++b) if (aa->g.mis.ba[b]) {
            int dx = px - aa->g.mis.bx[b], dy = py - aa->g.mis.by[b];
            if (dx * dx + dy * dy <= (int)aa->g.mis.br[b] * (int)aa->g.mis.br[b]) {
                aa->g.mis.ma[i] = 0u; arc_hi_update(aa, aa->score + 25u);
            }
        }
        if (py > 106) { aa->g.mis.my[i] = 12 * 4; aa->g.mis.mx[i] = (int16_t)((16 + arc_rand_n(aa, 96u)) * 4); }
    }
}
static void mis_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BLACK);
    for (int i = 0; i < 4; ++i) if (aa->g.mis.cities & (1u << i)) eco_fb_rectfill(fb, 14 + i * 28, 102, 26 + i * 28, 110, P_COL_CYAN);
    eco_fb_rectfill(fb, 0, 111, 127, 114, 0x9B20u);
    for (int i = 0; i < 5; ++i) if (aa->g.mis.ma[i]) {
        int px = aa->g.mis.mx[i] >> 2, py = aa->g.mis.my[i] >> 2;
        prog_draw_line(fb, px, 12, px, py, P_COL_RED); eco_fb_rectfill(fb, px - 1, py - 1, px + 1, py + 1, P_COL_WHITE);
    }
    for (int b = 0; b < 4; ++b) if (aa->g.mis.ba[b]) prog_draw_circle(fb, aa->g.mis.bx[b], aa->g.mis.by[b], aa->g.mis.br[b], P_COL_GOLD);
    prog_draw_line(fb, aa->g.mis.aim_x - 4, aa->g.mis.aim_y, aa->g.mis.aim_x + 4, aa->g.mis.aim_y, P_COL_GREEN);
    prog_draw_line(fb, aa->g.mis.aim_x, aa->g.mis.aim_y - 4, aa->g.mis.aim_x, aa->g.mis.aim_y + 4, P_COL_GREEN);
    char b[12]; prog_fmt_u32(b, aa->score); prog_text5x7(fb, 4, 2, P_COL_GOLD, 0u, 0u, "MISSILE"); prog_text5x7(fb, 94, 2, P_COL_WHITE, 0u, 0u, b);
    prog_text5x7_center(fb, 117, P_COL_MUTED, "DL:AIM A:FIRE C:MENU");
}

/* ================ 28: BATTLESHIP (8x8 Sonar Radar) ================ */
static void bs_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.bs, sizeof(aa->g.bs));
    static const uint8_t LENS[4] = { 4, 3, 3, 2 };
    for (int s = 0; s < 4; ++s) {
        int r = (int)arc_rand_n(aa, 8u), c = (int)arc_rand_n(aa, 9u - LENS[s]);
        for (int k = 0; k < LENS[s]; ++k) aa->g.bs.ai_ship[r * 8 + c + k] = 1u;
    }
    for (int i = 0; i < 64; ++i) if (aa->g.bs.ai_ship[i]) aa->g.bs.total_ship++;
}
static void bs_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; bs_init(aa); } return; }
    if (dial != 0) aa->g.bs.cur = (uint8_t)(((int32_t)aa->g.bs.cur + dial) & 63);
    if ((fell & PIN_BIT_A) && !aa->g.bs.shot[aa->g.bs.cur]) {
        if (aa->g.bs.ai_ship[aa->g.bs.cur]) {
            aa->g.bs.shot[aa->g.bs.cur] = 2u; aa->g.bs.hits++; arc_hi_update(aa, aa->score + 20u);
            if (aa->g.bs.hits >= aa->g.bs.total_ship) aa->game_over = 1u;
        } else { aa->g.bs.shot[aa->g.bs.cur] = 1u; aa->g.bs.misses++; }
    }
}
static void bs_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0x0184u);
    prog_text5x7_center(fb, 2, 0x2F2Au, aa->game_over ? "FLEET SUNK!" : "BATTLESHIP");
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
        int sq = r * 8 + c, x = 16 + c * 12, y = 15 + r * 12;
        uint8_t s = aa->g.bs.shot[sq];
        eco_fb_rectfill(fb, x, y, x + 10, y + 10, s == 2u ? P_COL_RED : (s == 1u ? 0x2330u : 0x0246u));
        eco_fb_rect(fb, x, y, x + 10, y + 10, sq == aa->g.bs.cur ? P_COL_GOLD : 0x04A6u);
        if (s == 1u) eco_fb_px(fb, x + 5, y + 5, P_COL_WHITE);
    }
    prog_text5x7_center(fb, 117, 0x2F2Au, aa->game_over ? "A:NEW C:MENU" : "DL:AIM A:FIRE");
}

/* ================ 29: MINI-GOLF ================ */
static void glf_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.glf, sizeof(aa->g.glf));
    aa->g.glf.bx = 24 * 4; aa->g.glf.by = 88 * 4; aa->g.glf.hx = 98u; aa->g.glf.hy = 34u; aa->g.glf.ang = 14u;
}
static void glf_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; glf_init(aa); } return; }
    if (!aa->g.glf.moving) {
        aa->g.glf.ang = (uint8_t)(((int32_t)aa->g.glf.ang + dial) & 15);
        if (fell & PIN_BIT_A) {
            aa->g.glf.vx = (int16_t)AST_COS[aa->g.glf.ang];
            aa->g.glf.vy = (int16_t)AST_SIN[aa->g.glf.ang];
            aa->g.glf.moving = 1u; aa->g.glf.strokes++;
        }
    } else {
        aa->g.glf.bx = (int16_t)(aa->g.glf.bx + aa->g.glf.vx); aa->g.glf.by = (int16_t)(aa->g.glf.by + aa->g.glf.vy);
        int x = aa->g.glf.bx >> 2, y = aa->g.glf.by >> 2;
        if (x <= 10 || x >= 117) aa->g.glf.vx = (int16_t)(-aa->g.glf.vx);
        if (y <= 16 || y >= 110) aa->g.glf.vy = (int16_t)(-aa->g.glf.vy);
        int dx = x - aa->g.glf.hx, dy = y - aa->g.glf.hy;
        if (dx * dx + dy * dy <= 36) { aa->game_over = 1u; arc_hi_update(aa, 10u > aa->g.glf.strokes ? 10u - aa->g.glf.strokes : 1u); return; }
        aa->g.glf.vx = (int16_t)((aa->g.glf.vx * 14) / 16); aa->g.glf.vy = (int16_t)((aa->g.glf.vy * 14) / 16);
        if (aa->g.glf.vx == 0 && aa->g.glf.vy == 0) aa->g.glf.moving = 0u;
    }
}
static void glf_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0x1B83u);
    eco_fb_rectfill(fb, 8, 14, 119, 112, 0x2E65u);
    eco_fb_rect(fb, 8, 14, 119, 112, 0x72A6u);
    eco_fb_rectfill(fb, 54, 48, 72, 74, 0xE6B0u); /* sand trap */
    eco_fb_rectfill(fb, aa->g.glf.hx - 3, aa->g.glf.hy - 3, aa->g.glf.hx + 3, aa->g.glf.hy + 3, P_COL_BLACK);
    prog_draw_line(fb, aa->g.glf.hx, aa->g.glf.hy, aa->g.glf.hx, aa->g.glf.hy - 12, P_COL_WHITE);
    eco_fb_rectfill(fb, aa->g.glf.hx + 1, aa->g.glf.hy - 12, aa->g.glf.hx + 7, aa->g.glf.hy - 7, P_COL_RED);
    int bx = aa->g.glf.bx >> 2, by = aa->g.glf.by >> 2;
    if (!aa->g.glf.moving) prog_draw_line(fb, bx, by, bx + AST_COS[aa->g.glf.ang], by + AST_SIN[aa->g.glf.ang], P_COL_GOLD);
    eco_fb_rectfill(fb, bx - 2, by - 2, bx + 2, by + 2, P_COL_WHITE);
    char b[12]; prog_fmt_u32(b, aa->g.glf.strokes); prog_text5x7(fb, 8, 3, P_COL_WHITE, 0u, 0u, "MINI-GOLF"); prog_text5x7(fb, 102, 3, P_COL_GOLD, 0u, 0u, b);
    prog_text5x7_center(fb, 117, P_COL_WHITE, aa->game_over ? "HOLE IN! A:NEW" : "DL:AIM A:PUTT");
}

/* ================ 30: NONOGRAM / PICROSS 5x5 ================ */
static const uint8_t NONO_SOL[3][25] = {
    { 0,1,0,1,0, 1,1,1,1,1, 1,1,1,1,1, 0,1,1,1,0, 0,0,1,0,0 }, /* HEART */
    { 0,1,0,1,0, 0,1,0,1,0, 0,0,0,0,0, 1,0,0,0,1, 0,1,1,1,0 }, /* SMILE */
    { 0,0,1,0,0, 0,1,1,1,0, 1,1,1,1,1, 1,0,1,0,1, 1,1,1,1,1 }, /* HOUSE */
};
static void nono_init(ArcadeArena *aa) { prog_memzero(&aa->g.nono, sizeof(aa->g.nono)); aa->g.nono.puz = (uint8_t)arc_rand_n(aa, 3u); }
static void nono_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (dial != 0) { int32_t c = ((int32_t)aa->g.nono.cur + dial) % 25; if (c < 0) c += 25; aa->g.nono.cur = (uint8_t)c; }
    if (fell & PIN_BIT_A) aa->g.nono.grid[aa->g.nono.cur] = (uint8_t)(aa->g.nono.grid[aa->g.nono.cur] == 1u ? 0u : 1u);
    if (fell & PIN_BIT_B) aa->g.nono.grid[aa->g.nono.cur] = 2u;
    int ok = 1;
    for (int i = 0; i < 25; ++i) if ((aa->g.nono.grid[i] == 1u) != NONO_SOL[aa->g.nono.puz % 3u][i]) ok = 0;
    if (ok) { aa->game_over = 1u; arc_hi_update(aa, aa->score + 100u); }
}
static void nono_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0xFFFFu);
    prog_text5x7_center(fb, 2, 0x1082u, aa->game_over ? "SOLVED!" : "PICROSS 5X5");
    for (int r = 0; r < 5; ++r) {
        uint8_t cnt = 0u; for (int c = 0; c < 5; ++c) cnt += NONO_SOL[aa->g.nono.puz % 3u][r * 5 + c];
        prog_char5x7(fb, 14, 30 + r * 16, (char)('0' + cnt), 0x1B98u, 0u, 0u);
    }
    for (int c = 0; c < 5; ++c) {
        uint8_t cnt = 0u; for (int r = 0; r < 5; ++r) cnt += NONO_SOL[aa->g.nono.puz % 3u][r * 5 + c];
        prog_char5x7(fb, 34 + c * 16, 15, (char)('0' + cnt), 0x1B98u, 0u, 0u);
    }
    for (int r = 0; r < 5; ++r) for (int c = 0; c < 5; ++c) {
        int i = r * 5 + c, x = 28 + c * 16, y = 26 + r * 16;
        uint8_t v = aa->g.nono.grid[i];
        eco_fb_rectfill(fb, x, y, x + 14, y + 14, v == 1u ? 0x1082u : 0xDEFBu);
        eco_fb_rect(fb, x, y, x + 14, y + 14, i == aa->g.nono.cur ? P_COL_ORANGE : 0x8410u);
        if (v == 2u) prog_char5x7(fb, x + 5, y + 4, 'X', 0xD000u, 0u, 0u);
    }
    prog_text5x7_center(fb, 114, 0x4208u, "DL:CUR A:FILL B:X");
}

/* ================ 31: SOKOBAN ================ */
static const char SOK_LVL[3][65] = {
    "#########......##.@$.$.##..##..##..B...##......#########........",
    "#########..@...##.$$.#.##..B...##..#.###..#....#########........",
    "#########..@...##.$#$..##..B#..##..#...##......#########........",
};
static void sok_load(ArcadeArena *aa, uint8_t l) {
    aa->g.sok.lvl = (uint8_t)(l % 3u); aa->g.sok.moves = 0u;
    for (int i = 0; i < 64; ++i) {
        char ch = SOK_LVL[aa->g.sok.lvl][i];
        if (ch == '@') { aa->g.sok.px = (uint8_t)(i & 7); aa->g.sok.py = (uint8_t)(i >> 3); aa->g.sok.map[i] = 0u; }
        else if (ch == '#') aa->g.sok.map[i] = 1u;
        else if (ch == '$') aa->g.sok.map[i] = 2u;
        else if (ch == 'B') aa->g.sok.map[i] = 3u;
        else aa->g.sok.map[i] = 0u;
    }
}
static void sok_init(ArcadeArena *aa) { prog_memzero(&aa->g.sok, sizeof(aa->g.sok)); sok_load(aa, 0u); }
static void sok_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (dial != 0) aa->g.sok.dir = (uint8_t)(((int32_t)aa->g.sok.dir + dial) & 3);
    if (fell & PIN_BIT_B) { sok_load(aa, (uint8_t)(aa->g.sok.lvl + 1u)); return; }
    if (fell & PIN_BIT_A) {
        static const int8_t DX[4] = {1,0,-1,0}, DY[4] = {0,1,0,-1};
        int nx = aa->g.sok.px + DX[aa->g.sok.dir], ny = aa->g.sok.py + DY[aa->g.sok.dir];
        if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8 && aa->g.sok.map[ny * 8 + nx] != 1u) {
            if (aa->g.sok.map[ny * 8 + nx] == 2u) {
                int bx = nx + DX[aa->g.sok.dir], by = ny + DY[aa->g.sok.dir];
                if (bx >= 0 && bx < 8 && by >= 0 && by < 8 && aa->g.sok.map[by * 8 + bx] != 1u && aa->g.sok.map[by * 8 + bx] != 2u) {
                    aa->g.sok.map[ny * 8 + nx] = 0u; aa->g.sok.map[by * 8 + bx] = 2u;
                    aa->g.sok.px = (uint8_t)nx; aa->g.sok.py = (uint8_t)ny; aa->g.sok.moves++;
                    arc_hi_update(aa, aa->score + 10u);
                }
            } else { aa->g.sok.px = (uint8_t)nx; aa->g.sok.py = (uint8_t)ny; aa->g.sok.moves++; }
        }
    }
}
static void sok_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const char DN[4][2] = { ">", "v", "<", "^" };
    prog_fill_screen(fb, 0x2945u);
    prog_text5x7(fb, 6, 3, P_COL_GOLD, 0u, 0u, "SOKOBAN"); prog_text5x7(fb, 108, 3, P_COL_CYAN, 0u, 0u, DN[aa->g.sok.dir & 3u]);
    for (int r = 0; r < 8; ++r) for (int c = 0; c < 8; ++c) {
        int x = 16 + c * 12, y = 16 + r * 12; uint8_t v = aa->g.sok.map[r * 8 + c];
        if (v == 1u) eco_fb_rectfill(fb, x, y, x + 11, y + 11, 0x6B4Du);
        else if (v == 2u) { eco_fb_rectfill(fb, x + 1, y + 1, x + 10, y + 10, 0xC441u); eco_fb_rect(fb, x + 1, y + 1, x + 10, y + 10, P_COL_GOLD); }
        else if (v == 3u) eco_fb_rect(fb, x + 3, y + 3, x + 8, y + 8, P_COL_GREEN);
    }
    eco_fb_rectfill(fb, 18 + aa->g.sok.px * 12, 18 + aa->g.sok.py * 12, 25 + aa->g.sok.px * 12, 25 + aa->g.sok.py * 12, P_COL_CYAN);
    prog_text5x7_center(fb, 117, 0xDEDBu, "DL:DIR A:PUSH B:LVL");
}

/* ================ 32: MASTERMIND ================ */
static void mm_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.mm, sizeof(aa->g.mm));
    for (int i = 0; i < 4; ++i) aa->g.mm.secret[i] = (uint8_t)arc_rand_n(aa, 6u);
}
static void mm_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; mm_init(aa); } return; }
    if (dial != 0) aa->g.mm.guess[aa->g.mm.row][aa->g.mm.col] = (uint8_t)(((int32_t)aa->g.mm.guess[aa->g.mm.row][aa->g.mm.col] + dial) % 6 + 6) % 6;
    if (fell & PIN_BIT_A) { aa->g.mm.col = (uint8_t)((aa->g.mm.col + 1u) & 3u); }
    if (fell & PIN_BIT_B) {
        uint8_t r = aa->g.mm.row, ex = 0u, nr = 0u, su[4] = {0}, gu[4] = {0};
        for (int i = 0; i < 4; ++i) if (aa->g.mm.guess[r][i] == aa->g.mm.secret[i]) { ex++; su[i] = gu[i] = 1u; }
        for (int i = 0; i < 4; ++i) if (!gu[i]) for (int j = 0; j < 4; ++j) if (!su[j] && aa->g.mm.guess[r][i] == aa->g.mm.secret[j]) { nr++; su[j] = 1u; break; }
        aa->g.mm.exact[r] = ex; aa->g.mm.near[r] = nr;
        if (ex == 4u) { aa->game_over = 1u; arc_hi_update(aa, 9u - r); return; }
        if (++aa->g.mm.row >= 8u) aa->game_over = 1u;
    }
}
static void mm_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const uint16_t PC[6] = { P_COL_RED, P_COL_GREEN, P_COL_CYAN, P_COL_GOLD, P_COL_PINK, P_COL_ORANGE };
    prog_fill_screen(fb, 0x3921u);
    prog_text5x7_center(fb, 2, P_COL_GOLD, "MASTERMIND");
    for (int r = 0; r < 8; ++r) {
        int y = 14 + r * 12;
        for (int c = 0; c < 4; ++c) {
            int x = 14 + c * 18;
            eco_fb_rectfill(fb, x, y, x + 9, y + 9, r <= aa->g.mm.row ? PC[aa->g.mm.guess[r][c] % 6u] : 0x2104u);
            if (r == aa->g.mm.row && c == aa->g.mm.col) eco_fb_rect(fb, x - 1, y - 1, x + 10, y + 10, P_COL_WHITE);
        }
        for (int k = 0; k < aa->g.mm.exact[r]; ++k) eco_fb_rectfill(fb, 92 + k * 7, y + 2, 96 + k * 7, y + 6, P_COL_BLACK);
        for (int k = 0; k < aa->g.mm.near[r]; ++k) eco_fb_rectfill(fb, 92 + (aa->g.mm.exact[r] + k) * 7, y + 2, 96 + (aa->g.mm.exact[r] + k) * 7, y + 6, P_COL_WHITE);
    }
    prog_text5x7_center(fb, 115, 0xDEDBu, "DL:COL A:NXT B:TRY");
}

/* ================ 33: YAHTZEE ================ */
static void yz_roll(ArcadeArena *aa) {
    for (int i = 0; i < 5; ++i) if (!(aa->g.yz.hold & (1u << i))) aa->g.yz.dice[i] = (uint8_t)(1u + arc_rand_n(aa, 6u));
}
static void yz_init(ArcadeArena *aa) { prog_memzero(&aa->g.yz, sizeof(aa->g.yz)); yz_roll(aa); aa->g.yz.rolls = 1u; }
static void yz_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (dial != 0) { int32_t c = ((int32_t)aa->g.yz.cur + dial) % 5; if (c < 0) c += 5; aa->g.yz.cur = (uint8_t)c; }
    if (fell & PIN_BIT_A) aa->g.yz.hold ^= (uint8_t)(1u << aa->g.yz.cur);
    if (fell & PIN_BIT_B) {
        if (aa->g.yz.rolls < 3u) { yz_roll(aa); aa->g.yz.rolls++; }
        else {
            uint16_t sum = 0u; uint8_t cnt[7] = {0};
            for (int i = 0; i < 5; ++i) { sum += aa->g.yz.dice[i]; cnt[aa->g.yz.dice[i] % 7u]++; }
            uint8_t mx = 0u; for (int i = 1; i <= 6; ++i) if (cnt[i] > mx) mx = cnt[i];
            if (mx == 5u) sum = 50u; else if (mx == 4u) sum += 10u;
            aa->g.yz.total += sum; arc_hi_update(aa, aa->g.yz.total);
            aa->g.yz.hold = 0u; aa->g.yz.rolls = 1u; yz_roll(aa);
        }
    }
}
static void yz_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0x5000u);
    char b[16]; prog_fmt_u32(b, aa->g.yz.total); prog_text5x7(fb, 6, 4, P_COL_GOLD, 0u, 0u, "YAHTZEE"); prog_text5x7(fb, 90, 4, P_COL_WHITE, 0u, 0u, b);
    for (int i = 0; i < 5; ++i) {
        int x = 8 + i * 23, y = (aa->g.yz.hold & (1u << i)) ? 34 : 46;
        eco_fb_rectfill(fb, x, y, x + 19, y + 19, 0xFFFBu);
        eco_fb_rect(fb, x, y, x + 19, y + 19, i == aa->g.yz.cur ? P_COL_GOLD : P_COL_BLACK);
        prog_char5x7(fb, x + 7, y + 6, (char)('0' + aa->g.yz.dice[i]), P_COL_BLACK, 0u, 0u);
    }
    prog_fmt_u32(b, aa->g.yz.rolls); prog_text5x7(fb, 34, 82, P_COL_WHITE, 0u, 0u, "ROLL "); prog_text5x7(fb, 66, 82, P_COL_GOLD, 0u, 0u, b); prog_text5x7(fb, 76, 82, P_COL_WHITE, 0u, 0u, "/3");
    prog_text5x7_center(fb, 115, P_COL_GOLD, "DL:DIE A:HLD B:ROLL");
}

/* ================ 34: MAHJONG SOLITAIRE ================ */
static void mj_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.mj, sizeof(aa->g.mj));
    for (int i = 0; i < 24; ++i) aa->g.mj.tiles[i] = (uint8_t)((i / 2) % 8u + 1u);
    for (int i = 23; i > 0; --i) { int j = (int)arc_rand_n(aa, (uint32_t)i + 1u); uint8_t t = aa->g.mj.tiles[i]; aa->g.mj.tiles[i] = aa->g.mj.tiles[j]; aa->g.mj.tiles[j] = t; }
    aa->g.mj.pick = 0xFFu; aa->g.mj.n_pairs = 12u;
}
static void mj_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (dial != 0) { int32_t s = ((int32_t)aa->g.mj.sel + dial) % 24; if (s < 0) s += 24; aa->g.mj.sel = (uint8_t)s; }
    if (fell & PIN_BIT_A && aa->g.mj.tiles[aa->g.mj.sel]) {
        if (aa->g.mj.pick == 0xFFu) aa->g.mj.pick = aa->g.mj.sel;
        else if (aa->g.mj.pick != aa->g.mj.sel && aa->g.mj.tiles[aa->g.mj.pick] == aa->g.mj.tiles[aa->g.mj.sel]) {
            aa->g.mj.tiles[aa->g.mj.pick] = 0u; aa->g.mj.tiles[aa->g.mj.sel] = 0u;
            aa->g.mj.pick = 0xFFu; aa->g.mj.n_pairs--; arc_hi_update(aa, aa->score + 20u);
            if (!aa->g.mj.n_pairs) aa->game_over = 1u;
        } else aa->g.mj.pick = aa->g.mj.sel;
    }
}
static void mj_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const char SYM[9] = { ' ','B','C','D','E','F','G','N','W' };
    static const uint16_t SC[9] = { 0, P_COL_GREEN, P_COL_RED, P_COL_CYAN, 0x1B98u, P_COL_ORANGE, P_COL_PINK, 0x0000u, 0xD000u };
    prog_fill_screen(fb, 0x0326u);
    prog_text5x7_center(fb, 3, P_COL_GOLD, aa->game_over ? "CLEARED!" : "MAHJONG");
    for (int i = 0; i < 24; ++i) if (aa->g.mj.tiles[i]) {
        int x = 10 + (i % 6) * 18, y = 20 + (i / 6) * 22;
        eco_fb_rectfill(fb, x + 1, y + 2, x + 16, y + 20, 0x4208u);
        eco_fb_rectfill(fb, x, y, x + 15, y + 18, i == aa->g.mj.pick ? 0xFEE0u : 0xF79Au);
        eco_fb_rect(fb, x, y, x + 15, y + 18, i == aa->g.mj.sel ? P_COL_GOLD : 0x8410u);
        prog_char5x7(fb, x + 5, y + 5, SYM[aa->g.mj.tiles[i] & 8u ? 8u : aa->g.mj.tiles[i]], SC[aa->g.mj.tiles[i] % 9u], 0u, 0u);
    }
    prog_text5x7_center(fb, 117, P_COL_WHITE, "DL:TILE A:MATCH");
}

/* ================ 35: PARAROGUE (Procedural Dungeon Crawler!) ================ */
static void rog_gen_floor(ArcadeArena *aa) {
    for (int i = 0; i < 144; ++i) { aa->g.rog.map[i] = 0u; aa->g.rog.seen[i] = 0u; }
    /* Carve 2 overlapping rooms + corridor */
    for (int r = 1; r <= 5; ++r) for (int c = 1; c <= 6; ++c) aa->g.rog.map[r * 12 + c] = 1u;
    for (int r = 5; r <= 10; ++r) for (int c = 5; c <= 10; ++c) aa->g.rog.map[r * 12 + c] = 1u;
    for (int c = 3; c <= 8; ++c) aa->g.rog.map[5 * 12 + c] = 1u;
    for (int r = 2; r <= 9; ++r) aa->g.rog.map[r * 12 + 6] = 1u;
    aa->g.rog.px = 2u; aa->g.rog.py = 2u;
    aa->g.rog.map[9 * 12 + 9] = 2u; /* stairs down */
    aa->g.rog.map[4 * 12 + 2] = 3u; /* potion */
    aa->g.rog.map[7 * 12 + 9] = 5u; /* gold chest */
    aa->g.rog.ex[0] = 5; aa->g.rog.ey[0] = 3; aa->g.rog.ehp[0] = 3; aa->g.rog.ea[0] = 1;
    aa->g.rog.ex[1] = 8; aa->g.rog.ey[1] = 6; aa->g.rog.ehp[1] = 4; aa->g.rog.ea[1] = 1;
    aa->g.rog.ex[2] = 6; aa->g.rog.ey[2] = 9; aa->g.rog.ehp[2] = 5; aa->g.rog.ea[2] = 1;
}
static void rog_reveal(ArcadeArena *aa) {
    for (int dr = -2; dr <= 2; ++dr) for (int dc = -2; dc <= 2; ++dc) {
        int r = (int)aa->g.rog.py + dr, c = (int)aa->g.rog.px + dc;
        if (r >= 0 && r < 12 && c >= 0 && c < 12) aa->g.rog.seen[r * 12 + c] = 1u;
    }
}
static void rog_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.rog, sizeof(aa->g.rog));
    aa->g.rog.hp = 12u; aa->g.rog.max_hp = 12u; aa->g.rog.atk = 2u; aa->g.rog.depth = 1u; aa->g.rog.potions = 1u;
    rog_gen_floor(aa); rog_reveal(aa);
}
static void rog_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; rog_init(aa); } return; }
    if (dial != 0) aa->g.rog.dir = (uint8_t)(((int32_t)aa->g.rog.dir + dial) & 3);
    if ((fell & PIN_BIT_B) && aa->g.rog.potions > 0u) {
        aa->g.rog.potions--; aa->g.rog.hp = aa->g.rog.max_hp;
    }
    if (fell & PIN_BIT_A) {
        static const int8_t DX[4] = {1,0,-1,0}, DY[4] = {0,1,0,-1};
        int nx = (int)aa->g.rog.px + DX[aa->g.rog.dir], ny = (int)aa->g.rog.py + DY[aa->g.rog.dir];
        if (nx >= 0 && nx < 12 && ny >= 0 && ny < 12 && aa->g.rog.map[ny * 12 + nx] != 0u) {
            int hit_e = -1;
            for (int e = 0; e < 3; ++e) if (aa->g.rog.ea[e] && aa->g.rog.ex[e] == nx && aa->g.rog.ey[e] == ny) hit_e = e;
            if (hit_e >= 0) {
                if (aa->g.rog.ehp[hit_e] <= aa->g.rog.atk) { aa->g.rog.ea[hit_e] = 0u; arc_hi_update(aa, aa->score + 50u); }
                else { aa->g.rog.ehp[hit_e] = (uint8_t)(aa->g.rog.ehp[hit_e] - aa->g.rog.atk); }
                if (aa->g.rog.hp <= 1u) { aa->g.rog.hp = 0u; aa->game_over = 1u; return; }
                aa->g.rog.hp--;
            } else {
                aa->g.rog.px = (uint8_t)nx; aa->g.rog.py = (uint8_t)ny;
                uint8_t *cell = &aa->g.rog.map[ny * 12 + nx];
                if (*cell == 3u) { aa->g.rog.potions++; *cell = 1u; }
                else if (*cell == 5u) { arc_hi_update(aa, aa->score + 40u); *cell = 1u; }
                else if (*cell == 2u) { aa->g.rog.depth++; arc_hi_update(aa, aa->score + 100u); rog_gen_floor(aa); }
                rog_reveal(aa);
            }
        }
    }
}
static void rog_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const char DN[4][2] = { ">", "v", "<", "^" };
    prog_fill_screen(fb, 0x0821u);
    char b[16]; prog_fmt_u32(b, aa->g.rog.hp); prog_text5x7(fb, 4, 2, P_COL_RED, 0u, 0u, "HP:"); prog_text5x7(fb, 22, 2, P_COL_WHITE, 0u, 0u, b);
    prog_fmt_u32(b, aa->g.rog.depth); prog_text5x7(fb, 54, 2, P_COL_GOLD, 0u, 0u, "F"); prog_text5x7(fb, 60, 2, P_COL_GOLD, 0u, 0u, b);
    prog_fmt_u32(b, aa->score); prog_text5x7(fb, 86, 2, P_COL_CYAN, 0u, 0u, b);
    for (int r = 0; r < 12; ++r) for (int c = 0; c < 12; ++c) {
        if (!aa->g.rog.seen[r * 12 + c]) continue;
        int x = 16 + c * 8, y = 14 + r * 8; uint8_t v = aa->g.rog.map[r * 12 + c];
        if (v == 0u) eco_fb_rectfill(fb, x, y, x + 7, y + 7, 0x39E7u);
        else {
            eco_fb_rectfill(fb, x, y, x + 7, y + 7, 0x18E3u);
            if (v == 2u) prog_char5x7(fb, x + 1, y, '>', P_COL_GOLD, 0u, 0u);
            else if (v == 3u) eco_fb_rectfill(fb, x + 2, y + 2, x + 5, y + 5, P_COL_PINK);
            else if (v == 5u) eco_fb_rectfill(fb, x + 2, y + 2, x + 5, y + 5, P_COL_GOLD);
        }
    }
    for (int e = 0; e < 3; ++e) if (aa->g.rog.ea[e] && aa->g.rog.seen[aa->g.rog.ey[e] * 12 + aa->g.rog.ex[e]]) {
        int x = 16 + aa->g.rog.ex[e] * 8, y = 14 + aa->g.rog.ey[e] * 8;
        eco_fb_rectfill(fb, x + 1, y + 1, x + 6, y + 6, P_COL_RED);
    }
    int px = 16 + aa->g.rog.px * 8, py = 14 + aa->g.rog.py * 8;
    eco_fb_rectfill(fb, px + 1, py + 1, px + 6, py + 6, P_COL_GREEN);
    prog_text5x7(fb, 114, 14, P_COL_GOLD, 0u, 0u, DN[aa->g.rog.dir & 3u]);
    prog_text5x7_center(fb, 116, 0xC618u, aa->game_over ? "SLAIN! A:NEW" : "DL:DIR A:GO B:POT");
}

#endif /* ECO_ARCADE_MORE_H */