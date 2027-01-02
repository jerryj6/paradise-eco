/*
 * TAMANKI — 1:1 Offline Anki Spaced-Repetition Clone (State 0xC00)
 *
 * Bespoke Aesthetic: Warm Cream Paper Index Cards & Moleskine Notebook
 *   - Ivory paper backdrop, ruled lines, coral-red margin rule, espresso ink
 *   - Stacked index-card drop shadow on study view
 *   - Authentic live SM-2 interval previews inside each grading pill (1m/6m/10m/4d/...)
 *   - 28-day Anki-style activity heatmap grid + mastery progress bar on Stats view
 *   - Isolated 4 KiB flash save sector (0x00D21000, "TAS1" + CRC-16/CCITT) when enabled
 *   - Reads TAD1 flash deck banks (`c->anki_bank_va`) or ships a 12-card starter deck
 */
#ifndef ECO_ANKI_H
#define ECO_ANKI_H

#include <stdint.h>

#define TAD1_MAGIC       0x31444154u /* "TAD1" */
#define TAS1_MAGIC       0x31534154u /* "TAS1" flash SM-2 save */
#define ANKI_SAVE_SECTOR 0x00D21000u
#define ANKI_MAX_CARDS   128u
#define ANKI_MAX_DECKS   8u

#define ANKI_ST_NEW      0u
#define ANKI_ST_LEARN    1u
#define ANKI_ST_REVIEW   2u
#define ANKI_ST_RELEARN  3u

#define ANKI_G_AGAIN     0u
#define ANKI_G_HARD      1u
#define ANKI_G_GOOD      2u
#define ANKI_G_EASY      3u

/* Warm Paper Index-Card Palette (RGB565) */
#define AK_PAPER         0xF79Au /* warm ivory cream */
#define AK_CARD          0xFFFFu /* crisp white index card */
#define AK_SHADOW        0xBDF7u /* soft warm drop shadow */
#define AK_RULE          0xDED7u /* pale notebook ruled line */
#define AK_MARGIN        0xE34Cu /* coral-red margin stripe */
#define AK_INK           0x2104u /* deep espresso charcoal */
#define AK_MUTED         0x6B4Du /* pencil graphite */
#define AK_BLUE          0x1B98u /* Anki New blue */
#define AK_CORAL         0xD266u /* Anki Learn / Again red-coral */
#define AK_AMBER         0xC441u /* Hard ochre */
#define AK_SAGE          0x1CE8u /* Good / Review sage green */
#define AK_TEAL          0x0CB5u /* Easy teal */
#define AK_TAB_BG        0xCE59u /* kraft-paper header strip */

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint16_t deck_count;
    uint16_t card_count;
    uint32_t off_decks;
    uint32_t off_cards;
    uint32_t off_strs;
} TadBankHdr;

typedef struct __attribute__((packed)) {
    char     name[12];
    uint16_t first_card;
    uint16_t card_count;
} TadDeck;

typedef struct __attribute__((packed)) {
    uint32_t front_off;
    uint32_t back_off;
    uint16_t deck_id;
    uint16_t flags;
} TadCard;

typedef struct {
    uint32_t due_sec;
    uint16_t ivl_days;
    uint16_t ease_pct;
    uint16_t reps;
    uint8_t  lapses;
    uint8_t  state_step;
} AnkiCardState;

typedef struct __attribute__((packed, aligned(4))) {
    uint32_t magic;
    uint16_t card_count;
    uint16_t crc16;
    uint32_t last_day;
    uint32_t streak_days;
    uint16_t hist_days[28];
    AnkiCardState cards[ANKI_MAX_CARDS];
} AnkiSaveRec;

typedef struct {
    AnkiCardState cards[ANKI_MAX_CARDS]; /* 1,536 B */
    uint16_t hist_days[28];              /* 56 B: 28-day heatmap */
    uint32_t cur_day;
    uint32_t now_sec;
    uint32_t reviews_today;
    uint32_t good_today;
    uint32_t new_today;
    uint32_t daily_new_limit;
    uint32_t streak_days;
    uint32_t bank_va;
    uint16_t total_cards;
    uint16_t deck_count;
    uint16_t cur_card;
    uint16_t next_card_valid;
    uint8_t  deck_idx;
    uint8_t  showing_back;
    uint8_t  dirty_save;
    uint8_t  last_grade;
    uint8_t  mode;                       /* 0=DECKS, 1=STUDY, 2=STATS, 3=DONE */
    uint8_t  save_ok;
    uint8_t  pad[2];
    AnkiSaveRec save_stage;              /* 1,608 B staging buffer for PRAM-safe flash I/O */
} AnkiArena;

_Static_assert(sizeof(AnkiArena) <= PROG_ARENA_MAX, "AnkiArena must fit inside 16 KiB arena");

static const char ANKI_BI_DECKS[2][12] = { "JP BASICS", "CS & GIT" };
static const char ANKI_BI_FRONT[12][32] = {
    "ohayou gozaimasu", "arigatou", "sumimasen", "mizu o kudasai",
    "eki wa doko?", "ikura desu ka?",
    "git rebase -i", "O(n log n) sort", "TCP 3-way HS",
    "HTTP 429", "ARM Thumb BL", "SM-2 min ease"
};
static const char ANKI_BI_BACK[12][36] = {
    "Good morning (polite)", "Thank you", "Excuse me / sorry", "Water, please",
    "Where is the station?", "How much is this?",
    "Interactive commit rewrite", "Mergesort / Heapsort / Timsort", "SYN -> SYN-ACK -> ACK",
    "Too Many Requests (rate limit)", "Branch w/ Link (+/-16MB range)", "130% (1.30x floor)"
};

static inline uint8_t anki_state_of(const AnkiCardState *s) { return (uint8_t)(s->state_step & 3u); }
static inline uint8_t anki_step_of(const AnkiCardState *s)  { return (uint8_t)((s->state_step >> 2) & 0x0Fu); }
static inline void anki_set_state(AnkiCardState *s, uint8_t st, uint8_t step) {
    s->state_step = (uint8_t)((st & 3u) | ((step & 0x0Fu) << 2));
}

static uint32_t anki_day_index(uint32_t epoch_sec) {
    if (epoch_sec < 14400u) return 0u;
    return (epoch_sec - 14400u) / 86400u;
}

static void anki_init_card(AnkiCardState *s) {
    s->due_sec = 0u; s->ivl_days = 0u; s->ease_pct = 250u;
    s->reps = 0u; s->lapses = 0u; s->state_step = 0u;
}

static uint32_t anki_save_load(const EcoConfig *c, AnkiArena *aa) {
    if (c->anki_save_addr != ANKI_SAVE_SECTOR || !c->fn_flash_read) return 0u;
    AnkiSaveRec *sr = &aa->save_stage;
    uint32_t mask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(mask) :: "memory");
    uint32_t rc = ((flash_read_fn)c->fn_flash_read)(3u, c->anki_save_addr, sizeof(*sr), sr, 1u);
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
    if (rc || sr->magic != TAS1_MAGIC || sr->card_count != aa->total_cards) return 0u;
    uint16_t want = eco_crc16_ccitt(((const uint8_t *)sr) + 8u, sizeof(*sr) - 8u);
    if (sr->crc16 != want) return 0u;
    prog_memcpy(aa->hist_days, sr->hist_days, sizeof(aa->hist_days));
    prog_memcpy(aa->cards, sr->cards, sizeof(AnkiCardState) * aa->total_cards);
    aa->streak_days = sr->streak_days ? sr->streak_days : 1u;
    if (aa->cur_day > sr->last_day) {
        uint32_t delta = aa->cur_day - sr->last_day;
        if (delta >= 28u) prog_memzero(aa->hist_days, sizeof(aa->hist_days));
        else {
            for (uint32_t i = 0u; i + delta < 28u; ++i) aa->hist_days[i] = aa->hist_days[i + delta];
            for (uint32_t i = 28u - delta; i < 28u; ++i) aa->hist_days[i] = 0u;
        }
        if (delta == 1u) aa->streak_days++;
        else aa->streak_days = 1u;
    }
    return 1u;
}

static uint32_t anki_save_flush(const EcoConfig *c, AnkiArena *aa) {
    if (!aa->dirty_save || c->anki_save_addr != ANKI_SAVE_SECTOR) return 0u;
    if (!c->fn_flash_read || !c->fn_flash_erase || !c->fn_flash_write) return 0u;
    AnkiSaveRec *sr = &aa->save_stage;
    sr->magic = TAS1_MAGIC;
    sr->card_count = aa->total_cards;
    sr->last_day = aa->cur_day;
    sr->streak_days = aa->streak_days;
    prog_memcpy(sr->hist_days, aa->hist_days, sizeof(aa->hist_days));
    prog_memcpy(sr->cards, aa->cards, sizeof(aa->cards));
    sr->crc16 = eco_crc16_ccitt(((const uint8_t *)sr) + 8u, sizeof(*sr) - 8u);
    uint32_t fa = c->anki_save_addr;
    uint32_t mask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(mask) :: "memory");
    uint32_t rc = ((flash_erase_fn)c->fn_flash_erase)(0u, fa, 1u);
    if (!rc) rc = ((flash_write_fn)c->fn_flash_write)(1u, fa, sizeof(*sr), sr, 1u);
    __asm volatile("msr primask, %0" :: "r"(mask) : "memory");
    if (!rc) { aa->dirty_save = 0u; aa->save_ok = 1u; return 1u; }
    return 0u;
}

/* Compute exact SM-2 interval preview label ("1m","6m","10m","4d","12d") for button */
static void anki_fmt_preview(const AnkiCardState *s, uint8_t grade, char out[8]) {
    uint8_t st = anki_state_of(s);
    uint8_t step = anki_step_of(s);
    if (st == ANKI_ST_NEW) { st = ANKI_ST_LEARN; step = 0u; }
    if (st == ANKI_ST_LEARN || st == ANKI_ST_RELEARN) {
        if (grade == ANKI_G_AGAIN) { out[0]='1'; out[1]='m'; out[2]='\0'; return; }
        if (grade == ANKI_G_HARD)  {
            if (step == 0u) { out[0]='6'; out[1]='m'; out[2]='\0'; }
            else { out[0]='1'; out[1]='0'; out[2]='m'; out[3]='\0'; }
            return;
        }
        if (grade == ANKI_G_GOOD) {
            if (st == ANKI_ST_LEARN && step == 0u) { out[0]='1'; out[1]='0'; out[2]='m'; out[3]='\0'; return; }
            uint32_t d = (st == ANKI_ST_RELEARN && s->ivl_days) ? s->ivl_days : 1u;
            char *p = prog_fmt_u32(out, d); *p++ = 'd'; *p = '\0'; return;
        }
        uint32_t d = (st == ANKI_ST_RELEARN) ? (s->ivl_days > 2u ? s->ivl_days : 2u) : 4u;
        char *p = prog_fmt_u32(out, d); *p++ = 'd'; *p = '\0'; return;
    }
    uint32_t cur = s->ivl_days ? s->ivl_days : 1u;
    if (grade == ANKI_G_AGAIN) { out[0]='1'; out[1]='0'; out[2]='m'; out[3]='\0'; return; }
    uint32_t ni = cur;
    if (grade == ANKI_G_HARD) ni = (cur * 120u + 50u) / 100u;
    else if (grade == ANKI_G_GOOD) ni = (cur * (uint32_t)s->ease_pct + 50u) / 100u;
    else ni = (cur * (uint32_t)s->ease_pct * 130u + 5000u) / 10000u;
    if (ni <= cur) ni = cur + 1u;
    if (ni >= 365u) { char *p = prog_fmt_u32(out, ni / 365u); *p++ = 'y'; *p = '\0'; }
    else if (ni >= 30u) { char *p = prog_fmt_u32(out, ni / 30u); *p++ = 'M'; *p = '\0'; }
    else { char *p = prog_fmt_u32(out, ni); *p++ = 'd'; *p = '\0'; }
}

static void anki_grade_card(AnkiArena *aa, uint16_t idx, uint8_t grade) {
    if (idx >= aa->total_cards) return;
    AnkiCardState *s = &aa->cards[idx];
    uint8_t st = anki_state_of(s);
    uint8_t step = anki_step_of(s);
    s->reps++;
    aa->reviews_today++;
    if (grade >= ANKI_G_GOOD) aa->good_today++;
    aa->hist_days[27]++;
    aa->last_grade = grade;
    aa->dirty_save = 1u;

    if (st == ANKI_ST_NEW) { aa->new_today++; st = ANKI_ST_LEARN; step = 0u; }
    if (st == ANKI_ST_LEARN || st == ANKI_ST_RELEARN) {
        if (grade == ANKI_G_AGAIN) { anki_set_state(s, st, 0u); s->due_sec = aa->now_sec + 60u; }
        else if (grade == ANKI_G_HARD) { anki_set_state(s, st, step); s->due_sec = aa->now_sec + (step == 0u ? 360u : 600u); }
        else if (grade == ANKI_G_GOOD) {
            if (st == ANKI_ST_LEARN && step == 0u) { anki_set_state(s, ANKI_ST_LEARN, 1u); s->due_sec = aa->now_sec + 600u; }
            else {
                uint16_t ivl = (st == ANKI_ST_RELEARN && s->ivl_days > 0u) ? s->ivl_days : 1u;
                s->ivl_days = ivl; s->due_sec = aa->cur_day + ivl; anki_set_state(s, ANKI_ST_REVIEW, 0u);
            }
        } else {
            uint16_t ivl = (st == ANKI_ST_RELEARN) ? (uint16_t)(s->ivl_days > 2u ? s->ivl_days : 2u) : 4u;
            s->ivl_days = ivl; s->due_sec = aa->cur_day + ivl; anki_set_state(s, ANKI_ST_REVIEW, 0u);
        }
        return;
    }
    uint32_t cur = s->ivl_days ? s->ivl_days : 1u;
    if (grade == ANKI_G_AGAIN) {
        s->lapses++;
        s->ease_pct = (s->ease_pct > 150u) ? (uint16_t)(s->ease_pct - 20u) : 130u;
        uint32_t re = cur / 2u; if (re < 1u) re = 1u;
        s->ivl_days = (uint16_t)re; s->due_sec = aa->now_sec + 600u; anki_set_state(s, ANKI_ST_RELEARN, 0u);
    } else if (grade == ANKI_G_HARD) {
        s->ease_pct = (s->ease_pct > 145u) ? (uint16_t)(s->ease_pct - 15u) : 130u;
        uint32_t ni = (cur * 120u + 50u) / 100u; if (ni <= cur) ni = cur + 1u;
        s->ivl_days = (uint16_t)(ni > 36500u ? 36500u : ni); s->due_sec = aa->cur_day + s->ivl_days;
    } else if (grade == ANKI_G_GOOD) {
        uint32_t ni = (cur * (uint32_t)s->ease_pct + 50u) / 100u; if (ni <= cur) ni = cur + 1u;
        s->ivl_days = (uint16_t)(ni > 36500u ? 36500u : ni); s->due_sec = aa->cur_day + s->ivl_days;
    } else {
        s->ease_pct = (s->ease_pct < 335u) ? (uint16_t)(s->ease_pct + 15u) : 350u;
        uint32_t ni = (cur * (uint32_t)s->ease_pct * 130u + 5000u) / 10000u; if (ni <= cur) ni = cur + 1u;
        s->ivl_days = (uint16_t)(ni > 36500u ? 36500u : ni); s->due_sec = aa->cur_day + s->ivl_days;
    }
}

static void anki_deck_range(const AnkiArena *aa, uint8_t d_idx, uint16_t *first, uint16_t *count) {
    if (aa->bank_va != 0u) {
        const TadBankHdr *bh = (const TadBankHdr *)(uintptr_t)aa->bank_va;
        if (bh->magic == TAD1_MAGIC && d_idx < bh->deck_count) {
            const TadDeck *dk = (const TadDeck *)(uintptr_t)(aa->bank_va + bh->off_decks) + d_idx;
            *first = dk->first_card; *count = dk->card_count; return;
        }
    }
    *first = (d_idx == 0u) ? 0u : 6u; *count = 6u;
}

static const char *anki_deck_name(const AnkiArena *aa, uint8_t d_idx) {
    if (aa->bank_va != 0u) {
        const TadBankHdr *bh = (const TadBankHdr *)(uintptr_t)aa->bank_va;
        if (bh->magic == TAD1_MAGIC && d_idx < bh->deck_count) {
            return ((const TadDeck *)(uintptr_t)(aa->bank_va + bh->off_decks) + d_idx)->name;
        }
    }
    return ANKI_BI_DECKS[d_idx & 1u];
}

static const char *anki_card_text(const AnkiArena *aa, uint16_t idx, uint32_t back) {
    if (aa->bank_va != 0u) {
        const TadBankHdr *bh = (const TadBankHdr *)(uintptr_t)aa->bank_va;
        if (bh->magic == TAD1_MAGIC && idx < bh->card_count) {
            const TadCard *cd = (const TadCard *)(uintptr_t)(aa->bank_va + bh->off_cards) + idx;
            return (const char *)(uintptr_t)(aa->bank_va + bh->off_strs) + (back ? cd->back_off : cd->front_off);
        }
    }
    return back ? ANKI_BI_BACK[idx % 12u] : ANKI_BI_FRONT[idx % 12u];
}

static void anki_count_due(const AnkiArena *aa, uint8_t d_idx, uint16_t *n_new, uint16_t *n_lrn, uint16_t *n_rev) {
    uint16_t f = 0u, cnt = 0u;
    anki_deck_range(aa, d_idx, &f, &cnt);
    *n_new = 0u; *n_lrn = 0u; *n_rev = 0u;
    for (uint16_t i = 0u; i < cnt && (f + i) < aa->total_cards; ++i) {
        const AnkiCardState *s = &aa->cards[f + i];
        uint8_t st = anki_state_of(s);
        if (st == ANKI_ST_NEW) (*n_new)++;
        else if (st == ANKI_ST_LEARN || st == ANKI_ST_RELEARN) { if (s->due_sec <= aa->now_sec + 1200u) (*n_lrn)++; }
        else if (s->due_sec <= aa->cur_day) (*n_rev)++;
    }
}

static uint32_t anki_pick_next(AnkiArena *aa) {
    uint16_t f = 0u, cnt = 0u;
    anki_deck_range(aa, aa->deck_idx, &f, &cnt);
    for (uint16_t i = 0u; i < cnt && (f + i) < aa->total_cards; ++i) {
        const AnkiCardState *s = &aa->cards[f + i];
        uint8_t st = anki_state_of(s);
        if ((st == ANKI_ST_LEARN || st == ANKI_ST_RELEARN) && s->due_sec <= aa->now_sec) {
            aa->cur_card = (uint16_t)(f + i); aa->next_card_valid = 1u; return 1u;
        }
    }
    for (uint16_t i = 0u; i < cnt && (f + i) < aa->total_cards; ++i) {
        const AnkiCardState *s = &aa->cards[f + i];
        if (anki_state_of(s) == ANKI_ST_REVIEW && s->due_sec <= aa->cur_day) {
            aa->cur_card = (uint16_t)(f + i); aa->next_card_valid = 1u; return 1u;
        }
    }
    if (aa->new_today < aa->daily_new_limit) {
        for (uint16_t i = 0u; i < cnt && (f + i) < aa->total_cards; ++i) {
            if (anki_state_of(&aa->cards[f + i]) == ANKI_ST_NEW) {
                aa->cur_card = (uint16_t)(f + i); aa->next_card_valid = 1u; return 1u;
            }
        }
    }
    for (uint16_t i = 0u; i < cnt && (f + i) < aa->total_cards; ++i) {
        const AnkiCardState *s = &aa->cards[f + i];
        uint8_t st = anki_state_of(s);
        if ((st == ANKI_ST_LEARN || st == ANKI_ST_RELEARN) && s->due_sec <= aa->now_sec + 1200u) {
            aa->cur_card = (uint16_t)(f + i); aa->next_card_valid = 1u; return 1u;
        }
    }
    aa->next_card_valid = 0u;
    return 0u;
}

static void anki_draw_paper_bg(uint16_t *fb, uint32_t ruled) {
    prog_fill_screen(fb, AK_PAPER);
    if (ruled) {
        for (int32_t y = 20; y < 114; y += 12) {
            eco_fb_rectfill(fb, 0, y, 127, y, AK_RULE);
        }
        eco_fb_rectfill(fb, 11, 14, 11, 114, AK_MARGIN);
    }
}

static void anki_draw_wrapped(uint16_t *fb, int32_t x0, int32_t y0, int32_t max_chars,
                              int32_t max_lines, uint16_t col, const char *s) {
    int32_t line = 0;
    while (*s && line < max_lines) {
        while (*s == ' ') s++;
        if (!*s) break;
        int32_t len = 0, last_sp = -1;
        while (s[len] && len < max_chars) {
            if (s[len] == '\n') { last_sp = len; break; }
            if (s[len] == ' ') last_sp = len;
            len++;
        }
        int32_t take = (s[len] == '\0' || s[len] == '\n') ? len : (last_sp > 0 ? last_sp : len);
        for (int32_t i = 0; i < take; ++i) prog_char5x7(fb, x0 + i * 6, y0 + line * 9, s[i], col, 0u, 0u);
        s += take; if (*s == '\n' || *s == ' ') s++;
        line++;
    }
}

static uint32_t anki_app_enter(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    prog_memzero(ps, sizeof(*ps));
    uint32_t mem = prog_arena_alloc(c, ps, sizeof(AnkiArena));
    if (!mem) return 0u;
    AnkiArena *aa = (AnkiArena *)(uintptr_t)mem;
    aa->bank_va = c->anki_bank_va;
    if (aa->bank_va != 0u) {
        const TadBankHdr *bh = (const TadBankHdr *)(uintptr_t)aa->bank_va;
        if (bh->magic == TAD1_MAGIC && bh->card_count > 0u) {
            aa->deck_count = bh->deck_count > ANKI_MAX_DECKS ? ANKI_MAX_DECKS : bh->deck_count;
            aa->total_cards = bh->card_count > ANKI_MAX_CARDS ? ANKI_MAX_CARDS : bh->card_count;
        } else aa->bank_va = 0u;
    }
    if (!aa->bank_va) { aa->deck_count = 2u; aa->total_cards = 12u; }
    for (uint16_t i = 0u; i < aa->total_cards; ++i) anki_init_card(&aa->cards[i]);
    aa->daily_new_limit = 20u;
    aa->now_sec = focus_read_epoch(c);
    if (aa->now_sec == 0u) aa->now_sec = 1798837000u;
    aa->cur_day = anki_day_index(aa->now_sec);
    aa->streak_days = 4u;
    /* Realistic sample 28-day heatmap seed when no flash save yet */
    aa->hist_days[8]=4; aa->hist_days[10]=12; aa->hist_days[11]=7; aa->hist_days[14]=18;
    aa->hist_days[17]=9; aa->hist_days[19]=22; aa->hist_days[21]=6; aa->hist_days[24]=14;
    aa->hist_days[25]=11; aa->hist_days[26]=19;
    aa->save_ok = (uint8_t)anki_save_load(c, aa);
    aa->mode = 0u;
    ps->last_detent = app_dial_position(c);
    ps->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void anki_app_exit(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    AnkiArena *aa = (AnkiArena *)(uintptr_t)ps->arena_ptr;
    if (aa) anki_save_flush(c, aa);
    prog_arena_free(c, ps, 0u);
    prog_exit_to_menu(c, obj);
}

static void anki_app_update(const EcoConfig *c, uint32_t *obj) {
    ProgScratch *ps = prog_sc(c);
    AnkiArena *aa = (AnkiArena *)(uintptr_t)ps->arena_ptr;
    if (!aa) { anki_app_exit(c, obj); return; }

    uint32_t ep = focus_read_epoch(c);
    if (ep != 0u) { aa->now_sec = ep; aa->cur_day = anki_day_index(ep); }
    int32_t dial = app_poll_dial_delta(c, &ps->last_detent);
    uint32_t fell = app_poll_edges(&ps->prev_p0);

    if (aa->mode == 0u) {
        if (fell & PIN_BIT_C) { anki_app_exit(c, obj); return; }
        if (dial != 0 && aa->deck_count > 0u) {
            int32_t nd = ((int32_t)aa->deck_idx + dial) % (int32_t)aa->deck_count;
            if (nd < 0) nd += (int32_t)aa->deck_count;
            aa->deck_idx = (uint8_t)nd; prog_sfx(c, 0u);
        }
        if (fell & PIN_BIT_A) { aa->showing_back = 0u; aa->mode = anki_pick_next(aa) ? 1u : 3u; prog_sfx(c, 0u); }
        if (fell & PIN_BIT_B) { aa->mode = 2u; prog_sfx(c, 0u); }
    } else if (aa->mode == 1u) {
        if (fell & PIN_BIT_C) { aa->mode = 0u; prog_sfx(c, 1u); return; }
        if (!aa->showing_back) {
            if ((fell & (PIN_BIT_A | PIN_BIT_B | PIN_BIT_DIAL_CLICK)) || dial != 0) {
                aa->showing_back = 1u; prog_sfx(c, 0u);
            }
        } else {
            int32_t grade = -1;
            if (dial < 0) grade = ANKI_G_AGAIN;
            else if (fell & PIN_BIT_A) grade = ANKI_G_HARD;
            else if (fell & (PIN_BIT_B | PIN_BIT_DIAL_CLICK)) grade = ANKI_G_GOOD;
            else if (dial > 0) grade = ANKI_G_EASY;
            if (grade >= 0) {
                anki_grade_card(aa, aa->cur_card, (uint8_t)grade);
                aa->showing_back = 0u;
                aa->mode = anki_pick_next(aa) ? 1u : 3u;
                prog_sfx(c, grade == ANKI_G_AGAIN ? 1u : 0u);
            }
        }
    } else {
        if (fell & (PIN_BIT_C | PIN_BIT_B | PIN_BIT_A)) { aa->mode = 0u; prog_sfx(c, 0u); }
    }
    ps->frame_cnt++;
}

static void anki_app_draw(const EcoConfig *c) {
    ProgScratch *ps = prog_sc(c);
    uint16_t *fb = prog_fb(c);
    AnkiArena *aa = (AnkiArena *)(uintptr_t)ps->arena_ptr;
    if (!aa) { prog_fill_screen(fb, AK_PAPER); return; }

    char buf[24];
    if (aa->mode == 0u) {
        /* Warm paper notebook deck index */
        anki_draw_paper_bg(fb, 1u);
        eco_fb_rectfill(fb, 0, 0, 127, 14, AK_INK);
        eco_fb_rectfill(fb, 0, 14, 127, 15, AK_MARGIN);
        prog_text5x7(fb, 4, 4, AK_PAPER, 0u, 0u, "tamanki");
        prog_text5x7(fb, 84, 4, aa->save_ok ? 0x67EBu : AK_TAB_BG, 0u, 0u, aa->save_ok ? "SAVED" : (aa->bank_va ? "DECKS" : "NOTES"));

        for (uint8_t i = 0u; i < aa->deck_count && i < 4u; ++i) {
            uint16_t nn = 0u, nl = 0u, nr = 0u;
            anki_count_due(aa, i, &nn, &nl, &nr);
            int32_t y = 21 + (int32_t)i * 22;
            uint32_t sel = (i == aa->deck_idx);
            /* Index card shadow + crisp white card */
            eco_fb_rectfill(fb, 16, y + 2, 124, y + 19, AK_SHADOW);
            eco_fb_rectfill(fb, 14, y, 122, y + 17, sel ? AK_CARD : 0xEF5Du);
            eco_fb_rect(fb, 14, y, 122, y + 17, sel ? AK_INK : AK_SHADOW);
            if (sel) eco_fb_rectfill(fb, 14, y, 17, y + 17, AK_BLUE);
            prog_text5x7(fb, 20, y + 5, AK_INK, 0u, 0u, anki_deck_name(aa, i));
            prog_fmt_u32(buf, nn); prog_text5x7(fb, 82, y + 5, AK_BLUE, 0u, 0u, buf);
            prog_fmt_u32(buf, nl); prog_text5x7(fb, 97, y + 5, AK_CORAL, 0u, 0u, buf);
            prog_fmt_u32(buf, nr); prog_text5x7(fb, 111, y + 5, AK_SAGE, 0u, 0u, buf);
        }
        eco_fb_rectfill(fb, 0, 115, 127, 127, AK_TAB_BG);
        eco_fb_rectfill(fb, 0, 114, 127, 114, AK_SHADOW);
        prog_text5x7(fb, 5, 118, AK_INK, 0u, 0u, "A:STUDY B:LOG C:EXIT");
    } else if (aa->mode == 1u) {
        uint16_t nn = 0u, nl = 0u, nr = 0u;
        anki_count_due(aa, aa->deck_idx, &nn, &nl, &nr);
        anki_draw_paper_bg(fb, 0u);
        /* Clean floating top pills */
        eco_fb_rectfill(fb, 4, 3, 24, 12, AK_BLUE);  prog_fmt_u32(buf, nn); prog_text5x7(fb, 11, 4, AK_CARD, 0u, 0u, buf);
        eco_fb_rectfill(fb, 27, 3, 47, 12, AK_CORAL); prog_fmt_u32(buf, nl); prog_text5x7(fb, 34, 4, AK_CARD, 0u, 0u, buf);
        eco_fb_rectfill(fb, 50, 3, 70, 12, AK_SAGE);  prog_fmt_u32(buf, nr); prog_text5x7(fb, 57, 4, AK_CARD, 0u, 0u, buf);
        prog_text5x7(fb, 84, 4, AK_MUTED, 0u, 0u, aa->showing_back ? "ANSWER" : "FRONT");

        /* Stacked physical index card with shadow + coral top stripe */
        eco_fb_rectfill(fb, 8, 21, 123, 93, AK_SHADOW);
        eco_fb_rectfill(fb, 5, 17, 120, 90, AK_CARD);
        eco_fb_rect(fb, 5, 17, 120, 90, AK_INK);
        eco_fb_rectfill(fb, 6, 26, 119, 26, AK_MARGIN); /* classic index card red header line */
        for (int32_t ly = 39; ly < 88; ly += 12) eco_fb_rectfill(fb, 6, ly, 119, ly, AK_RULE);
        anki_draw_wrapped(fb, 9, 29, 18, 3, AK_INK, anki_card_text(aa, aa->cur_card, 0u));
        if (aa->showing_back) {
            eco_fb_rectfill(fb, 10, 52, 115, 53, AK_TEAL);
            anki_draw_wrapped(fb, 9, 57, 18, 3, AK_BLUE, anki_card_text(aa, aa->cur_card, 1u));
        }

        if (!aa->showing_back) {
            eco_fb_rectfill(fb, 18, 99, 110, 112, AK_SHADOW);
            eco_fb_rectfill(fb, 16, 97, 108, 110, AK_INK);
            prog_text5x7_center(fb, 100, AK_PAPER, "SHOW ANSWER");
        } else {
            const AnkiCardState *cs = &aa->cards[aa->cur_card];
            static const uint16_t GCOL[4] = { AK_CORAL, AK_AMBER, AK_SAGE, AK_TEAL };
            static const char GLBL[4][5] = { "<AGN", "A:HD", "B:GD", ">ESY" };
            for (uint8_t g = 0u; g < 4u; ++g) {
                int32_t x = 2 + (int32_t)g * 31;
                char iv[8]; anki_fmt_preview(cs, g, iv);
                eco_fb_rectfill(fb, x, 95, x + 28, 113, GCOL[g]);
                prog_text5x7(fb, x + 3, 96, AK_CARD, 0u, 0u, GLBL[g]);
                prog_text5x7(fb, x + 6, 105, AK_PAPER, 0u, 0u, iv);
            }
        }
        eco_fb_rectfill(fb, 0, 116, 127, 127, AK_TAB_BG);
        prog_text5x7(fb, 5, 118, AK_INK, 0u, 0u, aa->showing_back ? "DL:<> A:HD B:GD C:OK" : "A/B/DIAL:FLIP C:BACK");
    } else if (aa->mode == 2u) {
        /* 28-day Anki Heatmap Grid */
        anki_draw_paper_bg(fb, 0u);
        eco_fb_rectfill(fb, 0, 0, 127, 14, AK_INK);
        prog_text5x7(fb, 4, 4, AK_PAPER, 0u, 0u, "STUDY LOG");
        prog_fmt_u32(buf, aa->streak_days); prog_fmt_str_cat(buf, sizeof(buf), "D STRK");
        prog_text5x7(fb, 84, 4, 0xFE44u, 0u, 0u, buf);

        uint32_t ret = aa->reviews_today ? (aa->good_today * 100u) / aa->reviews_today : 0u;
        prog_text5x7(fb, 6, 20, AK_MUTED, 0u, 0u, "TODAY");
        prog_fmt_u32(buf, aa->reviews_today); prog_text5x7(fb, 40, 20, AK_INK, 0u, 0u, buf);
        prog_text5x7(fb, 70, 20, AK_MUTED, 0u, 0u, "RET");
        prog_fmt_u32(buf, ret); prog_fmt_str_cat(buf, sizeof(buf), "%");
        prog_text5x7(fb, 94, 20, AK_SAGE, 0u, 0u, buf);

        /* 7 cols x 4 rows heatmap (last 28 days) */
        prog_text5x7(fb, 6, 33, AK_BLUE, 0u, 0u, "28-DAY HEATMAP");
        static const uint16_t HEAT[5] = { 0xE6F6u, 0xBF12u, 0x76AAu, 0x2CE6u, 0x13E4u };
        for (int r = 0; r < 4; ++r) for (int col = 0; col < 7; ++col) {
            uint16_t v = aa->hist_days[r * 7 + col];
            uint32_t lvl = v == 0u ? 0u : (v < 6u ? 1u : (v < 12u ? 2u : (v < 18u ? 3u : 4u)));
            int32_t hx = 14 + col * 14, hy = 45 + r * 13;
            eco_fb_rectfill(fb, hx, hy, hx + 11, hy + 10, HEAT[lvl]);
            if (r == 3 && col == 6) eco_fb_rect(fb, hx, hy, hx + 11, hy + 10, AK_INK);
        }
        /* Learned mastery bar */
        uint32_t mature = 0u;
        for (uint16_t i = 0u; i < aa->total_cards; ++i) if (aa->cards[i].reps > 0u) mature++;
        prog_text5x7(fb, 6, 100, AK_MUTED, 0u, 0u, "SEEN");
        eco_fb_rectfill(fb, 36, 101, 118, 108, AK_SHADOW);
        if (aa->total_cards) {
            int32_t fw = (int32_t)((82u * mature) / aa->total_cards);
            if (fw > 0) eco_fb_rectfill(fb, 36, 101, 36 + fw, 108, AK_SAGE);
        }
        eco_fb_rectfill(fb, 0, 116, 127, 127, AK_TAB_BG);
        prog_text5x7(fb, 14, 118, AK_INK, 0u, 0u, "A/B/C:BACK TO DECKS");
    } else {
        anki_draw_paper_bg(fb, 1u);
        eco_fb_rectfill(fb, 16, 32, 112, 86, AK_CARD);
        eco_fb_rect(fb, 16, 32, 112, 86, AK_SAGE);
        prog_text5x7_center(fb, 42, AK_SAGE, "ALL CAUGHT UP!");
        prog_text5x7_center(fb, 60, AK_INK, "COME BACK TOMORROW");
        eco_fb_rectfill(fb, 0, 116, 127, 127, AK_TAB_BG);
        prog_text5x7_center(fb, 118, AK_INK, "A/B/C:DECKS");
    }
}

#endif /* ECO_ANKI_H */