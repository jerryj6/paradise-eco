/*
 * PARACADE Card & Casino Games (6 Complete Classics):
 *   5: BLACKJACK  — Hit/Stand/Double, soft-17 dealer, natural 3:2
 *   6: HOLD'EM    — Heads-up vs AI, full 7-card best-5 evaluator (SF..HC)
 *   7: VID POKER  — Jacks or Better 5-card draw + authentic paytable
 *   8: SLOTS      — 3-reel staggered spin, 7/BAR/GEM/CHERRY paytable
 *   9: SOLITAIRE  — Klondike draw-1, smart legal-move dial + auto-foundation
 *  10: HI-LO      — Streak-multiplying High/Low card wagering
 */
#ifndef ECO_ARCADE_CARDS_H
#define ECO_ARCADE_CARDS_H

/* Shared 5-card poker hand evaluator (0=HC, 1=1P, 2=2P, 3=3K, 4=ST, 5=FL, 6=FH, 7=4K, 8=SF) */
static uint32_t poker_eval5(const uint8_t c[5], uint8_t *out_rank) {
    uint8_t rc[13] = {0}, sc[4] = {0};
    for (int i = 0; i < 5; ++i) { rc[card_rank(c[i])]++; sc[card_suit(c[i])]++; }
    uint32_t flush = 0u;
    for (int s = 0; s < 4; ++s) if (sc[s] == 5u) flush = 1u;
    uint32_t straight = 0u; int st_hi = -1;
    for (int r = 0; r <= 8; ++r) {
        if (rc[r] && rc[r + 1] && rc[r + 2] && rc[r + 3] && rc[r + 4]) { straight = 1u; st_hi = r + 4; }
    }
    if (rc[12] && rc[0] && rc[1] && rc[2] && rc[3]) { straight = 1u; st_hi = 3; } /* wheel A-2-3-4-5 */
    int quads = 0, trips = 0, pairs = 0, hi_pair = -1, hi = 0;
    for (int r = 12; r >= 0; --r) {
        if (rc[r] && hi == 0) hi = r;
        if (rc[r] == 4u) quads = r + 1;
        else if (rc[r] == 3u) trips = r + 1;
        else if (rc[r] == 2u) { pairs++; if (hi_pair < 0) hi_pair = r; }
    }
    uint8_t cat = 0u; uint32_t tb = (uint32_t)hi;
    if (straight && flush) { cat = 8u; tb = (uint32_t)st_hi; }
    else if (quads) { cat = 7u; tb = (uint32_t)quads; }
    else if (trips && pairs) { cat = 6u; tb = (uint32_t)trips; }
    else if (flush) cat = 5u;
    else if (straight) { cat = 4u; tb = (uint32_t)st_hi; }
    else if (trips) { cat = 3u; tb = (uint32_t)trips; }
    else if (pairs >= 2) { cat = 2u; tb = (uint32_t)hi_pair; }
    else if (pairs == 1) { cat = 1u; tb = (uint32_t)hi_pair; }
    if (out_rank) *out_rank = cat;
    return ((uint32_t)cat << 16) | (tb << 8) | (uint32_t)hi;
}

static uint32_t poker_eval7(const uint8_t cards[7], uint8_t *out_rank) {
    uint32_t best = 0u; uint8_t br = 0u; uint8_t h[5];
    for (int a = 0; a < 7; ++a) for (int b = a + 1; b < 7; ++b) {
        int k = 0;
        for (int i = 0; i < 7; ++i) if (i != a && i != b) h[k++] = cards[i];
        uint8_t r = 0u;
        uint32_t sc = poker_eval5(h, &r);
        if (sc > best) { best = sc; br = r; }
    }
    if (out_rank) *out_rank = br;
    return best;
}

/* ================ 5: BLACKJACK ================ */
static uint32_t bj_total(const uint8_t *h, uint8_t n, uint32_t *soft) {
    uint32_t t = 0u, aces = 0u;
    for (uint8_t i = 0u; i < n; ++i) {
        uint8_t r = card_rank(h[i]);
        if (r == 12u) { aces++; t += 11u; }
        else if (r >= 8u) t += 10u;
        else t += (uint32_t)(r + 2u);
    }
    while (t > 21u && aces > 0u) { t -= 10u; aces--; }
    if (soft) *soft = (aces > 0u) ? 1u : 0u;
    return t;
}

static void bj_deal(ArcadeArena *aa) {
    arc_shuffle_deck(aa, aa->g.bj.deck, 52u);
    aa->g.bj.dp = 0u; aa->g.bj.pn = 0u; aa->g.bj.dn = 0u;
    aa->g.bj.ph[aa->g.bj.pn++] = aa->g.bj.deck[aa->g.bj.dp++];
    aa->g.bj.dh[aa->g.bj.dn++] = aa->g.bj.deck[aa->g.bj.dp++];
    aa->g.bj.ph[aa->g.bj.pn++] = aa->g.bj.deck[aa->g.bj.dp++];
    aa->g.bj.dh[aa->g.bj.dn++] = aa->g.bj.deck[aa->g.bj.dp++];
    aa->g.bj.state = 1u;
    if (bj_total(aa->g.bj.ph, aa->g.bj.pn, 0) == 21u) {
        aa->g.bj.bank = (uint16_t)(aa->g.bj.bank + (aa->g.bj.bet * 3u) / 2u);
        aa->g.bj.res = 3u; aa->g.bj.state = 2u; arc_hi_update(aa, aa->g.bj.bank);
    }
}

static void bj_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.bj, sizeof(aa->g.bj));
    aa->g.bj.bank = 500u; aa->g.bj.bet = 25u;
}

static void bj_dealer_play(ArcadeArena *aa) {
    uint32_t soft = 0u;
    while (bj_total(aa->g.bj.dh, aa->g.bj.dn, &soft) < 17u ||
           (bj_total(aa->g.bj.dh, aa->g.bj.dn, &soft) == 17u && soft)) {
        if (aa->g.bj.dn < 10u) aa->g.bj.dh[aa->g.bj.dn++] = aa->g.bj.deck[aa->g.bj.dp++];
        else break;
    }
    uint32_t pt = bj_total(aa->g.bj.ph, aa->g.bj.pn, 0);
    uint32_t dt = bj_total(aa->g.bj.dh, aa->g.bj.dn, 0);
    if (dt > 21u || pt > dt) { aa->g.bj.bank += aa->g.bj.bet; aa->g.bj.res = 1u; }
    else if (pt == dt) { aa->g.bj.res = 2u; }
    else { aa->g.bj.bank = aa->g.bj.bank > aa->g.bj.bet ? (uint16_t)(aa->g.bj.bank - aa->g.bj.bet) : 100u; aa->g.bj.res = 0u; }
    aa->g.bj.state = 2u;
    arc_hi_update(aa, aa->g.bj.bank);
}

static void bj_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->g.bj.state == 0u) {
        if (dial != 0) {
            int32_t nb = (int32_t)aa->g.bj.bet + dial * 25;
            if (nb < 25) nb = 25; if (nb > 200) nb = 200;
            aa->g.bj.bet = (uint16_t)nb;
        }
        if (fell & PIN_BIT_A) bj_deal(aa);
    } else if (aa->g.bj.state == 1u) {
        if (fell & PIN_BIT_A && aa->g.bj.pn < 10u) {
            aa->g.bj.ph[aa->g.bj.pn++] = aa->g.bj.deck[aa->g.bj.dp++];
            if (bj_total(aa->g.bj.ph, aa->g.bj.pn, 0) > 21u) {
                aa->g.bj.bank = aa->g.bj.bank > aa->g.bj.bet ? (uint16_t)(aa->g.bj.bank - aa->g.bj.bet) : 100u;
                aa->g.bj.res = 0u; aa->g.bj.state = 2u;
            }
        } else if (fell & PIN_BIT_B) bj_dealer_play(aa);
        else if (fell & PIN_BIT_DIAL_CLICK && aa->g.bj.pn == 2u) {
            aa->g.bj.bet = (uint16_t)(aa->g.bj.bet * 2u);
            aa->g.bj.ph[aa->g.bj.pn++] = aa->g.bj.deck[aa->g.bj.dp++];
            if (bj_total(aa->g.bj.ph, aa->g.bj.pn, 0) > 21u) { aa->g.bj.res = 0u; aa->g.bj.state = 2u; }
            else bj_dealer_play(aa);
            aa->g.bj.bet = (uint16_t)(aa->g.bj.bet / 2u);
        }
    } else if (fell & (PIN_BIT_A | PIN_BIT_B)) {
        aa->g.bj.state = 0u;
    }
}

static void bj_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0x0240u);
    char buf[24];
    prog_fmt_u32(buf, aa->g.bj.bank); prog_text5x7(fb, 4, 3, P_COL_GOLD, 0u, 0u, "$"); prog_text5x7(fb, 10, 3, P_COL_GOLD, 0u, 0u, buf);
    prog_text5x7(fb, 76, 3, P_COL_MUTED, 0u, 0u, "BET:"); prog_fmt_u32(buf, aa->g.bj.bet); prog_text5x7(fb, 102, 3, P_COL_WHITE, 0u, 0u, buf);
    for (uint8_t i = 0u; i < aa->g.bj.dn; ++i) arc_draw_card(fb, 8 + i * 20, 18, aa->g.bj.dh[i], aa->g.bj.state == 2u || i == 0u, 0u);
    for (uint8_t i = 0u; i < aa->g.bj.pn; ++i) arc_draw_card(fb, 8 + i * 20, 68, aa->g.bj.ph[i], 1u, 0u);
    if (aa->g.bj.pn) { prog_fmt_u32(buf, bj_total(aa->g.bj.ph, aa->g.bj.pn, 0)); prog_text5x7(fb, 8, 98, P_COL_CYAN, 0u, 0u, buf); }
    if (aa->g.bj.state == 2u) {
        static const char RES[4][10] = { "LOSE", "WIN!", "PUSH", "BLACKJACK" };
        prog_text5x7_center(fb, 52, P_COL_GOLD, RES[aa->g.bj.res & 3u]);
    }
    prog_draw_footer(fb, aa->g.bj.state == 0u ? "DL:BET A:DEAL" : (aa->g.bj.state == 1u ? "A:HIT B:STD CLK:DBL" : "A/B:NEXT HAND"));
}

/* ================ 6: TEXAS HOLD'EM ================ */
static void he_deal(ArcadeArena *aa) {
    arc_shuffle_deck(aa, aa->g.he.deck, 52u);
    aa->g.he.p[0] = aa->g.he.deck[0]; aa->g.he.p[1] = aa->g.he.deck[1];
    aa->g.he.ai[0] = aa->g.he.deck[2]; aa->g.he.ai[1] = aa->g.he.deck[3];
    for (int i = 0; i < 5; ++i) aa->g.he.board[i] = aa->g.he.deck[4 + i];
    aa->g.he.stage = 0u; aa->g.he.pot = 40u; aa->g.he.sel = 1u;
}

static void he_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.he, sizeof(aa->g.he));
    aa->g.he.bank = 500u; aa->g.he.ai_bank = 500u; he_deal(aa);
}

static void he_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->g.he.stage == 4u) { if (fell & (PIN_BIT_A | PIN_BIT_B)) he_deal(aa); return; }
    if (dial != 0) {
        int32_t s = ((int32_t)aa->g.he.sel + dial) % 3;
        if (s < 0) s += 3;
        aa->g.he.sel = (uint8_t)s;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
        if (aa->g.he.sel == 0u) {
            aa->g.he.ai_bank += aa->g.he.pot; aa->g.he.stage = 4u; aa->msg_code = 0u;
        } else {
            if (aa->g.he.sel == 2u) aa->g.he.pot = (uint16_t)(aa->g.he.pot + 40u);
            aa->g.he.stage++;
            if (aa->g.he.stage == 4u) {
                uint8_t p7[7], a7[7];
                p7[0] = aa->g.he.p[0]; p7[1] = aa->g.he.p[1];
                a7[0] = aa->g.he.ai[0]; a7[1] = aa->g.he.ai[1];
                for (int i = 0; i < 5; ++i) { p7[2 + i] = aa->g.he.board[i]; a7[2 + i] = aa->g.he.board[i]; }
                uint32_t ps = poker_eval7(p7, &aa->g.he.p_rank);
                uint32_t as = poker_eval7(a7, &aa->g.he.ai_rank);
                if (ps >= as) { aa->g.he.bank += aa->g.he.pot; aa->msg_code = 1u; }
                else { aa->g.he.ai_bank += aa->g.he.pot; aa->msg_code = 2u; }
                arc_hi_update(aa, aa->g.he.bank);
            }
        }
    }
}

static void he_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const char HRK[9][6] = { "HIGH","PAIR","2PR","TRIPS","STR8","FLUSH","FULL","QUADS","STRFL" };
    prog_fill_screen(fb, 0x0220u);
    char buf[24];
    prog_text5x7(fb, 4, 3, P_COL_GOLD, 0u, 0u, "POT:$"); prog_fmt_u32(buf, aa->g.he.pot); prog_text5x7(fb, 34, 3, P_COL_GOLD, 0u, 0u, buf);
    prog_text5x7(fb, 76, 3, P_COL_CYAN, 0u, 0u, "$"); prog_fmt_u32(buf, aa->g.he.bank); prog_text5x7(fb, 82, 3, P_COL_CYAN, 0u, 0u, buf);
    arc_draw_card(fb, 44, 15, aa->g.he.ai[0], aa->g.he.stage == 4u, 0u);
    arc_draw_card(fb, 66, 15, aa->g.he.ai[1], aa->g.he.stage == 4u, 0u);
    uint8_t vis = aa->g.he.stage == 0u ? 0u : (aa->g.he.stage == 1u ? 3u : (aa->g.he.stage == 2u ? 4u : 5u));
    for (uint8_t i = 0u; i < 5u; ++i) arc_draw_card(fb, 10 + i * 22, 46, aa->g.he.board[i], i < vis, 0u);
    arc_draw_card(fb, 44, 77, aa->g.he.p[0], 1u, 0u);
    arc_draw_card(fb, 66, 77, aa->g.he.p[1], 1u, 0u);
    if (aa->g.he.stage == 4u) {
        prog_text5x7(fb, 4, 105, P_COL_GOLD, 0u, 0u, aa->msg_code == 1u ? "WIN!" : "LOSE");
        prog_text5x7(fb, 46, 105, P_COL_WHITE, 0u, 0u, HRK[aa->g.he.p_rank % 9u]);
        prog_draw_footer(fb, "A:NEXT HAND C:MENU");
    } else {
        static const char ACT[3][6] = { "FOLD", "CALL", "RAISE" };
        for (int i = 0; i < 3; ++i) {
            eco_fb_rectfill(fb, 8 + i * 38, 104, 42 + i * 38, 114, i == aa->g.he.sel ? P_COL_GOLD : P_COL_PANEL);
            prog_text5x7(fb, 12 + i * 38, 106, i == aa->g.he.sel ? P_COL_BLACK : P_COL_WHITE, 0u, 0u, ACT[i]);
        }
        prog_draw_footer(fb, "DL:ACT A:GO C:MENU");
    }
}

/* ================ 7: VIDEO POKER (Jacks or Better) ================ */
static void vp_deal(ArcadeArena *aa) {
    arc_shuffle_deck(aa, aa->g.vp.deck, 52u);
    for (int i = 0; i < 5; ++i) aa->g.vp.hand[i] = aa->g.vp.deck[i];
    aa->g.vp.hold = 0u; aa->g.vp.state = 0u; aa->g.vp.cur = 0u;
}

static void vp_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.vp, sizeof(aa->g.vp)); aa->g.vp.bank = 200u; vp_deal(aa);
}

static void vp_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->g.vp.state == 1u) { if (fell & (PIN_BIT_A | PIN_BIT_B)) vp_deal(aa); return; }
    if (dial != 0) {
        int32_t c = ((int32_t)aa->g.vp.cur + dial) % 5;
        if (c < 0) c += 5; aa->g.vp.cur = (uint8_t)c;
    }
    if (fell & PIN_BIT_A) aa->g.vp.hold ^= (uint8_t)(1u << aa->g.vp.cur);
    if (fell & PIN_BIT_B) {
        uint8_t dp = 5u;
        for (int i = 0; i < 5; ++i) if (!(aa->g.vp.hold & (1u << i))) aa->g.vp.hand[i] = aa->g.vp.deck[dp++];
        uint8_t rk = 0u;
        uint32_t sc = poker_eval5(aa->g.vp.hand, &rk);
        static const uint8_t PAY[9] = { 0, 1, 2, 3, 4, 6, 9, 25, 50 };
        uint32_t win = PAY[rk % 9u];
        if (rk == 1u && ((sc >> 8) & 0xFFu) < 9u) win = 0u; /* Jacks or Better */
        aa->g.vp.bank = (uint16_t)(aa->g.vp.bank + win * 10u - (win ? 0u : 5u));
        aa->g.vp.rank = rk; aa->g.vp.state = 1u; arc_hi_update(aa, aa->g.vp.bank);
    }
}

static void vp_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const char HRK[9][10] = { "NO PAY","PAIR","2 PAIR","TRIPS","STRAIGHT","FLUSH","FULL HSE","4 OF KIND","STR FLUSH" };
    /* Classic 90s Cobalt-Blue Bar-Top Video Poker Cabinet */
    prog_fill_screen(fb, 0x0013u);
    eco_fb_rect(fb, 2, 2, 125, 113, P_COL_GOLD);
    char buf[16]; prog_fmt_u32(buf, aa->g.vp.bank);
    prog_text5x7(fb, 6, 6, P_COL_GOLD, 0u, 0u, "JACKS+ $"); prog_text5x7(fb, 56, 6, P_COL_WHITE, 0u, 0u, buf);
    eco_fb_rectfill(fb, 6, 17, 121, 27, 0x000Bu);
    prog_text5x7_center(fb, 19, 0xFE44u, "SF50 4K25 FH9 FL6");
    for (int i = 0; i < 5; ++i) {
        uint32_t held = (aa->g.vp.hold >> i) & 1u;
        arc_draw_card(fb, 10 + i * 22, held ? 34 : 44, aa->g.vp.hand[i], 1u, i == aa->g.vp.cur);
        if (held) prog_text5x7(fb, 11 + i * 22, 64, P_COL_GOLD, 0u, 0u, "HLD");
    }
    if (aa->g.vp.state == 1u) prog_text5x7_center(fb, 86, P_COL_GOLD, HRK[aa->g.vp.rank % 9u]);
    eco_fb_rectfill(fb, 0, 116, 127, 127, 0x000Bu);
    prog_text5x7_center(fb, 118, P_COL_GOLD, aa->g.vp.state ? "A/B:DEAL C:MENU" : "DL:SEL A:HLD B:DRW");
}

/* ================ 8: SLOTS ================ */
static void sl_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.sl, sizeof(aa->g.sl)); aa->g.sl.bank = 250u; aa->g.sl.bet = 10u;
    aa->g.sl.reel[0] = 0u; aa->g.sl.reel[1] = 1u; aa->g.sl.reel[2] = 2u;
}

static void sl_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->g.sl.spinning) {
        uint32_t alive = 0u;
        for (int i = 0; i < 3; ++i) {
            if (aa->g.sl.spin[i] > 0u) {
                aa->g.sl.spin[i]--;
                aa->g.sl.reel[i] = (uint8_t)arc_rand_n(aa, 6u);
                alive = 1u;
            }
        }
        if (!alive) {
            aa->g.sl.spinning = 0u;
            uint8_t a = aa->g.sl.reel[0], b = aa->g.sl.reel[1], c = aa->g.sl.reel[2];
            static const uint16_t P3[6] = { 50, 25, 15, 10, 8, 5 };
            uint16_t win = 0u;
            if (a == b && b == c) win = (uint16_t)(aa->g.sl.bet * P3[a]);
            else if (a == b || b == c || a == c) win = (uint16_t)(aa->g.sl.bet * 2u);
            aa->g.sl.last_win = win;
            aa->g.sl.bank = (uint16_t)(aa->g.sl.bank + win);
            arc_hi_update(aa, aa->g.sl.bank);
        }
        return;
    }
    if (dial != 0) {
        int32_t nb = (int32_t)aa->g.sl.bet + dial * 5;
        if (nb < 5) nb = 5; if (nb > 50) nb = 50; aa->g.sl.bet = (uint16_t)nb;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
        if (aa->g.sl.bank < aa->g.sl.bet) aa->g.sl.bank = 100u;
        aa->g.sl.bank = (uint16_t)(aa->g.sl.bank - aa->g.sl.bet);
        aa->g.sl.spin[0] = 6u; aa->g.sl.spin[1] = 11u; aa->g.sl.spin[2] = 16u;
        aa->g.sl.spinning = 1u; aa->g.sl.last_win = 0u;
    }
}

static void sl_draw_sym(uint16_t *fb, int32_t x, int32_t y, uint8_t s) {
    if (s == 0u) { prog_text5x7_s2(fb, x + 9, y + 14, P_COL_RED, "7"); }
    else if (s == 1u) { eco_fb_rectfill(fb, x + 3, y + 14, x + 28, y + 28, P_COL_GOLD); prog_text5x7(fb, x + 7, y + 18, P_COL_BLACK, 0u, 0u, "BAR"); }
    else if (s == 2u) { /* Diamond */
        for (int i = 0; i < 8; ++i) eco_fb_rectfill(fb, x + 15 - i, y + 12 + i, x + 16 + i, y + 12 + i, P_COL_CYAN);
        for (int i = 0; i < 8; ++i) eco_fb_rectfill(fb, x + 8 + i, y + 20 + i, x + 23 - i, y + 20 + i, 0x059Fu);
    } else if (s == 3u) { /* Bell */
        eco_fb_rectfill(fb, x + 11, y + 13, x + 20, y + 23, P_COL_GOLD);
        eco_fb_rectfill(fb, x + 8, y + 24, x + 23, y + 27, P_COL_ORANGE);
        eco_fb_rectfill(fb, x + 14, y + 28, x + 17, y + 30, P_COL_WHITE);
    } else if (s == 4u) { /* Star */
        prog_text5x7_s2(fb, x + 9, y + 14, P_COL_GOLD, "*");
    } else { /* Cherries */
        prog_draw_line(fb, x + 11, y + 22, x + 16, y + 12, P_COL_GREEN);
        prog_draw_line(fb, x + 21, y + 22, x + 16, y + 12, P_COL_GREEN);
        eco_fb_rectfill(fb, x + 7, y + 22, x + 13, y + 28, P_COL_RED);
        eco_fb_rectfill(fb, x + 18, y + 22, x + 24, y + 28, P_COL_RED);
    }
}

static void sl_draw(const ArcadeArena *aa, uint16_t *fb) {
    /* Warm Burgundy Vegas Cabinet with flashing marquee bulbs */
    prog_fill_screen(fb, 0x4004u);
    for (int i = 0; i < 12; ++i) {
        uint16_t bulb = ((i + (aa->ticks >> 1)) & 1u) ? P_COL_GOLD : 0xF800u;
        eco_fb_rectfill(fb, 6 + i * 10, 18, 9 + i * 10, 21, bulb);
        eco_fb_rectfill(fb, 6 + i * 10, 82, 9 + i * 10, 85, bulb);
    }
    char buf[20]; prog_fmt_u32(buf, aa->g.sl.bank);
    prog_text5x7(fb, 6, 5, P_COL_GOLD, 0u, 0u, "JACKPOT $"); prog_text5x7(fb, 62, 5, P_COL_WHITE, 0u, 0u, buf);
    for (int i = 0; i < 3; ++i) {
        int32_t x = 10 + i * 38;
        eco_fb_rectfill(fb, x, 27, x + 32, 76, 0xFFFBu);
        eco_fb_rectfill(fb, x, 27, x + 32, 31, 0xBDB7u);
        eco_fb_rectfill(fb, x, 72, x + 32, 76, 0xBDB7u);
        eco_fb_rect(fb, x, 27, x + 32, 76, P_COL_GOLD);
        sl_draw_sym(fb, x, 31, aa->g.sl.reel[i] % 6u);
    }
    if (aa->g.sl.last_win) {
        prog_fmt_u32(buf, aa->g.sl.last_win);
        prog_text5x7(fb, 34, 94, P_COL_GREEN, 0u, 0u, "WIN +$"); prog_text5x7(fb, 70, 94, P_COL_GREEN, 0u, 0u, buf);
    }
    eco_fb_rectfill(fb, 0, 116, 127, 127, 0x2002u);
    prog_text5x7_center(fb, 118, P_COL_GOLD, "DL:BET A:SPIN C:MENU");
}

/* ================ 9: SOLITAIRE KLONDIKE ================ */
static uint32_t sol_can_tab(uint8_t src_c, uint8_t dst_c) {
    uint32_t sr = card_rank(src_c), dr = card_rank(dst_c);
    uint32_t sred = (card_suit(src_c) == 1u || card_suit(src_c) == 2u);
    uint32_t dred = (card_suit(dst_c) == 1u || card_suit(dst_c) == 2u);
    return (sred != dred && sr + 1u == dr) ? 1u : 0u;
}
static uint32_t sol_rank_kl(uint8_t c) { uint8_t r = card_rank(c); return r == 12u ? 1u : (uint32_t)(r + 2u); } /* A=1..K=13 */

static void sol_build_opts(ArcadeArena *aa) {
    uint8_t n = 0u;
    /* 1. Waste -> Foundation */
    if (aa->g.sol.n_waste) {
        uint8_t wc = aa->g.sol.waste[aa->g.sol.n_waste - 1u];
        uint8_t su = card_suit(wc);
        if (sol_rank_kl(wc) == aa->g.sol.found[su] + 1u && n < 32u) {
            aa->g.sol.opt_kind[n] = 1u; aa->g.sol.opt_a[n] = su; n++;
        }
    }
    /* 2. Tableau top -> Foundation */
    for (uint8_t t = 0u; t < 7u && n < 32u; ++t) {
        if (!aa->g.sol.tab_n[t]) continue;
        uint8_t tc = aa->g.sol.tab[t][aa->g.sol.tab_n[t] - 1u];
        uint8_t su = card_suit(tc);
        if (sol_rank_kl(tc) == aa->g.sol.found[su] + 1u) {
            aa->g.sol.opt_kind[n] = 3u; aa->g.sol.opt_a[n] = t; aa->g.sol.opt_b[n] = su; n++;
        }
    }
    /* 3. Waste -> Tableau */
    if (aa->g.sol.n_waste) {
        uint8_t wc = aa->g.sol.waste[aa->g.sol.n_waste - 1u];
        for (uint8_t t = 0u; t < 7u && n < 32u; ++t) {
            if (!aa->g.sol.tab_n[t]) {
                if (sol_rank_kl(wc) == 13u) { aa->g.sol.opt_kind[n] = 2u; aa->g.sol.opt_a[n] = t; n++; }
            } else {
                uint8_t top = aa->g.sol.tab[t][aa->g.sol.tab_n[t] - 1u];
                if (sol_rank_kl(wc) + 1u == sol_rank_kl(top) && sol_can_tab(wc, top)) {
                    aa->g.sol.opt_kind[n] = 2u; aa->g.sol.opt_a[n] = t; n++;
                }
            }
        }
    }
    /* 4. Tableau face-up run -> Tableau */
    for (uint8_t s = 0u; s < 7u && n < 32u; ++s) {
        if (!aa->g.sol.tab_n[s]) continue;
        uint8_t ui = aa->g.sol.tab_up[s];
        uint8_t card = aa->g.sol.tab[s][ui];
        for (uint8_t d = 0u; d < 7u && n < 32u; ++d) {
            if (d == s) continue;
            if (!aa->g.sol.tab_n[d]) {
                if (sol_rank_kl(card) == 13u && ui > 0u) {
                    aa->g.sol.opt_kind[n] = 4u; aa->g.sol.opt_a[n] = s; aa->g.sol.opt_b[n] = d; n++;
                }
            } else {
                uint8_t top = aa->g.sol.tab[d][aa->g.sol.tab_n[d] - 1u];
                if (sol_rank_kl(card) + 1u == sol_rank_kl(top) && sol_can_tab(card, top)) {
                    aa->g.sol.opt_kind[n] = 4u; aa->g.sol.opt_a[n] = s; aa->g.sol.opt_b[n] = d; n++;
                }
            }
        }
    }
    /* 5. Draw from stock / recycle */
    if (n < 32u && (aa->g.sol.n_stock || aa->g.sol.n_waste)) {
        aa->g.sol.opt_kind[n] = 0u; n++;
    }
    aa->g.sol.n_opts = n;
    aa->g.sol.sel = 0u;
    if (aa->g.sol.found[0] + aa->g.sol.found[1] + aa->g.sol.found[2] + aa->g.sol.found[3] == 52u) {
        aa->game_over = 1u; arc_hi_update(aa, 1000u - (aa->g.sol.moves > 900u ? 900u : aa->g.sol.moves));
    }
}

static void sol_init(ArcadeArena *aa) {
    uint8_t deck[52]; arc_shuffle_deck(aa, deck, 52u);
    prog_memzero(&aa->g.sol, sizeof(aa->g.sol));
    uint8_t dp = 0u;
    for (uint8_t t = 0u; t < 7u; ++t) {
        for (uint8_t k = 0u; k <= t; ++k) aa->g.sol.tab[t][k] = deck[dp++];
        aa->g.sol.tab_n[t] = (uint8_t)(t + 1u);
        aa->g.sol.tab_up[t] = t;
    }
    while (dp < 52u) aa->g.sol.stock[aa->g.sol.n_stock++] = deck[dp++];
    sol_build_opts(aa);
}

static void sol_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    if (aa->game_over) { if (fell & PIN_BIT_A) { aa->game_over = 0u; sol_init(aa); } return; }
    if (dial != 0 && aa->g.sol.n_opts) {
        int32_t s = ((int32_t)aa->g.sol.sel + dial) % (int32_t)aa->g.sol.n_opts;
        if (s < 0) s += (int32_t)aa->g.sol.n_opts; aa->g.sol.sel = (uint8_t)s;
    }
    if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK) && aa->g.sol.n_opts) {
        uint8_t k = aa->g.sol.opt_kind[aa->g.sol.sel];
        uint8_t a = aa->g.sol.opt_a[aa->g.sol.sel];
        uint8_t b = aa->g.sol.opt_b[aa->g.sol.sel];
        if (k == 0u) {
            if (aa->g.sol.n_stock) aa->g.sol.waste[aa->g.sol.n_waste++] = aa->g.sol.stock[--aa->g.sol.n_stock];
            else while (aa->g.sol.n_waste) aa->g.sol.stock[aa->g.sol.n_stock++] = aa->g.sol.waste[--aa->g.sol.n_waste];
        } else if (k == 1u) {
            aa->g.sol.found[a]++; aa->g.sol.n_waste--; arc_hi_update(aa, aa->score + 10u);
        } else if (k == 2u) {
            aa->g.sol.tab[a][aa->g.sol.tab_n[a]++] = aa->g.sol.waste[--aa->g.sol.n_waste];
        } else if (k == 3u) {
            aa->g.sol.found[b]++; aa->g.sol.tab_n[a]--;
            if (aa->g.sol.tab_n[a] && aa->g.sol.tab_up[a] >= aa->g.sol.tab_n[a]) aa->g.sol.tab_up[a] = (uint8_t)(aa->g.sol.tab_n[a] - 1u);
            arc_hi_update(aa, aa->score + 10u);
        } else if (k == 4u) {
            uint8_t ui = aa->g.sol.tab_up[a];
            while (ui < aa->g.sol.tab_n[a] && aa->g.sol.tab_n[b] < 20u) {
                aa->g.sol.tab[b][aa->g.sol.tab_n[b]++] = aa->g.sol.tab[a][ui++];
            }
            aa->g.sol.tab_n[a] = aa->g.sol.tab_up[a];
            if (aa->g.sol.tab_n[a] && aa->g.sol.tab_up[a] >= aa->g.sol.tab_n[a]) aa->g.sol.tab_up[a] = (uint8_t)(aa->g.sol.tab_n[a] - 1u);
            arc_hi_update(aa, aa->score + 5u);
        }
        aa->g.sol.moves++;
        sol_build_opts(aa);
    }
}

static void sol_draw(const ArcadeArena *aa, uint16_t *fb) {
    static const char RANKS[13] = {'2','3','4','5','6','7','8','9','T','J','Q','K','A'};
    prog_fill_screen(fb, 0x0240u);
    /* Stock + Waste */
    eco_fb_rectfill(fb, 4, 4, 21, 29, aa->g.sol.n_stock ? 0x194Bu : P_COL_PANEL);
    eco_fb_rect(fb, 4, 4, 21, 29, P_COL_CYAN);
    if (aa->g.sol.n_waste) arc_draw_card(fb, 25, 4, aa->g.sol.waste[aa->g.sol.n_waste - 1u], 1u, 0u);
    /* 4 Foundations */
    for (int s = 0; s < 4; ++s) {
        int32_t x = 50 + s * 19;
        eco_fb_rectfill(fb, x, 4, x + 16, 29, P_COL_PANEL);
        eco_fb_rect(fb, x, 4, x + 16, 29, aa->g.sol.found[s] ? P_COL_GREEN : P_COL_BORDER);
        if (aa->g.sol.found[s]) {
            char ch = aa->g.sol.found[s] == 1u ? 'A' : (aa->g.sol.found[s] == 13u ? 'K' : ('0' + aa->g.sol.found[s] % 10u));
            prog_char5x7(fb, x + 6, 13, ch, P_COL_GOLD, 0u, 0u);
        }
    }
    /* 7 Tableau columns */
    for (int t = 0; t < 7; ++t) {
        int32_t x = 3 + t * 18;
        for (uint8_t k = 0u; k < aa->g.sol.tab_n[t] && k < 10u; ++k) {
            int32_t y = 35 + k * 7;
            if (k < aa->g.sol.tab_up[t]) {
                eco_fb_rectfill(fb, x, y, x + 15, y + 8, 0x194Bu);
                eco_fb_rect(fb, x, y, x + 15, y + 8, P_COL_BORDER);
            } else {
                uint8_t cd = aa->g.sol.tab[t][k];
                uint16_t ink = (card_suit(cd) == 1u || card_suit(cd) == 2u) ? P_COL_RED : P_COL_BLACK;
                eco_fb_rectfill(fb, x, y, x + 15, y + 10, P_COL_WHITE);
                prog_char5x7(fb, x + 4, y + 1, RANKS[card_rank(cd)], ink, 0u, 0u);
            }
        }
    }
    if (aa->g.sol.n_opts) {
        static const char KNM[5][8] = { "DRAW", "W->FND", "W->TAB", "T->FND", "T->TAB" };
        prog_text5x7(fb, 4, 106, P_COL_GOLD, 0u, 0u, KNM[aa->g.sol.opt_kind[aa->g.sol.sel] % 5u]);
    }
    prog_draw_footer(fb, "DL:OPT A:MOVE C:MENU");
}

/* ================ 10: WAR / HI-LO ================ */
static void hl_init(ArcadeArena *aa) {
    prog_memzero(&aa->g.hl, sizeof(aa->g.hl));
    arc_shuffle_deck(aa, aa->g.hl.deck, 52u);
    aa->g.hl.cur = aa->g.hl.deck[0]; aa->g.hl.dp = 1u; aa->g.hl.bank = 200u;
}

static void hl_update(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    (void)dial;
    int guess = (fell & PIN_BIT_A) ? 1 : ((fell & PIN_BIT_B) ? -1 : 0);
    if (!guess) return;
    if (aa->g.hl.dp >= 52u) { arc_shuffle_deck(aa, aa->g.hl.deck, 52u); aa->g.hl.dp = 0u; }
    aa->g.hl.prev = aa->g.hl.cur;
    aa->g.hl.cur = aa->g.hl.deck[aa->g.hl.dp++];
    int r0 = (int)card_rank(aa->g.hl.prev), r1 = (int)card_rank(aa->g.hl.cur);
    if ((guess > 0 && r1 >= r0) || (guess < 0 && r1 <= r0)) {
        aa->g.hl.streak++; aa->g.hl.bank = (uint16_t)(aa->g.hl.bank + 20u * aa->g.hl.streak); aa->g.hl.res = 1u;
        arc_hi_update(aa, aa->g.hl.streak);
    } else {
        aa->g.hl.streak = 0u; aa->g.hl.bank = aa->g.hl.bank > 20u ? (uint16_t)(aa->g.hl.bank - 20u) : 100u; aa->g.hl.res = 0u;
    }
}

static void hl_draw(const ArcadeArena *aa, uint16_t *fb) {
    prog_fill_screen(fb, 0x0240u);
    char buf[20]; prog_fmt_u32(buf, aa->g.hl.bank);
    prog_text5x7(fb, 4, 4, P_COL_GOLD, 0u, 0u, "HI-LO $"); prog_text5x7(fb, 48, 4, P_COL_GOLD, 0u, 0u, buf);
    prog_text5x7(fb, 84, 4, P_COL_CYAN, 0u, 0u, "STRK:"); prog_fmt_u32(buf, aa->g.hl.streak); prog_text5x7(fb, 114, 4, P_COL_WHITE, 0u, 0u, buf);
    arc_draw_card(fb, 32, 34, aa->g.hl.prev, aa->g.hl.dp > 1u, 0u);
    arc_draw_card(fb, 76, 34, aa->g.hl.cur, 1u, 1u);
    prog_text5x7_center(fb, 78, aa->g.hl.res ? P_COL_GREEN : P_COL_RED, aa->g.hl.dp == 1u ? "NEXT CARD?" : (aa->g.hl.res ? "STREAK!" : "MISSED"));
    prog_draw_footer(fb, "A:HIGHER B:LOWER");
}

#endif /* ECO_ARCADE_CARDS_H */