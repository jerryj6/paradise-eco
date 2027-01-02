/*
 * PARACADE — Full-Fledged 24-Game Offline Classic Arcade System (State 0xC18)
 *
 * Includes:
 *   Board  (5): Chess, Checkers, Reversi, Connect 4, Tic-Tac-Toe
 *   Cards  (6): Blackjack, Texas Hold'em, Video Poker, Slots, Solitaire, Hi-Lo
 *   Arcade (7): Snake, Tetris, Breakout, Pong, Flappy Tama, Space Shooter, Asteroids
 *   Puzzle (6): 2048, Minesweeper, Sudoku, 15-Puzzle, Simon, Wordle
 *
 * Controls:
 *   - Carousel : Dial scrolls all 24 games | A/Click launches | C exits to PROGRAMS
 *   - In-game  : C returns cleanly to carousel (saves session high score in arena)
 */
#ifndef ECO_ARCADE_H
#define ECO_ARCADE_H

#include "eco_arcade_core.h"
#include "eco_arcade_board.h"
#include "eco_arcade_cards.h"
#include "eco_arcade_action.h"
#include "eco_arcade_puzzle.h"
#include "eco_arcade_more.h"

__attribute__((noinline))
static void arcade_launch_game(ArcadeArena *aa, uint8_t gid) {
    if (gid >= ARCADE_COUNT) gid = 0u;
    aa->game_id = gid;
    aa->in_game = 1u;
    aa->game_over = 0u;
    aa->score = 0u;
    aa->ticks = 0u;
    aa->msg_code = 0u;
    switch (gid) {
        case G_CHESS:     chess_init(aa); break;
        case G_CHECKERS:  chk_init(aa);   break;
        case G_REVERSI:   rev_init(aa);   break;
        case G_CONNECT4:  c4_init(aa);    break;
        case G_TICTACTOE: ttt_init(aa);   break;
        case G_BLACKJACK: bj_init(aa);    break;
        case G_HOLDEM:    he_init(aa);    break;
        case G_VIDPOKER:  vp_init(aa);    break;
        case G_SLOTS:     sl_init(aa);    break;
        case G_SOLITAIRE: sol_init(aa);   break;
        case G_HILO:      hl_init(aa);    break;
        case G_SNAKE:     sn_init(aa);    break;
        case G_TETRIS:    tet_init(aa);   break;
        case G_BREAKOUT:  brk_init(aa);   break;
        case G_PONG:      png_init(aa);   break;
        case G_FLAPPY:    flp_init(aa);   break;
        case G_SHOOTER:   sht_init(aa);   break;
        case G_ASTEROIDS: ast_init(aa);   break;
        case G_2048:      t48_init(aa);   break;
        case G_MINES:     mn_init(aa);    break;
        case G_SUDOKU:    sud_init(aa);   break;
        case G_FIFTEEN:   f15_init(aa);   break;
        case G_SIMON:     sim_init(aa);   break;
        case G_WORDLE:    wrd_init(aa);   break;
        case G_PACTAMA:   pac_init(aa);   break;
        case G_FROGGER:   frg_init(aa);   break;
        case G_LUNAR:     lun_init(aa);   break;
        case G_MISSILE:   mis_init(aa);   break;
        case G_BATTLESHIP:bs_init(aa);    break;
        case G_MINIGOLF:  glf_init(aa);   break;
        case G_NONOGRAM:  nono_init(aa);  break;
        case G_SOKOBAN:   sok_init(aa);   break;
        case G_MASTERMIND:mm_init(aa);    break;
        case G_YAHTZEE:   yz_init(aa);    break;
        case G_MAHJONG:   mj_init(aa);    break;
        default:          rog_init(aa);   break;
    }
}

__attribute__((noinline))
static void arcade_update_game(ArcadeArena *aa, int32_t dial, uint32_t fell) {
    aa->ticks++;
    switch (aa->game_id) {
        case G_CHESS:     chess_update(aa, dial, fell); break;
        case G_CHECKERS:  chk_update(aa, dial, fell);   break;
        case G_REVERSI:   rev_update(aa, dial, fell);   break;
        case G_CONNECT4:  c4_update(aa, dial, fell);    break;
        case G_TICTACTOE: ttt_update(aa, dial, fell);   break;
        case G_BLACKJACK: bj_update(aa, dial, fell);    break;
        case G_HOLDEM:    he_update(aa, dial, fell);    break;
        case G_VIDPOKER:  vp_update(aa, dial, fell);    break;
        case G_SLOTS:     sl_update(aa, dial, fell);    break;
        case G_SOLITAIRE: sol_update(aa, dial, fell);   break;
        case G_HILO:      hl_update(aa, dial, fell);    break;
        case G_SNAKE:     sn_update(aa, dial, fell);    break;
        case G_TETRIS:    tet_update(aa, dial, fell);   break;
        case G_BREAKOUT:  brk_update(aa, dial, fell);   break;
        case G_PONG:      png_update(aa, dial, fell);   break;
        case G_FLAPPY:    flp_update(aa, dial, fell);   break;
        case G_SHOOTER:   sht_update(aa, dial, fell);   break;
        case G_ASTEROIDS: ast_update(aa, dial, fell);   break;
        case G_2048:      t48_update(aa, dial, fell);   break;
        case G_MINES:     mn_update(aa, dial, fell);    break;
        case G_SUDOKU:    sud_update(aa, dial, fell);   break;
        case G_FIFTEEN:   f15_update(aa, dial, fell);   break;
        case G_SIMON:     sim_update(aa, dial, fell);   break;
        case G_WORDLE:    wrd_update(aa, dial, fell);   break;
        case G_PACTAMA:   pac_update(aa, dial, fell);   break;
        case G_FROGGER:   frg_update(aa, dial, fell);   break;
        case G_LUNAR:     lun_update(aa, dial, fell);   break;
        case G_MISSILE:   mis_update(aa, dial, fell);   break;
        case G_BATTLESHIP:bs_update(aa, dial, fell);    break;
        case G_MINIGOLF:  glf_update(aa, dial, fell);   break;
        case G_NONOGRAM:  nono_update(aa, dial, fell);  break;
        case G_SOKOBAN:   sok_update(aa, dial, fell);   break;
        case G_MASTERMIND:mm_update(aa, dial, fell);    break;
        case G_YAHTZEE:   yz_update(aa, dial, fell);    break;
        case G_MAHJONG:   mj_update(aa, dial, fell);    break;
        default:          rog_update(aa, dial, fell);   break;
    }
}

__attribute__((noinline))
static void arcade_draw_game(const ArcadeArena *aa, uint16_t *fb) {
    switch (aa->game_id) {
        case G_CHESS:     chess_draw(aa, fb); break;
        case G_CHECKERS:  chk_draw(aa, fb);   break;
        case G_REVERSI:   rev_draw(aa, fb);   break;
        case G_CONNECT4:  c4_draw(aa, fb);    break;
        case G_TICTACTOE: ttt_draw(aa, fb);   break;
        case G_BLACKJACK: bj_draw(aa, fb);    break;
        case G_HOLDEM:    he_draw(aa, fb);    break;
        case G_VIDPOKER:  vp_draw(aa, fb);    break;
        case G_SLOTS:     sl_draw(aa, fb);    break;
        case G_SOLITAIRE: sol_draw(aa, fb);   break;
        case G_HILO:      hl_draw(aa, fb);    break;
        case G_SNAKE:     sn_draw(aa, fb);    break;
        case G_TETRIS:    tet_draw(aa, fb);   break;
        case G_BREAKOUT:  brk_draw(aa, fb);   break;
        case G_PONG:      png_draw(aa, fb);   break;
        case G_FLAPPY:    flp_draw(aa, fb);   break;
        case G_SHOOTER:   sht_draw(aa, fb);   break;
        case G_ASTEROIDS: ast_draw(aa, fb);   break;
        case G_2048:      t48_draw(aa, fb);   break;
        case G_MINES:     mn_draw(aa, fb);    break;
        case G_SUDOKU:    sud_draw(aa, fb);   break;
        case G_FIFTEEN:   f15_draw(aa, fb);   break;
        case G_SIMON:     sim_draw(aa, fb);   break;
        case G_WORDLE:    wrd_draw(aa, fb);   break;
        case G_PACTAMA:   pac_draw(aa, fb);   break;
        case G_FROGGER:   frg_draw(aa, fb);   break;
        case G_LUNAR:     lun_draw(aa, fb);   break;
        case G_MISSILE:   mis_draw(aa, fb);   break;
        case G_BATTLESHIP:bs_draw(aa, fb);    break;
        case G_MINIGOLF:  glf_draw(aa, fb);   break;
        case G_NONOGRAM:  nono_draw(aa, fb);  break;
        case G_SOKOBAN:   sok_draw(aa, fb);   break;
        case G_MASTERMIND:mm_draw(aa, fb);    break;
        case G_YAHTZEE:   yz_draw(aa, fb);    break;
        case G_MAHJONG:   mj_draw(aa, fb);    break;
        default:          rog_draw(aa, fb);   break;
    }
}

#define ARCADE_SAVE_SECTOR 0x00D22000u
#define PAC1_MAGIC         0x31434150u /* "PAC1" flash high-score table */

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint16_t count;
    uint16_t crc16;
    uint32_t hi_scores[ARCADE_COUNT];
} ArcadeSaveRec;

static void arcade_scores_load(const EcoConfig *c, ArcadeArena *aa) {
    if (c->arcade_save_addr != ARCADE_SAVE_SECTOR || !c->fn_flash_read) return;
    ArcadeSaveRec sr;
    uint32_t mask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(mask) :: "memory");
    uint32_t rc = ((flash_read_fn)c->fn_flash_read)(3u, c->arcade_save_addr, sizeof(sr), &sr, 1u);
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
    if (rc || sr.magic != PAC1_MAGIC || sr.count != ARCADE_COUNT) return;
    if (sr.crc16 != eco_crc16_ccitt((const uint8_t *)sr.hi_scores, sizeof(sr.hi_scores))) return;
    prog_memcpy(aa->hi_scores, sr.hi_scores, sizeof(aa->hi_scores));
}

static void arcade_scores_save(const EcoConfig *c, const ArcadeArena *aa) {
    if (c->arcade_save_addr != ARCADE_SAVE_SECTOR || !c->fn_flash_read || !c->fn_flash_erase || !c->fn_flash_write) return;
    ArcadeSaveRec sr;
    sr.magic = PAC1_MAGIC;
    sr.count = ARCADE_COUNT;
    prog_memcpy(sr.hi_scores, aa->hi_scores, sizeof(sr.hi_scores));
    sr.crc16 = eco_crc16_ccitt((const uint8_t *)sr.hi_scores, sizeof(sr.hi_scores));
    uint32_t fa = c->arcade_save_addr;
    uint32_t mask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(mask) :: "memory");
    uint32_t rc = ((flash_erase_fn)c->fn_flash_erase)(0u, fa, 1u);
    if (!rc) ((flash_write_fn)c->fn_flash_write)(1u, fa, sizeof(sr), &sr, 1u);
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
}

static uint32_t arcade_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(ArcadeArena));
    if (!mem) return 0u;
    ArcadeArena *aa = (ArcadeArena *)(uintptr_t)mem;
    uint32_t seed = focus_read_epoch(c);
    aa->rng = seed ? (seed ^ 0x9E3779B9u) : 0xCAFEBABEu;
    arcade_scores_load(c, aa);
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void arcade_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    ArcadeArena *aa = (ArcadeArena *)(uintptr_t)ps->arena_ptr;
    if (aa) arcade_scores_save(c, aa);
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void arcade_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    ArcadeArena *aa = (ArcadeArena *)(uintptr_t)ps->arena_ptr;
    if (!aa) { arcade_app_exit(c, obj); return; }

    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);

    if (!aa->in_game) {
        if (fell & PIN_BIT_C) { arcade_app_exit(c, obj); return; }
        if (dial != 0) {
            int32_t ns = ((int32_t)aa->menu_sel + dial) % (int32_t)ARCADE_COUNT;
            if (ns < 0) ns += (int32_t)ARCADE_COUNT;
            aa->menu_sel = (uint8_t)ns;
            prog_sfx(c, 0u);
        }
        if (fell & (PIN_BIT_A | PIN_BIT_DIAL_CLICK)) {
            arcade_launch_game(aa, aa->menu_sel);
            prog_sfx(c, 0u);
        }
    } else {
        if (fell & PIN_BIT_C) {
            aa->in_game = 0u;
            prog_sfx(c, 1u);
            return;
        }
        arcade_update_game(aa, dial, fell);
    }
    ps->frame_cnt++;
}

static void arcade_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    ArcadeArena *aa = (ArcadeArena *)(uintptr_t)ps->arena_ptr;
    if (!aa) { prog_fill_screen(fb, P_COL_BG); prog_draw_header(fb, "PARACADE", "ERR", P_COL_RED); return; }

    if (aa->in_game) {
        arcade_draw_game(aa, fb);
        return;
    }

    /* Retro Arcade Cabinet Marquee Carousel with live pixel-art category badges */
    prog_fill_screen(fb, 0x1004u);
    eco_fb_rectfill(fb, 0, 0, 127, 15, 0x4808u);
    for (int i = 0; i < 16; ++i) eco_fb_px(fb, 4 + i * 8, (i & 1) ? 1 : 14, ((i + (ps->frame_cnt >> 1)) & 1u) ? P_COL_GOLD : P_COL_PINK);
    char badge[12];
    prog_fmt_u32(badge, (uint32_t)aa->menu_sel + 1u); prog_fmt_str_cat(badge, sizeof(badge), "/36");
    prog_text5x7(fb, 5, 4, P_COL_GOLD, 0u, 0u, "PARACADE");
    prog_text5x7(fb, 94, 4, P_COL_CYAN, 0u, 0u, badge);

    uint8_t top = aa->menu_sel >= 5u ? (uint8_t)(aa->menu_sel - 4u) : 0u;
    if (top > ARCADE_COUNT - 5u) top = ARCADE_COUNT - 5u;

    for (uint8_t row = 0u; row < 5u; ++row) {
        uint8_t idx = (uint8_t)(top + row);
        int32_t y = 18 + (int32_t)row * 19;
        uint32_t sel = (idx == aa->menu_sel);
        uint16_t cat_col = (idx < 5u) ? 0xD5B2u : (idx < 11u ? P_COL_GOLD : (idx < 18u ? P_COL_PINK : P_COL_GREEN));
        eco_fb_rectfill(fb, 4, y, 123, y + 17, sel ? 0x2849u : 0x1825u);
        eco_fb_rect(fb, 4, y, 123, y + 17, sel ? P_COL_GOLD : 0x3888u);
        /* Tiny 10x10 category pixel icon */
        int32_t ix = 8, iy = y + 4;
        if (idx < 5u) { /* Crown / Board */
            eco_fb_rectfill(fb, ix + 1, iy + 6, ix + 7, iy + 8, cat_col);
            eco_fb_rectfill(fb, ix + 1, iy + 2, ix + 2, iy + 6, cat_col);
            eco_fb_rectfill(fb, ix + 4, iy + 1, ix + 4, iy + 6, cat_col);
            eco_fb_rectfill(fb, ix + 6, iy + 2, ix + 7, iy + 6, cat_col);
        } else if (idx < 11u) { /* Playing card */
            eco_fb_rectfill(fb, ix + 1, iy, ix + 7, iy + 9, P_COL_WHITE);
            eco_fb_rectfill(fb, ix + 3, iy + 3, ix + 5, iy + 5, P_COL_RED);
        } else if (idx < 18u) { /* Pixel invader */
            eco_fb_rectfill(fb, ix + 1, iy + 2, ix + 7, iy + 6, cat_col);
            eco_fb_px(fb, ix + 2, iy + 3, P_COL_BLACK); eco_fb_px(fb, ix + 6, iy + 3, P_COL_BLACK);
            eco_fb_px(fb, ix, iy + 7, cat_col); eco_fb_px(fb, ix + 8, iy + 7, cat_col);
        } else { /* Puzzle tile */
            eco_fb_rectfill(fb, ix, iy, ix + 3, iy + 3, cat_col);
            eco_fb_rectfill(fb, ix + 5, iy, ix + 8, iy + 3, P_COL_CYAN);
            eco_fb_rectfill(fb, ix, iy + 5, ix + 3, iy + 8, P_COL_GOLD);
            eco_fb_rectfill(fb, ix + 5, iy + 5, ix + 8, iy + 8, cat_col);
        }
        prog_text5x7(fb, 21, y + 5, sel ? P_COL_WHITE : 0xDEDBu, 0u, 0u, ARC_NAMES[idx]);
        if (aa->hi_scores[idx]) {
            char hs[10]; prog_fmt_u32(hs, aa->hi_scores[idx]);
            prog_text5x7(fb, 94, y + 5, P_COL_GOLD, 0u, 0u, hs);
        } else {
            prog_text5x7(fb, 84, y + 5, cat_col, 0u, 0u, ARC_CATS[idx]);
        }
    }
    eco_fb_rectfill(fb, 0, 115, 127, 127, 0x2005u);
    prog_text5x7_center(fb, 118, P_COL_GOLD, "DL:GAME A:PLAY C:EXIT");
}

#endif /* ECO_ARCADE_H */