/*
 * PARACADE Core — Shared Arena, 24-Game Registry, PRNG & Mini Playing-Card Renderer
 *
 * 24 Complete Classic Offline Games (State 0xC18, APP_F_ARCADE):
 *   Board  (5): 0 Chess, 1 Checkers, 2 Reversi, 3 Connect 4, 4 Tic-Tac-Toe
 *   Cards  (6): 5 Blackjack, 6 Texas Hold'em, 7 Video Poker, 8 Slots, 9 Solitaire, 10 Hi-Lo
 *   Arcade (7): 11 Snake, 12 Tetris, 13 Breakout, 14 Pong, 15 Flappy Tama, 16 Space Shooter, 17 Asteroids
 *   Puzzle (6): 18 2048, 19 Minesweeper, 20 Sudoku, 21 15-Puzzle, 22 Simon, 23 Word Guess
 */
#ifndef ECO_ARCADE_CORE_H
#define ECO_ARCADE_CORE_H

#include <stdint.h>

#define ARCADE_COUNT 36u

enum {
    G_CHESS = 0, G_CHECKERS, G_REVERSI, G_CONNECT4, G_TICTACTOE,
    G_BLACKJACK, G_HOLDEM, G_VIDPOKER, G_SLOTS, G_SOLITAIRE, G_HILO,
    G_SNAKE, G_TETRIS, G_BREAKOUT, G_PONG, G_FLAPPY, G_SHOOTER, G_ASTEROIDS,
    G_2048, G_MINES, G_SUDOKU, G_FIFTEEN, G_SIMON, G_WORDLE,
    G_PACTAMA, G_FROGGER, G_LUNAR, G_MISSILE, G_BATTLESHIP, G_MINIGOLF,
    G_NONOGRAM, G_SOKOBAN, G_MASTERMIND, G_YAHTZEE, G_MAHJONG, G_PARAROGUE
};

static const char ARC_NAMES[ARCADE_COUNT][11] = {
    "CHESS", "CHECKERS", "REVERSI", "CONNECT 4", "TICTACTOE",
    "BLACKJACK", "HOLD'EM", "VID POKER", "SLOTS", "SOLITAIRE", "HI-LO",
    "SNAKE", "TETRIS", "BREAKOUT", "PONG", "FLAPPY", "SHOOTER", "ASTEROIDS",
    "2048", "MINESWEEP", "SUDOKU", "15-PUZZLE", "SIMON", "WORDLE",
    "PAC-TAMA", "FROGGER", "LUNAR", "MISSILE", "BATTLESHIP", "MINI-GOLF",
    "NONOGRAM", "SOKOBAN", "MASTERMND", "YAHTZEE", "MAHJONG", "PARAROGUE"
};

static const char ARC_CATS[ARCADE_COUNT][7] = {
    "BOARD", "BOARD", "BOARD", "BOARD", "BOARD",
    "CARDS", "CARDS", "CARDS", "CARDS", "CARDS", "CARDS",
    "ARCADE", "ARCADE", "ARCADE", "ARCADE", "ARCADE", "ARCADE", "ARCADE",
    "PUZZLE", "PUZZLE", "PUZZLE", "PUZZLE", "PUZZLE", "PUZZLE",
    "RETRO", "RETRO", "RETRO", "RETRO", "STRAT", "SPORT",
    "LOGIC", "LOGIC", "LOGIC", "DICE", "TILE", "ROGUE"
};

typedef struct {
    uint32_t hi_scores[ARCADE_COUNT]; /* 96 B */
    uint32_t rng;
    uint32_t score;
    uint32_t ticks;
    uint16_t flags;
    uint8_t  game_id;
    uint8_t  in_game;
    uint8_t  menu_sel;
    uint8_t  game_over;
    uint8_t  msg_code;
    uint8_t  pad0;

    union {
        /* 0: Chess */
        struct {
            uint8_t  b[64];
            uint8_t  castle;     /* bit0=WK,1=WQ,2=BK,3=BQ */
            uint8_t  ep;         /* 0xFF none, else square */
            uint8_t  turn;       /* 0=White, 1=Black */
            uint8_t  phase;      /* 0=pick src, 1=pick dst */
            uint8_t  sel_idx;
            uint8_t  cur_src;
            uint8_t  n_opts;
            uint8_t  opts[32];   /* movable srcs or legal dsts */
            uint8_t  last_from;
            uint8_t  last_to;
        } chess;
        /* 1: Checkers */
        struct {
            uint8_t  b[64];      /* 0=empty, 1=W, 2=WK, 3=B, 4=BK */
            uint8_t  turn;
            uint8_t  sel;
            uint8_t  n_moves;
            uint8_t  must_from;
            uint8_t  mf[28];
            uint8_t  mt[28];
        } chk;
        /* 2: Reversi */
        struct {
            uint8_t  b[64];      /* 0=empty, 1=W(player), 2=B(AI) */
            uint8_t  turn;
            uint8_t  sel;
            uint8_t  n_moves;
            uint8_t  moves[32];
            uint8_t  wc;
            uint8_t  bc;
        } rev;
        /* 3: Connect 4 */
        struct {
            uint8_t  b[42];      /* 6 rows x 7 cols */
            uint8_t  col;
            uint8_t  turn;
            uint8_t  win_sq[4];
        } c4;
        /* 4: Tic-Tac-Toe */
        struct {
            uint8_t  b[9];       /* 0=empty, 1=X, 2=O */
            uint8_t  cur;
            uint8_t  turn;
        } ttt;
        /* 5: Blackjack */
        struct {
            uint8_t  deck[52];
            uint8_t  dp;
            uint8_t  ph[10];
            uint8_t  pn;
            uint8_t  dh[10];
            uint8_t  dn;
            uint8_t  state;      /* 0=BET, 1=PLAY, 2=RESULT */
            uint16_t bank;
            uint16_t bet;
            uint8_t  res;
        } bj;
        /* 6: Texas Hold'em */
        struct {
            uint8_t  deck[52];
            uint8_t  dp;
            uint8_t  p[2];
            uint8_t  ai[2];
            uint8_t  board[5];
            uint8_t  stage;      /* 0=pre,1=flop,2=turn,3=river,4=show */
            uint8_t  sel;        /* 0=FOLD,1=CALL,2=RAISE */
            uint16_t bank;
            uint16_t ai_bank;
            uint16_t pot;
            uint8_t  p_rank;
            uint8_t  ai_rank;
        } he;
        /* 7: Video Poker */
        struct {
            uint8_t  deck[52];
            uint8_t  hand[5];
            uint8_t  hold;       /* bitmask */
            uint8_t  cur;
            uint8_t  state;      /* 0=HOLD, 1=DONE */
            uint8_t  rank;
            uint16_t bank;
        } vp;
        /* 8: Slots */
        struct {
            uint8_t  reel[3];
            uint8_t  spin[3];
            uint8_t  spinning;
            uint16_t bank;
            uint16_t bet;
            uint16_t last_win;
        } sl;
        /* 9: Solitaire Klondike */
        struct {
            uint8_t  stock[24];
            uint8_t  n_stock;
            uint8_t  waste[24];
            uint8_t  n_waste;
            uint8_t  found[4];   /* top rank 0=empty..13=K */
            uint8_t  tab[7][20];
            uint8_t  tab_n[7];
            uint8_t  tab_up[7];  /* index of first face-up card */
            uint8_t  sel;
            uint8_t  n_opts;
            uint8_t  opt_kind[32]; /* 0=draw,1=w->f,2=w->t,3=t->f,4=t->t */
            uint8_t  opt_a[32];
            uint8_t  opt_b[32];
            uint16_t moves;
        } sol;
        /* 10: War / Hi-Lo */
        struct {
            uint8_t  deck[52];
            uint8_t  dp;
            uint8_t  cur;
            uint8_t  prev;
            uint8_t  streak;
            uint16_t bank;
            uint8_t  res;
        } hl;
        /* 11: Snake */
        struct {
            uint8_t  sx[128];
            uint8_t  sy[128];
            uint8_t  len;
            uint8_t  dir;
            uint8_t  fx;
            uint8_t  fy;
            uint8_t  acc;
        } sn;
        /* 12: Tetris */
        struct {
            uint8_t  b[200];     /* 20 rows x 10 cols */
            uint8_t  cur;
            uint8_t  next;
            uint8_t  hold;       /* 0xFF none */
            uint8_t  hold_used;
            uint8_t  rot;
            int8_t   px;
            int8_t   py;
            uint8_t  acc;
            uint16_t lines;
            uint8_t  lvl;
            uint8_t  bag[7];
            uint8_t  bag_i;
        } tet;
        /* 13: Breakout */
        struct {
            uint8_t  bricks[40]; /* 5 rows x 8 cols */
            int16_t  bx, by, vx, vy;
            int16_t  pad_x;
            uint8_t  lives;
            uint8_t  level;
        } brk;
        /* 14: Pong */
        struct {
            int16_t  bx, by, vx, vy;
            int16_t  py, ay;
            uint8_t  ps, as;
        } png;
        /* 15: Flappy Tama */
        struct {
            int16_t  y, vy;
            int16_t  px[3];
            uint8_t  pg[3];
            uint8_t  passed;
        } flp;
        /* 16: Space Shooter */
        struct {
            int16_t  px;
            uint8_t  bx[8], by[8], ba[8];
            uint8_t  ex[12], ey[12], ea[12];
            uint8_t  lives, wave, cd;
        } sht;
        /* 17: Asteroids Mini */
        struct {
            int16_t  sx, sy, vx, vy;
            uint8_t  ang;        /* 0..15 */
            uint8_t  bx[6], by[6], ba[6], bt[6];
            int8_t   bvx[6], bvy[6];
            int16_t  rx[10], ry[10];
            int8_t   rvx[10], rvy[10];
            uint8_t  rsz[10];    /* 0=dead,1=small,2=big */
            uint8_t  lives, cd;
        } ast;
        /* 18: 2048 */
        struct {
            uint16_t g[16];
            uint16_t prev[16];
            uint32_t prev_score;
            uint8_t  dir;
            uint8_t  can_undo;
        } t48;
        /* 19: Minesweeper */
        struct {
            uint8_t  mine[64];
            uint8_t  vis[64];    /* 0=hidden,1=open,2=flag */
            uint8_t  cur;
            uint8_t  first;
            uint8_t  flags;
        } mn;
        /* 20: Sudoku */
        struct {
            uint8_t  g[81];
            uint8_t  fixed[81];
            uint8_t  cur;
            uint8_t  digit;
            uint8_t  puz;
        } sud;
        /* 21: 15-Puzzle */
        struct {
            uint8_t  g[16];
            uint8_t  sel;
            uint16_t moves;
        } f15;
        /* 22: Simon */
        struct {
            uint8_t  seq[24];
            uint8_t  len;
            uint8_t  pos;
            uint8_t  state;      /* 0=SHOW, 1=INPUT, 2=GAP */
            uint8_t  timer;
            uint8_t  cur_btn;
            uint8_t  lit;
        } sim;
        /* 23: Wordle / Word Guess */
        struct {
            uint8_t  secret;
            uint8_t  row;
            uint8_t  col;
            uint8_t  letter;
            char     guesses[6][6];
            uint8_t  marks[6][5]; /* 0=none,1=miss,2=yellow,3=green */
        } wrd;
        /* 24: Pac-Tama */
        struct {
            uint8_t  map[143]; /* 13 x 11 */
            int8_t   px, py, dir;
            int8_t   gx[3], gy[3];
            uint8_t  pellets, fright, lives, acc;
        } pac;
        /* 25: Frogger */
        struct {
            int8_t   fx, fy;
            int8_t   lane_x[5];
            uint8_t  home, lives, acc;
        } frg;
        /* 26: Lunar Lander */
        struct {
            int16_t  x, y, vx, vy;
            int8_t   ang;
            uint8_t  fuel, landed;
        } lun;
        /* 27: Missile Command */
        struct {
            uint8_t  aim_x, aim_y;
            int16_t  mx[5], my[5], mvx[5], mvy[5];
            uint8_t  ma[5];
            uint8_t  bx[4], by[4], br[4], ba[4];
            uint8_t  cities, ammo;
        } mis;
        /* 28: Battleship */
        struct {
            uint8_t  ai_ship[64], shot[64];
            uint8_t  cur, hits, misses, total_ship;
        } bs;
        /* 29: Mini-Golf */
        struct {
            int16_t  bx, by, vx, vy;
            uint8_t  hx, hy, ang, strokes, moving, hole;
        } glf;
        /* 30: Nonogram 5x5 */
        struct {
            uint8_t  grid[25], puz, cur;
        } nono;
        /* 31: Sokoban */
        struct {
            uint8_t  map[64], lvl, px, py, dir, moves;
        } sok;
        /* 32: Mastermind */
        struct {
            uint8_t  secret[4], guess[8][4], exact[8], near[8];
            uint8_t  row, col;
        } mm;
        /* 33: Yahtzee */
        struct {
            uint8_t  dice[5], hold, rolls, turn, cur;
            uint16_t total;
        } yz;
        /* 34: Mahjong Solitaire (compact pairs) */
        struct {
            uint8_t  tiles[24]; /* 0=cleared, 1..8=symbol */
            uint8_t  sel, pick, n_pairs;
        } mj;
        /* 35: PARAROGUE Dungeon Crawler */
        struct {
            uint8_t  map[144];  /* 12 x 12: 0=wall,1=floor,2=stairs,3=potion,4=sword,5=gold */
            uint8_t  seen[144];
            uint8_t  px, py, dir, hp, max_hp, atk, depth, potions, lvl;
            uint8_t  ex[5], ey[5], ehp[5], ea[5];
        } rog;
    } g;
} ArcadeArena;

_Static_assert(sizeof(ArcadeArena) <= PROG_ARENA_MAX, "ArcadeArena must fit inside 16 KiB arena");

static uint32_t arc_rng(ArcadeArena *aa) {
    uint32_t x = aa->rng ? aa->rng : 0xA5A51234u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    aa->rng = x;
    return x;
}

static inline uint32_t arc_rand_n(ArcadeArena *aa, uint32_t n) {
    return n ? (arc_rng(aa) % n) : 0u;
}

static void arc_hi_update(ArcadeArena *aa, uint32_t s) {
    aa->score = s;
    if (aa->game_id < ARCADE_COUNT && s > aa->hi_scores[aa->game_id]) {
        aa->hi_scores[aa->game_id] = s;
    }
}

static void arc_shuffle_deck(ArcadeArena *aa, uint8_t *deck, uint32_t n) {
    for (uint32_t i = 0u; i < n; ++i) deck[i] = (uint8_t)i;
    for (uint32_t i = n - 1u; i > 0u; --i) {
        uint32_t j = arc_rand_n(aa, i + 1u);
        uint8_t t = deck[i]; deck[i] = deck[j]; deck[j] = t;
    }
}

static inline uint8_t card_rank(uint8_t c) { return (uint8_t)(c % 13u); } /* 0=2..8=T,9=J,10=Q,11=K,12=A */
static inline uint8_t card_suit(uint8_t c) { return (uint8_t)(c / 13u); } /* 0=S,1=H,2=D,3=C */

static void arc_draw_card(uint16_t *fb, int32_t x, int32_t y, uint8_t card, uint32_t face_up, uint32_t sel) {
    static const char RANKS[13] = { '2','3','4','5','6','7','8','9','T','J','Q','K','A' };
    static const char SUITS[4]  = { 'S','H','D','C' };
    uint16_t border = sel ? P_COL_GOLD : P_COL_BORDER;
    if (!face_up) {
        eco_fb_rectfill(fb, x, y, x + 17, y + 25, 0x194Bu);
        eco_fb_rect(fb, x, y, x + 17, y + 25, border);
        eco_fb_rect(fb, x + 3, y + 3, x + 14, y + 22, P_COL_CYAN);
        return;
    }
    uint8_t r = card_rank(card);
    uint8_t s = card_suit(card);
    uint16_t ink = (s == 1u || s == 2u) ? P_COL_RED : P_COL_BLACK;
    eco_fb_rectfill(fb, x, y, x + 17, y + 25, P_COL_WHITE);
    eco_fb_rect(fb, x, y, x + 17, y + 25, border);
    prog_char5x7(fb, x + 2, y + 2, RANKS[r], ink, 0u, 0u);
    prog_char5x7(fb, x + 10, y + 16, SUITS[s], ink, 0u, 0u);
    /* Crisp tiny suit pip */
    if (s == 1u) { /* heart */
        eco_fb_rectfill(fb, x + 4, y + 12, x + 5, y + 13, ink);
        eco_fb_rectfill(fb, x + 7, y + 12, x + 8, y + 13, ink);
        eco_fb_rectfill(fb, x + 5, y + 14, x + 7, y + 15, ink);
    } else if (s == 2u) { /* diamond */
        eco_fb_px(fb, x + 6, y + 11, ink);
        eco_fb_rectfill(fb, x + 5, y + 12, x + 7, y + 14, ink);
        eco_fb_px(fb, x + 6, y + 15, ink);
    } else if (s == 0u) { /* spade */
        eco_fb_px(fb, x + 6, y + 11, ink);
        eco_fb_rectfill(fb, x + 4, y + 12, x + 8, y + 14, ink);
        eco_fb_px(fb, x + 6, y + 15, ink);
    } else { /* club */
        eco_fb_rectfill(fb, x + 5, y + 11, x + 7, y + 12, ink);
        eco_fb_rectfill(fb, x + 4, y + 13, x + 8, y + 14, ink);
        eco_fb_px(fb, x + 6, y + 15, ink);
    }
}

#endif /* ECO_ARCADE_CORE_H */