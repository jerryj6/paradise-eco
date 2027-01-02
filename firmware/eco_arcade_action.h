/*
 * PARACADE Action/Arcade Games (7 Complete Classics):
 *  11: SNAKE      — Classic growing snake, food spawns, wall/self collision
 *  12: TETRIS     — 7-bag, 7 pieces x 4 rotations, ghost piece, hold, line clears
 *  13: BREAKOUT   — 5x8 neon bricks, dial paddle, angle bounce, lives & levels
 *  14: PONG       — Dial paddle vs AI, score to 7
 *  15: FLAPPY     — Tama flapper w/ gravity & scrolling pipes
 *  16: SHOOTER    — Space wave shooter w/ auto-fire + burst
 *  17: ASTEROIDS  — Dial rotate (16-dir LUT), thrust, splitting rocks, wrap
 */
#ifndef ECO_ARCADE_ACTION_H
#define ECO_ARCADE_ACTION_H

/* ================ 11: SNAKE ================ */
static void sn_spawn_food(ArcadeArena *aa) {
    for (int tries = 0; tries < 40; ++tries) {
        uint8_t fx = (uint8_t)arc_rand_n(aa, 16u);
        uint8_t fy = (uint8_t)arc_rand_n(aa, 13u);
        int hit = 0;
        for (uint8_t i = 0u; i < aa->g.sn.len; ++i) if (aa->g.sn.sx[i] == fx && aa->g.sn.sy[i] == fy) hit = 1;
        if (!hit) { aa->g.sn.fx = fx; aa->g.sn.fy = fy; return; }
    }
}

static void sn_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.sn, sizeof(aa->g.sn));
    aa->g.sn.len = 4u; aa->g.sn.dir = 0u; /* 0=R,1=D,2=L,3=U */
    for (uint8_t i = 0u; i < 4u; ++i) { aa->g.sn.sx[i] = (uint8_t)(8u - i); aa->g.sn.sy[i] = 6u; }
    sn_spawn_food(aa);
}

static void sn_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; sn_init(aa); } return; }
    if (dial != 0) aa->g.sn.dir = (uint8_t)(((int32_t)aa->g.sn.dir + dial) & 3);
    aa->g.sn.acc++;
    if (aa->g.sn.acc < 4u) return;
    aa->g.sn.acc = 0u;
    int nx = aa->g.sn.sx[0] + (aa->g.sn.dir == 0u ? 1 : (aa->g.sn.dir == 2u ? -1 : 0));
    int ny = aa->g.sn.sy[0] + (aa->g.sn.dir == 1u ? 1 : (aa->g.sn.dir == 3u ? -1 : 0));
    if (nx < 0 || nx >= 16 || ny < 0 || ny >= 13) { aa->game_over = 1u; return; }
    for (uint8_t i = 0u; i < aa->g.sn.len; ++i) if (aa->g.sn.sx[i] == nx && aa->g.sn.sy[i] == ny) { aa->game_over = 1u; return; }
    uint32_t ate = (nx == aa->g.sn.fx && ny == aa->g.sn.fy);
    uint8_t new_len = (ate && aa->g.sn.len < 127u) ? (uint8_t)(aa->g.sn.len + 1u) : aa->g.sn.len;
    for (uint8_t i = new_len - 1u; i > 0u; --i) { aa->g.sn.sx[i] = aa->g.sn.sx[i - 1u]; aa->g.sn.sy[i] = aa->g.sn.sy[i - 1u]; }
    aa->g.sn.sx[0] = (uint8_t)nx; aa->g.sn.sy[0] = (uint8_t)ny;
    aa->g.sn.len = new_len;
    if (ate) { arc_hi_update(aa, aa->score + 10u); sn_spawn_food(aa); }
}

static void sn_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Authentic Nokia 3310 Olive-Green LCD Dot-Matrix Nostalgia! */
    prog_fill_screen(fb, 0x9DC8u);
    char buf[16]; prog_fmt_u32(buf, aa->score);
    prog_text5x7(fb, 4, 3, 0x2282u, 0u, 0u, "NOKIA");
    prog_text5x7(fb, 94, 3, 0x2282u, 0u, 0u, buf);
    eco_fb_rect(fb, 0, 12, 127, 115, 0x2282u);
    eco_fb_rectfill(fb, aa->g.sn.fx * 8 + 2, 14 + aa->g.sn.fy * 8, aa->g.sn.fx * 8 + 5, 14 + aa->g.sn.fy * 8 + 3, 0x2282u);
    for (uint8_t i = 0u; i < aa->g.sn.len; ++i) {
        int32_t x = aa->g.sn.sx[i] * 8, y = 13 + aa->g.sn.sy[i] * 8;
        eco_fb_rectfill(fb, x + 1, y + 1, x + 6, y + 6, 0x2282u);
        if (i == 0u) eco_fb_px(fb, x + 4, y + 2, 0x9DC8u);
    }
    prog_text5x7_center(fb, 118, 0x2282u, aa->game_over ? "GAME OVER A:NEW" : "DL:TURN C:MENU");
}

/* ================ 12: TETRIS ================ */
/* 7 tetrominoes encoded as 4x4 bitmasks (16-bit) per 4 rotations = 56 bytes */
static const uint16_t TET_SHAPES[7][4] = {
    { 0x0F00u, 0x2222u, 0x00F0u, 0x4444u }, /* I */
    { 0x6600u, 0x6600u, 0x6600u, 0x6600u }, /* O */
    { 0x4E00u, 0x4640u, 0x0E40u, 0x4C40u }, /* T */
    { 0x6C00u, 0x4620u, 0x06C0u, 0x8C40u }, /* S */
    { 0xC600u, 0x2640u, 0x0C60u, 0x4C80u }, /* Z */
    { 0x8E00u, 0x6440u, 0x0E20u, 0x44C0u }, /* J */
    { 0x2E00u, 0x4460u, 0x0E80u, 0xC440u }, /* L */
};
static const uint16_t TET_COLS[8] = {
    P_COL_BG, P_COL_CYAN, P_COL_GOLD, P_COL_PINK, P_COL_GREEN, P_COL_RED, 0x29DFu, P_COL_ORANGE
};

static uint8_t tet_next_bag(ArcadeArena *aa) {
    if (aa->g.tet.bag_i >= 7u) {
        for (uint8_t i = 0u; i < 7u; ++i) aa->g.tet.bag[i] = i;
        for (uint8_t i = 6u; i > 0u; --i) {
            uint8_t j = (uint8_t)arc_rand_n(aa, (uint32_t)i + 1u);
            uint8_t t = aa->g.tet.bag[i]; aa->g.tet.bag[i] = aa->g.tet.bag[j]; aa->g.tet.bag[j] = t;
        }
        aa->g.tet.bag_i = 0u;
    }
    return aa->g.tet.bag[aa->g.tet.bag_i++];
}

static uint32_t tet_fits(const ArcadeArena *aa, uint8_t p, uint8_t rot, int px, int py) {
    uint16_t m = TET_SHAPES[p % 7u][rot & 3u];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) {
        if (!(m & (0x8000u >> (r * 4 + c)))) continue;
        int x = px + c, y = py + r;
        if (x < 0 || x >= 10 || y >= 20) return 0u;
        if (y >= 0 && aa->g.tet.b[y * 10 + x]) return 0u;
    }
    return 1u;
}

static void tet_spawn(ArcadeArena *aa) {
    aa->g.tet.cur = aa->g.tet.next;
    aa->g.tet.next = tet_next_bag(aa);
    aa->g.tet.rot = 0u; aa->g.tet.px = 3; aa->g.tet.py = 0; aa->g.tet.hold_used = 0u;
    if (!tet_fits(aa, aa->g.tet.cur, 0u, 3, 0)) aa->game_over = 1u;
}

static void tet_lock(ArcadeArena *aa) {
    uint16_t m = TET_SHAPES[aa->g.tet.cur % 7u][aa->g.tet.rot & 3u];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) {
        if (!(m & (0x8000u >> (r * 4 + c)))) continue;
        int x = aa->g.tet.px + c, y = aa->g.tet.py + r;
        if (y >= 0 && y < 20 && x >= 0 && x < 10) aa->g.tet.b[y * 10 + x] = (uint8_t)(aa->g.tet.cur + 1u);
    }
    uint32_t cleared = 0u;
    for (int r = 19; r >= 0; --r) {
        int full = 1;
        for (int c = 0; c < 10; ++c) if (!aa->g.tet.b[r * 10 + c]) full = 0;
        if (full) {
            cleared++;
            for (int rr = r; rr > 0; --rr) for (int c = 0; c < 10; ++c) aa->g.tet.b[rr * 10 + c] = aa->g.tet.b[(rr - 1) * 10 + c];
            for (int c = 0; c < 10; ++c) aa->g.tet.b[c] = 0u;
            r++;
        }
    }
    if (cleared) {
        static const uint16_t PTS[5] = { 0, 100, 300, 500, 800 };
        aa->g.tet.lines = (uint16_t)(aa->g.tet.lines + cleared);
        aa->g.tet.lvl = (uint8_t)(aa->g.tet.lines / 5u + 1u);
        arc_hi_update(aa, aa->score + PTS[cleared > 4u ? 4u : cleared] * aa->g.tet.lvl);
    }
    tet_spawn(aa);
}

static void tet_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.tet, sizeof(aa->g.tet));
    aa->g.tet.bag_i = 7u; aa->g.tet.hold = 0xFFu; aa->g.tet.lvl = 1u;
    aa->g.tet.next = tet_next_bag(aa);
    tet_spawn(aa);
}

static void tet_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; tet_init(aa); } return; }
    if (dial != 0) {
        int step = dial > 0 ? 1 : -1;
        if (tet_fits(aa, aa->g.tet.cur, aa->g.tet.rot, aa->g.tet.px + step, aa->g.tet.py)) aa->g.tet.px = (int8_t)(aa->g.tet.px + step);
    }
    if (fell & PIN_BIT_A) {
        uint8_t nr = (uint8_t)((aa->g.tet.rot + 1u) & 3u);
        if (tet_fits(aa, aa->g.tet.cur, nr, aa->g.tet.px, aa->g.tet.py)) aa->g.tet.rot = nr;
        else if (tet_fits(aa, aa->g.tet.cur, nr, aa->g.tet.px - 1, aa->g.tet.py)) { aa->g.tet.px--; aa->g.tet.rot = nr; }
        else if (tet_fits(aa, aa->g.tet.cur, nr, aa->g.tet.px + 1, aa->g.tet.py)) { aa->g.tet.px++; aa->g.tet.rot = nr; }
    }
    if (fell & PIN_BIT_B) {
        while (tet_fits(aa, aa->g.tet.cur, aa->g.tet.rot, aa->g.tet.px, aa->g.tet.py + 1)) aa->g.tet.py++;
        tet_lock(aa);
        return;
    }
    if (fell & PIN_BIT_DIAL_CLICK && !aa->g.tet.hold_used) {
        if (aa->g.tet.hold == 0xFFu) { aa->g.tet.hold = aa->g.tet.cur; tet_spawn(aa); }
        else { uint8_t t = aa->g.tet.hold; aa->g.tet.hold = aa->g.tet.cur; aa->g.tet.cur = t; aa->g.tet.px = 3; aa->g.tet.py = 0; aa->g.tet.rot = 0u; }
        aa->g.tet.hold_used = 1u;
    }
    uint32_t spd = aa->g.tet.lvl < 6u ? (7u - aa->g.tet.lvl) : 2u;
    if (++aa->g.tet.acc >= spd) {
        aa->g.tet.acc = 0u;
        if (tet_fits(aa, aa->g.tet.cur, aa->g.tet.rot, aa->g.tet.px, aa->g.tet.py + 1)) aa->g.tet.py++;
        else tet_lock(aa);
    }
}

static void tet_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BG);
    const int32_t ox = 34, oy = 10, sz = 5;
    eco_fb_rect(fb, ox - 1, oy - 1, ox + 10 * sz, oy + 20 * sz, P_COL_BORDER);
    for (int r = 0; r < 20; ++r) for (int c = 0; c < 10; ++c) {
        uint8_t v = aa->g.tet.b[r * 10 + c];
        if (v) eco_fb_rectfill(fb, ox + c * sz, oy + r * sz, ox + c * sz + 3, oy + r * sz + 3, TET_COLS[v & 7u]);
    }
    /* Ghost drop */
    int gy = aa->g.tet.py;
    while (tet_fits(aa, aa->g.tet.cur, aa->g.tet.rot, aa->g.tet.px, gy + 1)) gy++;
    uint16_t m = TET_SHAPES[aa->g.tet.cur % 7u][aa->g.tet.rot & 3u];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) {
        if (!(m & (0x8000u >> (r * 4 + c)))) continue;
        eco_fb_rect(fb, ox + (aa->g.tet.px + c) * sz, oy + (gy + r) * sz, ox + (aa->g.tet.px + c) * sz + 3, oy + (gy + r) * sz + 3, P_COL_MUTED);
        eco_fb_rectfill(fb, ox + (aa->g.tet.px + c) * sz, oy + (aa->g.tet.py + r) * sz, ox + (aa->g.tet.px + c) * sz + 3, oy + (aa->g.tet.py + r) * sz + 3, TET_COLS[aa->g.tet.cur + 1u]);
    }
    char buf[12];
    prog_text5x7(fb, 3, 12, P_COL_MUTED, 0u, 0u, "HLD");
    if (aa->g.tet.hold != 0xFFu) {
        uint16_t hm = TET_SHAPES[aa->g.tet.hold % 7u][0];
        for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) if (hm & (0x8000u >> (r * 4 + c)))
            eco_fb_rectfill(fb, 4 + c * 4, 24 + r * 4, 6 + c * 4, 26 + r * 4, TET_COLS[aa->g.tet.hold + 1u]);
    }
    prog_text5x7(fb, 92, 12, P_COL_MUTED, 0u, 0u, "NXT");
    uint16_t nm = TET_SHAPES[aa->g.tet.next % 7u][0];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) if (nm & (0x8000u >> (r * 4 + c)))
        eco_fb_rectfill(fb, 93 + c * 4, 24 + r * 4, 95 + c * 4, 26 + r * 4, TET_COLS[aa->g.tet.next + 1u]);
    prog_text5x7(fb, 92, 54, P_COL_MUTED, 0u, 0u, "PTS");
    prog_fmt_u32(buf, aa->score); prog_text5x7(fb, 90, 64, P_COL_GOLD, 0u, 0u, buf);
    prog_text5x7(fb, 92, 82, P_COL_MUTED, 0u, 0u, "LNS");
    prog_fmt_u32(buf, aa->g.tet.lines); prog_text5x7(fb, 92, 92, P_COL_CYAN, 0u, 0u, buf);
    prog_draw_footer(fb, aa->game_over ? "TOP OUT A:NEW" : "DL:MV A:ROT B:DROP");
}

/* ================ 13: BREAKOUT ================ */
static void brk_reset_level(ArcadeArena *aa) {
    for (int i = 0; i < 40; ++i) aa->g.brk.bricks[i] = 1u;
    aa->g.brk.bx = 64 * 8; aa->g.brk.by = 80 * 8; aa->g.brk.vx = 14; aa->g.brk.vy = -16;
}
static void brk_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.brk, sizeof(aa->g.brk));
    aa->g.brk.pad_x = 52; aa->g.brk.lives = 3u; aa->g.brk.level = 1u; brk_reset_level(aa);
}
static void brk_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; brk_init(aa); } return; }
    aa->g.brk.pad_x = (int16_t)(aa->g.brk.pad_x + dial * 10);
    if (aa->g.brk.pad_x < 2) aa->g.brk.pad_x = 2;
    if (aa->g.brk.pad_x > 102) aa->g.brk.pad_x = 102;
    aa->g.brk.bx = (int16_t)(aa->g.brk.bx + aa->g.brk.vx);
    aa->g.brk.by = (int16_t)(aa->g.brk.by + aa->g.brk.vy);
    int bx = aa->g.brk.bx >> 3, by = aa->g.brk.by >> 3;
    if (bx <= 2 || bx >= 125) aa->g.brk.vx = (int16_t)(-aa->g.brk.vx);
    if (by <= 15) aa->g.brk.vy = (int16_t)(-aa->g.brk.vy);
    if (by >= 104 && by <= 110 && bx >= aa->g.brk.pad_x && bx <= aa->g.brk.pad_x + 24 && aa->g.brk.vy > 0) {
        aa->g.brk.vy = (int16_t)(-aa->g.brk.vy);
        aa->g.brk.vx = (int16_t)((bx - (aa->g.brk.pad_x + 12)) * 2);
    }
    if (by >= 116) {
        if (--aa->g.brk.lives == 0u) aa->game_over = 1u;
        else { aa->g.brk.bx = 64 * 8; aa->g.brk.by = 80 * 8; aa->g.brk.vy = -16; }
    }
    int left = 0;
    for (int r = 0; r < 5; ++r) for (int c = 0; c < 8; ++c) {
        if (!aa->g.brk.bricks[r * 8 + c]) continue;
        left++;
        int rx = 4 + c * 15, ry = 18 + r * 8;
        if (bx >= rx && bx <= rx + 13 && by >= ry && by <= ry + 6) {
            aa->g.brk.bricks[r * 8 + c] = 0u;
            aa->g.brk.vy = (int16_t)(-aa->g.brk.vy);
            arc_hi_update(aa, aa->score + 10u);
        }
    }
    if (!left) { aa->g.brk.level++; brk_reset_level(aa); }
}
static void brk_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const uint16_t RC[5] = { P_COL_RED, P_COL_ORANGE, P_COL_GOLD, P_COL_GREEN, P_COL_CYAN };
    prog_fill_screen(fb, P_COL_BG);
    char buf[12]; prog_fmt_u32(buf, aa->score); prog_draw_header(fb, "BREAKOUT", buf, P_COL_ORANGE);
    for (int r = 0; r < 5; ++r) for (int c = 0; c < 8; ++c) if (aa->g.brk.bricks[r * 8 + c])
        eco_fb_rectfill(fb, 4 + c * 15, 18 + r * 8, 16 + c * 15, 23 + r * 8, RC[r]);
    eco_fb_rectfill(fb, aa->g.brk.pad_x, 106, aa->g.brk.pad_x + 24, 109, P_COL_WHITE);
    eco_fb_rectfill(fb, (aa->g.brk.bx >> 3) - 2, (aa->g.brk.by >> 3) - 2, (aa->g.brk.bx >> 3) + 2, (aa->g.brk.by >> 3) + 2, P_COL_GOLD);
    prog_draw_footer(fb, aa->game_over ? "A:RETRY C:MENU" : "DL:PADDLE C:MENU");
}

/* ================ 14: PONG ================ */
static void png_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.png, sizeof(aa->g.png));
    aa->g.png.bx = 64 * 4; aa->g.png.by = 64 * 4; aa->g.png.vx = 10; aa->g.png.vy = 6;
    aa->g.png.py = 52; aa->g.png.ay = 52;
}
static void png_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; png_init(aa); } return; }
    aa->g.png.py = (int16_t)(aa->g.png.py + dial * 8);
    if (aa->g.png.py < 15) aa->g.png.py = 15; if (aa->g.png.py > 94) aa->g.png.py = 94;
    aa->g.png.bx = (int16_t)(aa->g.png.bx + aa->g.png.vx);
    aa->g.png.by = (int16_t)(aa->g.png.by + aa->g.png.vy);
    int bx = aa->g.png.bx >> 2, by = aa->g.png.by >> 2;
    if (aa->g.png.ay + 10 < by && aa->g.png.ay < 94) aa->g.png.ay += 2;
    else if (aa->g.png.ay + 10 > by && aa->g.png.ay > 15) aa->g.png.ay -= 2;
    if (by <= 15 || by >= 112) aa->g.png.vy = (int16_t)(-aa->g.png.vy);
    if (bx <= 10 && by >= aa->g.png.py && by <= aa->g.png.py + 22 && aa->g.png.vx < 0) aa->g.png.vx = (int16_t)(-aa->g.png.vx);
    if (bx >= 116 && by >= aa->g.png.ay && by <= aa->g.png.ay + 22 && aa->g.png.vx > 0) aa->g.png.vx = (int16_t)(-aa->g.png.vx);
    if (bx < 0) { aa->g.png.as++; aa->g.png.bx = 64 * 4; aa->g.png.by = 64 * 4; aa->g.png.vx = 10; }
    if (bx > 127) { aa->g.png.ps++; arc_hi_update(aa, aa->g.png.ps); aa->g.png.bx = 64 * 4; aa->g.png.by = 64 * 4; aa->g.png.vx = -10; }
    if (aa->g.png.ps >= 7u || aa->g.png.as >= 7u) aa->game_over = 1u;
}
static void png_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Pure-Black CRT Phosphor Green Monitor */
    prog_fill_screen(fb, P_COL_BLACK);
    char buf[16]; prog_fmt_u32(buf, aa->g.png.ps); prog_fmt_str_cat(buf, sizeof(buf), ":");
    char b2[6]; prog_fmt_u32(b2, aa->g.png.as); prog_fmt_str_cat(buf, sizeof(buf), b2);
    prog_text5x7_s2(fb, 46, 2, 0x2720u, buf);
    for (int y = 18; y < 114; y += 8) eco_fb_rectfill(fb, 63, y, 64, y + 3, 0x03E0u);
    eco_fb_rectfill(fb, 6, aa->g.png.py, 9, aa->g.png.py + 21, 0x2720u);
    eco_fb_rectfill(fb, 118, aa->g.png.ay, 121, aa->g.png.ay + 21, 0x2720u);
    eco_fb_rectfill(fb, (aa->g.png.bx >> 2) - 2, (aa->g.png.by >> 2) - 2, (aa->g.png.bx >> 2) + 2, (aa->g.png.by >> 2) + 2, 0x87F0u);
    prog_text5x7_center(fb, 118, 0x03E0u, aa->game_over ? "A:NEW C:MENU" : "CRT PONG TO 7");
}

/* ================ 15: FLAPPY TAMA ================ */
static void flp_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.flp, sizeof(aa->g.flp));
    aa->g.flp.y = 56 * 4;
    for (int i = 0; i < 3; ++i) { aa->g.flp.px[i] = (int16_t)(90 + i * 48); aa->g.flp.pg[i] = (uint8_t)(28 + arc_rand_n(aa, 44u)); }
}
static void flp_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; flp_init(aa); } return; }
    if ((fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) || dial != 0) aa->g.flp.vy = -12;
    aa->g.flp.vy = (int16_t)(aa->g.flp.vy + 2);
    aa->g.flp.y = (int16_t)(aa->g.flp.y + aa->g.flp.vy);
    int py = aa->g.flp.y >> 2;
    if (py < 14 || py > 108) { aa->game_over = 1u; return; }
    for (int i = 0; i < 3; ++i) {
        aa->g.flp.px[i] = (int16_t)(aa->g.flp.px[i] - 2);
        if (aa->g.flp.px[i] < -14) { aa->g.flp.px[i] = 132; aa->g.flp.pg[i] = (uint8_t)(26 + arc_rand_n(aa, 46u)); arc_hi_update(aa, aa->score + 1u); }
        if (aa->g.flp.px[i] <= 34 && aa->g.flp.px[i] + 12 >= 24) {
            if (py < aa->g.flp.pg[i] || py + 8 > aa->g.flp.pg[i] + 32) aa->game_over = 1u;
        }
    }
}
static void flp_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Bright Daytime Sky + Fluffy Clouds + Pipe Lips + Cute Pixel Tama Bird */
    prog_fill_screen(fb, 0x5E7Fu);
    /* Fluffy clouds */
    int32_t cs = (int32_t)(aa->ticks & 127u);
    for (int i = 0; i < 3; ++i) {
        int32_t cx = (i * 48 + 128 - cs) & 127;
        eco_fb_rectfill(fb, cx, 24 + (i & 1) * 10, cx + 18, 29 + (i & 1) * 10, 0xFFFFu);
        eco_fb_rectfill(fb, cx + 4, 20 + (i & 1) * 10, cx + 14, 24 + (i & 1) * 10, 0xFFFFu);
    }
    for (int i = 0; i < 3; ++i) {
        int x = aa->g.flp.px[i], g = aa->g.flp.pg[i];
        if (g > 4) {
            eco_fb_rectfill(fb, x, 0, x + 12, g, 0x2665u);
            eco_fb_rectfill(fb, x - 2, g - 5, x + 14, g, 0x3F2Au);
        }
        eco_fb_rectfill(fb, x, g + 32, x + 12, 111, 0x2665u);
        eco_fb_rectfill(fb, x - 2, g + 32, x + 14, g + 37, 0x3F2Au);
    }
    /* Lush grass floor */
    eco_fb_rectfill(fb, 0, 112, 127, 115, 0x4EC5u);
    eco_fb_rectfill(fb, 0, 116, 127, 127, 0xC530u);
    /* Cute Tama Bird with eye, orange beak & animated wing */
    int py = aa->g.flp.y >> 2;
    eco_fb_rectfill(fb, 24, py, 33, py + 8, 0xFEE0u);
    eco_fb_rectfill(fb, 25, py + 4, 29, py + ((aa->ticks & 2u) ? 7 : 5), 0xFFFFu);
    eco_fb_px(fb, 31, py + 2, P_COL_BLACK);
    eco_fb_rectfill(fb, 33, py + 4, 36, py + 6, P_COL_ORANGE);
    char buf[12]; prog_fmt_u32(buf, aa->score);
    prog_text5x7_s2(fb, 58, 6, 0xFFFFu, buf);
    prog_text5x7_center(fb, 118, 0x2104u, aa->game_over ? "A:RETRY C:MENU" : "A/DL:FLAP");
}

/* ================ 16: SPACE SHOOTER ================ */
static void sht_spawn_wave(ArcadeArena *aa) {
    for (int i = 0; i < 12; ++i) {
        aa->g.sht.ex[i] = (uint8_t)(16 + (i % 6) * 18);
        aa->g.sht.ey[i] = (uint8_t)(20 + (i / 6) * 16);
        aa->g.sht.ea[i] = 1u;
    }
}
static void sht_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.sht, sizeof(aa->g.sht));
    aa->g.sht.px = 60; aa->g.sht.lives = 3u; aa->g.sht.wave = 1u; sht_spawn_wave(aa);
}
static void sht_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; sht_init(aa); } return; }
    aa->g.sht.px = (int16_t)(aa->g.sht.px + dial * 8);
    if (aa->g.sht.px < 4) aa->g.sht.px = 4; if (aa->g.sht.px > 114) aa->g.sht.px = 114;
    if (aa->g.sht.cd > 0u) aa->g.sht.cd--;
    if (aa->g.sht.cd == 0u || (fell & PIN_BIT_A)) {
        for (int i = 0; i < 8; ++i) if (!aa->g.sht.ba[i]) {
            aa->g.sht.bx[i] = (uint8_t)(aa->g.sht.px + 4); aa->g.sht.by[i] = 98u; aa->g.sht.ba[i] = 1u; aa->g.sht.cd = 4u; break;
        }
    }
    for (int i = 0; i < 8; ++i) if (aa->g.sht.ba[i]) {
        if (aa->g.sht.by[i] < 16u) aa->g.sht.ba[i] = 0u;
        else aa->g.sht.by[i] = (uint8_t)(aa->g.sht.by[i] - 5u);
    }
    int alive = 0;
    for (int e = 0; e < 12; ++e) if (aa->g.sht.ea[e]) {
        alive++;
        if ((aa->ticks & 7u) == 0u) aa->g.sht.ey[e]++;
        if (aa->g.sht.ey[e] > 98u) { aa->game_over = 1u; return; }
        for (int b = 0; b < 8; ++b) if (aa->g.sht.ba[b]) {
            if (aa->g.sht.bx[b] >= aa->g.sht.ex[e] && aa->g.sht.bx[b] <= aa->g.sht.ex[e] + 10 &&
                aa->g.sht.by[b] >= aa->g.sht.ey[e] && aa->g.sht.by[b] <= aa->g.sht.ey[e] + 8) {
                aa->g.sht.ea[e] = 0u; aa->g.sht.ba[b] = 0u; arc_hi_update(aa, aa->score + 20u);
            }
        }
    }
    if (!alive) { aa->g.sht.wave++; sht_spawn_wave(aa); }
}
static void sht_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Deep Space Starfield + Classic Pixel Invader Sprites */
    prog_fill_screen(fb, 0x0002u);
    for (uint32_t i = 0u; i < 20u; ++i) eco_fb_px(fb, (int32_t)((i * 37u) & 127u), (int32_t)((i * 23u + aa->ticks) & 127u), 0x8410u);
    char buf[12]; prog_fmt_u32(buf, aa->score);
    prog_text5x7(fb, 4, 2, P_COL_PINK, 0u, 0u, "INVADERS"); prog_text5x7(fb, 98, 2, P_COL_GOLD, 0u, 0u, buf);
    for (int e = 0; e < 12; ++e) if (aa->g.sht.ea[e]) {
        int32_t x = aa->g.sht.ex[e], y = aa->g.sht.ey[e];
        uint16_t col = e < 6 ? P_COL_PINK : P_COL_GREEN;
        eco_fb_rectfill(fb, x + 1, y + 1, x + 8, y + 4, col);
        eco_fb_px(fb, x, y + 3, col); eco_fb_px(fb, x + 9, y + 3, col);
        eco_fb_px(fb, x + 2, y + 2, P_COL_BLACK); eco_fb_px(fb, x + 7, y + 2, P_COL_BLACK);
        eco_fb_px(fb, x + ((aa->ticks >> 2) & 1u ? 1 : 2), y + 5, col);
        eco_fb_px(fb, x + ((aa->ticks >> 2) & 1u ? 8 : 7), y + 5, col);
    }
    for (int b = 0; b < 8; ++b) if (aa->g.sht.ba[b])
        eco_fb_rectfill(fb, aa->g.sht.bx[b], aa->g.sht.by[b], aa->g.sht.bx[b] + 1, aa->g.sht.by[b] + 4, P_COL_GOLD);
    eco_fb_rectfill(fb, aa->g.sht.px, 104, aa->g.sht.px + 9, 107, P_COL_CYAN);
    eco_fb_rectfill(fb, aa->g.sht.px + 3, 99, aa->g.sht.px + 6, 104, P_COL_WHITE);
    prog_text5x7_center(fb, 118, P_COL_MUTED, aa->game_over ? "A:RETRY C:MENU" : "DL:MOVE A:FIRE");
}

/* ================ 17: ASTEROIDS MINI ================ */
static const int8_t AST_COS[16] = { 16,15,11,6,0,-6,-11,-15,-16,-15,-11,-6,0,6,11,15 };
static const int8_t AST_SIN[16] = { 0,6,11,15,16,15,11,6,0,-6,-11,-15,-16,-15,-11,-6 };

static void ast_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.ast, sizeof(aa->g.ast));
    aa->g.ast.sx = 64 * 4; aa->g.ast.sy = 64 * 4; aa->g.ast.ang = 12u; aa->g.ast.lives = 3u;
    for (int i = 0; i < 4; ++i) {
        aa->g.ast.rx[i] = (int16_t)((20 + i * 28) * 4);
        aa->g.ast.ry[i] = (int16_t)((28 + (i & 1) * 60) * 4);
        aa->g.ast.rvx[i] = (int8_t)((i & 1) ? 3 : -3);
        aa->g.ast.rvy[i] = (int8_t)((i < 2) ? 2 : -2);
        aa->g.ast.rsz[i] = 2u;
    }
}
static void ast_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; aa->score = 0u; ast_init(aa); } return; }
    aa->g.ast.ang = (uint8_t)(((int32_t)aa->g.ast.ang + dial) & 15);
    if (fell & PIN_BIT_B) {
        aa->g.ast.vx = (int16_t)(aa->g.ast.vx + AST_COS[aa->g.ast.ang] / 4);
        aa->g.ast.vy = (int16_t)(aa->g.ast.vy + AST_SIN[aa->g.ast.ang] / 4);
    }
    if (fell & PIN_BIT_A) {
        for (int i = 0; i < 6; ++i) if (!aa->g.ast.ba[i]) {
            aa->g.ast.bx[i] = (uint8_t)(aa->g.ast.sx >> 2); aa->g.ast.by[i] = (uint8_t)(aa->g.ast.sy >> 2);
            aa->g.ast.bvx[i] = (int8_t)(AST_COS[aa->g.ast.ang] / 3);
            aa->g.ast.bvy[i] = (int8_t)(AST_SIN[aa->g.ast.ang] / 3);
            aa->g.ast.ba[i] = 1u; aa->g.ast.bt[i] = 24u; break;
        }
    }
    aa->g.ast.sx = (int16_t)((aa->g.ast.sx + aa->g.ast.vx + 512) & 511);
    aa->g.ast.sy = (int16_t)((aa->g.ast.sy + aa->g.ast.vy + 512) & 511);
    for (int i = 0; i < 6; ++i) if (aa->g.ast.ba[i]) {
        aa->g.ast.bx[i] = (uint8_t)((aa->g.ast.bx[i] + aa->g.ast.bvx[i]) & 127);
        aa->g.ast.by[i] = (uint8_t)((aa->g.ast.by[i] + aa->g.ast.bvy[i]) & 127);
        if (--aa->g.ast.bt[i] == 0u) aa->g.ast.ba[i] = 0u;
    }
    int alive = 0;
    for (int r = 0; r < 10; ++r) if (aa->g.ast.rsz[r]) {
        alive++;
        aa->g.ast.rx[r] = (int16_t)((aa->g.ast.rx[r] + aa->g.ast.rvx[r] + 512) & 511);
        aa->g.ast.ry[r] = (int16_t)((aa->g.ast.ry[r] + aa->g.ast.rvy[r] + 512) & 511);
        int rx = aa->g.ast.rx[r] >> 2, ry = aa->g.ast.ry[r] >> 2;
        int rad = aa->g.ast.rsz[r] == 2u ? 8 : 4;
        for (int b = 0; b < 6; ++b) if (aa->g.ast.ba[b]) {
            int dx = aa->g.ast.bx[b] - rx, dy = aa->g.ast.by[b] - ry;
            if (dx * dx + dy * dy <= rad * rad) {
                aa->g.ast.ba[b] = 0u;
                arc_hi_update(aa, aa->score + 25u);
                if (aa->g.ast.rsz[r] == 2u) {
                    aa->g.ast.rsz[r] = 1u;
                    for (int k = 0; k < 10; ++k) if (!aa->g.ast.rsz[k]) {
                        aa->g.ast.rx[k] = aa->g.ast.rx[r]; aa->g.ast.ry[k] = aa->g.ast.ry[r];
                        aa->g.ast.rvx[k] = (int8_t)(-aa->g.ast.rvx[r]); aa->g.ast.rvy[k] = aa->g.ast.rvy[r]; aa->g.ast.rsz[k] = 1u; break;
                    }
                } else aa->g.ast.rsz[r] = 0u;
            }
        }
    }
    if (!alive) ast_init(aa);
}
static void ast_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, P_COL_BLACK);
    char buf[12]; prog_fmt_u32(buf, aa->score); prog_draw_header(fb, "ASTEROID", buf, P_COL_CYAN);
    for (int r = 0; r < 10; ++r) if (aa->g.ast.rsz[r])
        prog_draw_circle(fb, aa->g.ast.rx[r] >> 2, aa->g.ast.ry[r] >> 2, aa->g.ast.rsz[r] == 2u ? 8 : 4, P_COL_MUTED);
    for (int b = 0; b < 6; ++b) if (aa->g.ast.ba[b])
        eco_fb_rectfill(fb, aa->g.ast.bx[b], aa->g.ast.by[b], aa->g.ast.bx[b] + 1, aa->g.ast.by[b] + 1, P_COL_GOLD);
    int sx = aa->g.ast.sx >> 2, sy = aa->g.ast.sy >> 2;
    prog_draw_line(fb, sx, sy, sx + AST_COS[aa->g.ast.ang] / 2, sy + AST_SIN[aa->g.ast.ang] / 2, P_COL_CYAN);
    eco_fb_rectfill(fb, sx - 1, sy - 1, sx + 1, sy + 1, P_COL_WHITE);
    prog_draw_footer(fb, "DL:ROT A:FIRE B:THRST");
}

#endif /* ECO_ARCADE_ACTION_H */