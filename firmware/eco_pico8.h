/* Paradise Eco cartridge runtime. The launcher reads immutable assets
 * and bytecode from flash. The VM shares the 16 KiB LZ4 staging area. */
#ifndef ECO_PICO8_H
#define ECO_PICO8_H

#include <stdint.h>

/* ---- Authentic 16-Color PICO-8 RGB565 Palette ---- */
static uint16_t p8_rgb565(uint32_t c) {
    switch (c & 15u) {
        case 0u:  return 0x0000u; /* Black       #000000 */
        case 1u:  return 0x194Au; /* Dark Blue   #1D2B53 */
        case 2u:  return 0x792Au; /* Dark Purple #7E2553 */
        case 3u:  return 0x042Au; /* Dark Green  #008751 */
        case 4u:  return 0xAA86u; /* Brown       #AB5236 */
        case 5u:  return 0x5AA9u; /* Dark Gray   #5F574F */
        case 6u:  return 0xC618u; /* Light Gray  #C2C3C7 */
        case 7u:  return 0xFF9Du; /* White       #FFF1E8 */
        case 8u:  return 0xF809u; /* Red         #FF004D */
        case 9u:  return 0xFD00u; /* Orange      #FFA300 */
        case 10u: return 0xFF64u; /* Yellow      #FFEC27 */
        case 11u: return 0x0726u; /* Green       #00E436 */
        case 12u: return 0x2D7Fu; /* Blue        #29ADFF */
        case 13u: return 0x83B3u; /* Indigo      #83769C */
        case 14u: return 0xFBAEu; /* Pink        #FF77A8 */
        default:  return 0xFE75u; /* Peach       #FFCCAA */
    }
}

/* Exact reverse-lookup for pget(x, y) straight off Bandai's 128x128 RGB565 FB (0 B SRAM!) */
static uint8_t p8_rgb565_to_col(uint16_t px) {
    for (uint32_t i = 0u; i < 16u; ++i) {
        if (p8_rgb565(i) == px) return (uint8_t)i;
    }
    return 0u;
}

/* ---- PICO-8 Fixed-Point 16.16 Trig (input in turns 0..1 -> 0..65535; sin is inverted Y!) ---- */
static int32_t p8_sin_q16(int32_t turns_q16) {
    /* 64-entry quarter-wave sine table in Q16 (0..65536) computed piecewise-linearly from 17 knots */
    static const uint16_t qsin[17] = {
        0u, 6424u, 12785u, 19024u, 25079u, 30893u, 36410u, 41575u,
        46341u, 50660u, 54491u, 57797u, 60547u, 62714u, 64277u, 65220u, 65535u
    };
    uint32_t a = (uint32_t)turns_q16 & 0xFFFFu; /* 0..65535 = 0..1 turn */
    uint32_t quad = a >> 14;                    /* 0..3 */
    uint32_t pos = a & 0x3FFFu;                 /* 0..16383 */
    if ((quad & 1u) != 0u) pos = 0x4000u - pos;
    uint32_t idx = pos >> 10;                   /* 0..16 */
    uint32_t frac = pos & 0x3FFu;
    int32_t v;
    if (idx >= 16u) {
        v = 65536;
    } else {
        int32_t y0 = (int32_t)qsin[idx];
        int32_t y1 = (idx == 15u) ? 65536 : (int32_t)qsin[idx + 1u];
        v = y0 + (((y1 - y0) * (int32_t)frac) >> 10);
    }
    /* PICO-8 sin(0.25) == -1.0, sin(0.75) == +1.0! */
    return (quad < 2u) ? -v : v;
}

static int32_t p8_cos_q16(int32_t turns_q16) {
    /* cos(a) = -sin(a + 0.25) because p8_sin is inverted */
    return -p8_sin_q16(turns_q16 + 16384);
}

static uint32_t p8_udiv64_32(uint64_t num, uint32_t den) {
    if (den == 0u) return 0xFFFFFFFFu;
    if (num <= 0xFFFFFFFFull) return (uint32_t)num / den;
    uint32_t hi = (uint32_t)(num >> 32);
    uint32_t lo = (uint32_t)num;
    if (hi >= den) return 0xFFFFFFFFu;
    uint32_t q = 0u;
    for (uint32_t i = 0u; i < 32u; ++i) {
        uint32_t top = hi >> 31;
        hi = (hi << 1) | (lo >> 31);
        lo <<= 1;
        q <<= 1;
        if (top || hi >= den) {
            hi -= den;
            q |= 1u;
        }
    }
    return q;
}

static int32_t p8_atan2_q16(int32_t dx, int32_t dy) {
    /* PICO-8 atan2(dx, dy): 0 = right, 0.25 = up (dy < 0), 0.5 = left, 0.75 = down (dy > 0) */
    if (dx == 0 && dy == 0) return 0;
    uint32_t ay = (dy < 0) ? (uint32_t)(-dy) : (uint32_t)dy;
    uint32_t ax = (dx < 0) ? (uint32_t)(-dx) : (uint32_t)dx;
    int32_t a;
    if (ax >= ay) {
        a = (int32_t)p8_udiv64_32(((uint64_t)ay) << 13, ax ? ax : 1u);
    } else {
        a = 8192 - (int32_t)p8_udiv64_32(((uint64_t)ax) << 13, ay ? ay : 1u);
    }
    if (dx < 0) a = 32768 - a;
    if (dy > 0) a = 65536 - a;
    return (int32_t)((uint32_t)a & 0xFFFFu);
}

static int32_t p8_sqrt_q16(int32_t x) {
    if (x <= 0) return 0;
    uint64_t v = ((uint64_t)(uint32_t)x) << 16;
    uint64_t res = 0u;
    uint64_t bit = 1ull << 46;
    while (bit > v) bit >>= 2;
    while (bit != 0u) {
        if (v >= res + bit) {
            v -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (int32_t)res;
}

static inline int32_t p8_mul_q16(int32_t a, int32_t b) {
    return (int32_t)(((int64_t)a * (int64_t)b) >> 16);
}

static int32_t p8_div_q16(int32_t a, int32_t b) {
    if (b == 0) return (a >= 0) ? 0x7FFFFFFF : (int32_t)0x80000000u;
    uint32_t neg = ((a < 0) ^ (b < 0)) ? 1u : 0u;
    uint32_t ua = (a < 0) ? (uint32_t)(-(int64_t)a) : (uint32_t)a;
    uint32_t ub = (b < 0) ? (uint32_t)(-(int64_t)b) : (uint32_t)b;
    uint32_t q = p8_udiv64_32(((uint64_t)ua) << 16, ub);
    if (q > 0x7FFFFFFFu) q = 0x7FFFFFFFu;
    return neg ? -(int32_t)q : (int32_t)q;
}

/* ---- P8BK / P8CT Read-Only Flash Cart Headers ---- */
#define P8_BANK_MAGIC_U32  0x4B423850u /* "P8BK" */
#define P8_CART_MAGIC_U32  0x54433850u /* "P8CT" */

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t version;
    uint16_t cart_count;
    uint32_t cart_offsets[16];
} P8BankHdr;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    char     title[16];
    uint16_t const_num_cnt;
    uint16_t const_str_cnt;
    uint16_t func_cnt;
    uint16_t global_cnt;
    uint16_t init_fn;
    uint16_t update_fn;
    uint16_t draw_fn;
    uint16_t flags;
    uint32_t off_gfx;
    uint32_t off_map;
    uint32_t off_gff;
    uint32_t off_nums;
    uint32_t off_str_offs;
    uint32_t off_strs;
    uint32_t off_funcs;
    uint32_t off_code;
    uint32_t code_len;
} P8CartHdr;

typedef struct __attribute__((packed)) {
    uint32_t code_off;
    uint8_t  n_params;
    uint8_t  n_locals;
    uint8_t  n_upvals;
    uint8_t  pad;
} P8FuncMeta;

/* ---- Tagged Value & Compact VM Arena (fits cleanly inside 16 KiB + 8 KiB SRAM!) ---- */
#define P8_NIL    0u
#define P8_BOOL   1u
#define P8_NUM    2u
#define P8_FSTR   3u
#define P8_DSTR   4u
#define P8_TBL    5u
#define P8_FUNC   6u /* low 15 bits = func_idx; bit 15 = 1 => closure idx */
#define P8_BUILT  7u

typedef struct {
    int32_t v;
    uint8_t t;
    uint8_t _p[3];
} P8Val;

#define P8_STACK_MAX    192u
#define P8_GLOBALS_MAX  192u
#define P8_FRAMES_MAX   24u
#define P8_TBLS_MAX     160u
#define P8_ENTRIES_MAX  660u
#define P8_CLOSURES_MAX 64u
#define P8_UPVALS_MAX   128u
#define P8_DSTRS_MAX    24u
#define P8_DSTR_LEN     28u
#define P8_MSET_MAX     48u

typedef struct {
    uint16_t func_idx;
    uint16_t cl_idx;     /* 0xFFFF if plain func */
    uint32_t pc;
    uint16_t bp;
    uint8_t  want_res;
    uint8_t  n_locals;
} P8Frame;

typedef struct {
    uint16_t head;       /* 0xFFFF = empty */
    uint16_t arr_len;
    uint8_t  used;
    uint8_t  mark;
} P8Tbl;

typedef struct {
    int32_t  kv;
    int32_t  vv;
    uint8_t  kt;
    uint8_t  vt;
    uint16_t next;       /* 0xFFFF = end; free list when kt == 0xFF */
} P8Entry;

typedef struct {
    uint16_t func_idx;
    uint8_t  n_up;
    uint8_t  mark;
    uint16_t up_idx[6];  /* index into upvals[] */
} P8Closure;

typedef struct {
    uint8_t  x;
    uint8_t  y;
    uint8_t  tile;
    uint8_t  used;
} P8MsetEntry;

typedef struct {
    const uint8_t   *cart;
    const P8CartHdr *hdr;
    const uint8_t   *gfx;
    const uint8_t   *map;
    const uint8_t   *gff;
    const int32_t   *nums;
    const uint32_t  *str_offs;
    const char      *strs;
    const P8FuncMeta *funcs;
    const uint8_t   *code;

    uint16_t *fb;
    int32_t  cam_x, cam_y;
    int32_t  clip_x0, clip_y0, clip_x1, clip_y1;
    int32_t  cur_x, cur_y;
    uint8_t  draw_col;
    uint8_t  pal_map[16];
    uint16_t palt_mask;
    uint32_t rng;
    uint32_t frame_cnt;

    uint8_t  btn_cur;
    uint8_t  btn_prev;

    uint16_t sp;
    uint16_t fp;
    uint16_t free_ent;
    uint16_t used_ents;
    uint8_t  halted;
    uint8_t  dstr_next;
    uint8_t callback_depth;
    uint8_t _pad1;

    P8Val       stack[P8_STACK_MAX];
    P8Val       globals[P8_GLOBALS_MAX];
    P8Frame     frames[P8_FRAMES_MAX];
    P8Tbl       tbls[P8_TBLS_MAX];
    P8Entry     ents[P8_ENTRIES_MAX];
    P8Closure   cls[P8_CLOSURES_MAX];
    P8Val       upvals[P8_UPVALS_MAX];
    uint8_t     up_used[P8_UPVALS_MAX];
    char        dstrs[P8_DSTRS_MAX][P8_DSTR_LEN];
    uint8_t     dstr_mark[P8_DSTRS_MAX];
    P8MsetEntry msets[P8_MSET_MAX];
} P8VmArena;

_Static_assert(sizeof(P8VmArena) <= 16384u, "P8VmArena must fit within the application RAM budget");

static inline P8Val p8_nil(void) { P8Val x; x.v = 0; x.t = P8_NIL; x._p[0]=0; x._p[1]=0; x._p[2]=0; return x; }
static inline P8Val p8_bool(uint32_t b) { P8Val x; x.v = b ? 1 : 0; x.t = P8_BOOL; x._p[0]=0; x._p[1]=0; x._p[2]=0; return x; }
static inline P8Val p8_num(int32_t n) { P8Val x; x.v = n; x.t = P8_NUM; x._p[0]=0; x._p[1]=0; x._p[2]=0; return x; }
static inline P8Val p8_val(uint8_t t, int32_t v) { P8Val x; x.v = v; x.t = t; x._p[0]=0; x._p[1]=0; x._p[2]=0; return x; }

static inline uint32_t p8_truthy(P8Val v) {
    return (v.t != P8_NIL) && !(v.t == P8_BOOL && v.v == 0);
}

static inline int32_t p8_as_num(P8Val v) {
    return (v.t == P8_NUM) ? v.v : 0;
}

static inline int32_t p8_as_int(P8Val v) {
    return (v.t == P8_NUM) ? (v.v >> 16) : 0;
}

static const char *p8_get_str(const P8VmArena *vm, P8Val v, char tmp[16]) {
    if (v.t == P8_FSTR && (uint32_t)v.v < vm->hdr->const_str_cnt) {
        return vm->strs + vm->str_offs[(uint32_t)v.v];
    }
    if (v.t == P8_DSTR && (uint32_t)v.v < P8_DSTRS_MAX) {
        return vm->dstrs[(uint32_t)v.v];
    }
    if (v.t == P8_NUM) {
        int32_t n = v.v;
        uint32_t neg = 0u;
        if (n < 0) { neg = 1u; n = -n; }
        uint32_t ip = (uint32_t)n >> 16;
        uint32_t fp = ((uint32_t)n & 0xFFFFu);
        uint32_t pos = 0u;
        if (neg) tmp[pos++] = '-';
        char rev[8];
        uint32_t rn = 0u;
        if (ip == 0u) rev[rn++] = '0';
        else { while (ip > 0u && rn < 8u) { rev[rn++] = (char)('0' + (ip % 10u)); ip /= 10u; } }
        while (rn > 0u && pos < 12u) tmp[pos++] = rev[--rn];
        if (fp != 0u && pos < 12u) {
            tmp[pos++] = '.';
            uint32_t dec = (fp * 100u + 32768u) >> 16;
            if (dec >= 100u) dec = 99u;
            tmp[pos++] = (char)('0' + (dec / 10u));
            if ((dec % 10u) != 0u && pos < 15u) tmp[pos++] = (char)('0' + (dec % 10u));
        }
        tmp[pos] = '\0';
        return tmp;
    }
    if (v.t == P8_BOOL) return v.v ? "true" : "false";
    return "";
}

static uint32_t p8_str_eq(const char *a, const char *b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return 0u;
        a++; b++;
    }
    return (*a == *b) ? 1u : 0u;
}

static uint32_t p8_val_eq(const P8VmArena *vm, P8Val a, P8Val b) {
    if ((a.t == P8_FSTR || a.t == P8_DSTR) && (b.t == P8_FSTR || b.t == P8_DSTR)) {
        char t1[16], t2[16];
        return p8_str_eq(p8_get_str(vm, a, t1), p8_get_str(vm, b, t2));
    }
    if (a.t != b.t) return 0u;
    return (a.v == b.v) ? 1u : 0u;
}

/* Mark-and-sweep garbage collection */
static void p8_gc_mark_val(P8VmArena *vm, P8Val v);

static void p8_gc_mark_tbl(P8VmArena *vm, uint32_t tid) {
    if (tid >= P8_TBLS_MAX || !vm->tbls[tid].used || vm->tbls[tid].mark) return;
    vm->tbls[tid].mark = 1u;
    uint16_t e = vm->tbls[tid].head;
    uint32_t guard = 0u;
    while (e != 0xFFFFu && e < P8_ENTRIES_MAX && guard++ < P8_ENTRIES_MAX) {
        p8_gc_mark_val(vm, p8_val(vm->ents[e].kt, vm->ents[e].kv));
        p8_gc_mark_val(vm, p8_val(vm->ents[e].vt, vm->ents[e].vv));
        e = vm->ents[e].next;
    }
}

static void p8_gc_mark_val(P8VmArena *vm, P8Val v) {
    if (v.t == P8_TBL) {
        p8_gc_mark_tbl(vm, (uint32_t)v.v);
    } else if (v.t == P8_DSTR && (uint32_t)v.v < P8_DSTRS_MAX) {
        vm->dstr_mark[(uint32_t)v.v] = 1u;
    } else if (v.t == P8_FUNC && ((uint32_t)v.v & 0x8000u) != 0u) {
        uint32_t ci = (uint32_t)v.v & 0x7FFFu;
        if (ci < P8_CLOSURES_MAX && !vm->cls[ci].mark) {
            vm->cls[ci].mark = 1u;
            for (uint32_t u = 0u; u < vm->cls[ci].n_up && u < 6u; ++u) {
                uint16_t ui = vm->cls[ci].up_idx[u];
                if (ui < P8_UPVALS_MAX) {
                    vm->up_used[ui] = 2u; /* marked */
                    p8_gc_mark_val(vm, vm->upvals[ui]);
                }
            }
        }
    }
}

__attribute__((noinline))
static void p8_gc_collect(P8VmArena *vm) {
    for (uint32_t i = 0u; i < P8_TBLS_MAX; ++i) vm->tbls[i].mark = 0u;
    for (uint32_t i = 0u; i < P8_CLOSURES_MAX; ++i) vm->cls[i].mark = 0u;
    for (uint32_t i = 0u; i < P8_DSTRS_MAX; ++i) vm->dstr_mark[i] = 0u;
    for (uint32_t i = 0u; i < P8_UPVALS_MAX; ++i) if (vm->up_used[i]) vm->up_used[i] = 1u;

    for (uint32_t i = 0u; i < vm->sp && i < P8_STACK_MAX; ++i) p8_gc_mark_val(vm, vm->stack[i]);
    for (uint32_t i = 0u; i < vm->hdr->global_cnt && i < P8_GLOBALS_MAX; ++i) p8_gc_mark_val(vm, vm->globals[i]);
    for (uint32_t i = 0u; i < vm->fp && i < P8_FRAMES_MAX; ++i) {
        if (vm->frames[i].cl_idx != 0xFFFFu) {
            p8_gc_mark_val(vm, p8_val(P8_FUNC, (int32_t)(0x8000u | vm->frames[i].cl_idx)));
        }
    }

    for (uint32_t i = 0u; i < P8_TBLS_MAX; ++i) {
        if (vm->tbls[i].used && !vm->tbls[i].mark) {
            uint16_t e = vm->tbls[i].head;
            while (e != 0xFFFFu && e < P8_ENTRIES_MAX) {
                uint16_t nxt = vm->ents[e].next;
                vm->ents[e].kt = 0xFFu;
                vm->ents[e].next = vm->free_ent;
                vm->free_ent = e;
                if (vm->used_ents > 0u) vm->used_ents--;
                e = nxt;
            }
            vm->tbls[i].used = 0u;
            vm->tbls[i].head = 0xFFFFu;
            vm->tbls[i].arr_len = 0u;
        }
    }
    for (uint32_t i = 0u; i < P8_CLOSURES_MAX; ++i) {
        if (!vm->cls[i].mark) vm->cls[i].func_idx = 0xFFFFu;
    }
    for (uint32_t i = 0u; i < P8_UPVALS_MAX; ++i) {
        if (vm->up_used[i] == 1u) vm->up_used[i] = 0u;
        else if (vm->up_used[i] == 2u) vm->up_used[i] = 1u;
    }
}

static uint16_t p8_alloc_ent(P8VmArena *vm) {
    if (vm->free_ent == 0xFFFFu) {
        p8_gc_collect(vm);
        if (vm->free_ent == 0xFFFFu) return 0xFFFFu;
    }
    uint16_t e = vm->free_ent;
    vm->free_ent = vm->ents[e].next;
    vm->used_ents++;
    return e;
}

static P8Val p8_new_tbl(P8VmArena *vm) {
    for (uint32_t pass = 0u; pass < 2u; ++pass) {
        for (uint32_t i = 0u; i < P8_TBLS_MAX; ++i) {
            if (!vm->tbls[i].used) {
                vm->tbls[i].used = 1u;
                vm->tbls[i].mark = 0u;
                vm->tbls[i].head = 0xFFFFu;
                vm->tbls[i].arr_len = 0u;
                return p8_val(P8_TBL, (int32_t)i);
            }
        }
        if (pass == 0u) p8_gc_collect(vm);
    }
    return p8_nil();
}

static P8Val p8_tbl_get(const P8VmArena *vm, P8Val tbl, P8Val key) {
    if (tbl.t != P8_TBL || (uint32_t)tbl.v >= P8_TBLS_MAX || key.t == P8_NIL) return p8_nil();
    uint16_t e = vm->tbls[(uint32_t)tbl.v].head;
    while (e != 0xFFFFu && e < P8_ENTRIES_MAX) {
        if (p8_val_eq(vm, p8_val(vm->ents[e].kt, vm->ents[e].kv), key)) {
            return p8_val(vm->ents[e].vt, vm->ents[e].vv);
        }
        e = vm->ents[e].next;
    }
    return p8_nil();
}

__attribute__((noinline))
static void p8_tbl_set(P8VmArena *vm, P8Val tbl, P8Val key, P8Val val) {
    if (tbl.t != P8_TBL || (uint32_t)tbl.v >= P8_TBLS_MAX || key.t == P8_NIL) return;
    uint32_t tid = (uint32_t)tbl.v;
    uint16_t prev = 0xFFFFu;
    uint16_t e = vm->tbls[tid].head;
    while (e != 0xFFFFu && e < P8_ENTRIES_MAX) {
        if (p8_val_eq(vm, p8_val(vm->ents[e].kt, vm->ents[e].kv), key)) {
            if (val.t == P8_NIL) {
                /* Delete entry */
                if (prev == 0xFFFFu) vm->tbls[tid].head = vm->ents[e].next;
                else vm->ents[prev].next = vm->ents[e].next;
                vm->ents[e].kt = 0xFFu;
                vm->ents[e].next = vm->free_ent;
                vm->free_ent = e;
                if (vm->used_ents > 0u) vm->used_ents--;
            } else {
                vm->ents[e].vt = val.t;
                vm->ents[e].vv = val.v;
            }
            return;
        }
        prev = e;
        e = vm->ents[e].next;
    }
    if (val.t == P8_NIL) return;
    uint16_t ne = p8_alloc_ent(vm);
    if (ne == 0xFFFFu) return;
    vm->ents[ne].kt = key.t;
    vm->ents[ne].kv = key.v;
    vm->ents[ne].vt = val.t;
    vm->ents[ne].vv = val.v;
    vm->ents[ne].next = vm->tbls[tid].head;
    vm->tbls[tid].head = ne;
    if (key.t == P8_NUM && (key.v & 0xFFFF) == 0 && key.v > 0) {
        uint32_t idx = (uint32_t)(key.v >> 16);
        if (idx > vm->tbls[tid].arr_len) vm->tbls[tid].arr_len = (uint16_t)idx;
    }
}

static uint32_t p8_tbl_len(const P8VmArena *vm, P8Val tbl) {
    if (tbl.t != P8_TBL || (uint32_t)tbl.v >= P8_TBLS_MAX) return 0u;
    uint32_t n = 0u;
    while (p8_tbl_get(vm, tbl, p8_num((int32_t)((n + 1u) << 16))).t != P8_NIL) {
        n++;
        if (n >= 512u) break;
    }
    return n;
}

static P8Val p8_tbl_add(P8VmArena *vm, P8Val tbl, P8Val val) {
    if (tbl.t != P8_TBL || (uint32_t)tbl.v >= P8_TBLS_MAX) return val;
    uint32_t n = p8_tbl_len(vm, tbl);
    p8_tbl_set(vm, tbl, p8_num((int32_t)((n + 1u) << 16)), val);
    return val;
}

static P8Val p8_tbl_del(P8VmArena *vm, P8Val tbl, P8Val val) {
    if (tbl.t != P8_TBL || (uint32_t)tbl.v >= P8_TBLS_MAX) return p8_nil();
    uint32_t n = p8_tbl_len(vm, tbl);
    for (uint32_t i = 1u; i <= n; ++i) {
        P8Val cur = p8_tbl_get(vm, tbl, p8_num((int32_t)(i << 16)));
        if (p8_val_eq(vm, cur, val)) {
            for (uint32_t j = i; j < n; ++j) {
                P8Val nxt = p8_tbl_get(vm, tbl, p8_num((int32_t)((j + 1u) << 16)));
                p8_tbl_set(vm, tbl, p8_num((int32_t)(j << 16)), nxt);
            }
            p8_tbl_set(vm, tbl, p8_num((int32_t)(n << 16)), p8_nil());
            vm->tbls[(uint32_t)tbl.v].arr_len = (uint16_t)(n - 1u);
            return val;
        }
    }
    return p8_nil();
}

static P8Val p8_alloc_dstr(P8VmArena *vm, const char *s, uint32_t len) {
    uint32_t slot = vm->dstr_next;
    vm->dstr_next = (uint8_t)((vm->dstr_next + 1u) % P8_DSTRS_MAX);
    if (len >= P8_DSTR_LEN) len = P8_DSTR_LEN - 1u;
    for (uint32_t i = 0u; i < len; ++i) vm->dstrs[slot][i] = s[i];
    vm->dstrs[slot][len] = '\0';
    return p8_val(P8_DSTR, (int32_t)slot);
}

/* ---- 128 × 128 graphics ---- */
static inline void p8_px_raw(P8VmArena *vm, int32_t x, int32_t y, uint32_t col) {
    x -= vm->cam_x;
    y -= vm->cam_y;
    if (x < vm->clip_x0 || x >= vm->clip_x1 || y < vm->clip_y0 || y >= vm->clip_y1) return;
    if ((uint32_t)x < 128u && (uint32_t)y < 128u) {
        vm->fb[(uint32_t)y * 128u + (uint32_t)x] = p8_rgb565(vm->pal_map[col & 15u]);
    }
}

static void p8_cls_vm(P8VmArena *vm, uint32_t col) {
    uint16_t c565 = p8_rgb565(col & 15u);
    uint16_t *fb = vm->fb;
    for (uint32_t i = 0u; i < 128u * 128u; ++i) fb[i] = c565;
    vm->cur_x = 0; vm->cur_y = 0;
}

__attribute__((noinline))
static void p8_rectfill_vm(P8VmArena *vm, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t col) {
    if (x0 > x1) { int32_t t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int32_t t = y0; y0 = y1; y1 = t; }
    x0 -= vm->cam_x; x1 -= vm->cam_x;
    y0 -= vm->cam_y; y1 -= vm->cam_y;
    if (x0 < vm->clip_x0) x0 = vm->clip_x0;
    if (y0 < vm->clip_y0) y0 = vm->clip_y0;
    if (x1 >= vm->clip_x1) x1 = vm->clip_x1 - 1;
    if (y1 >= vm->clip_y1) y1 = vm->clip_y1 - 1;
    if (x0 > x1 || y0 > y1) return;
    uint16_t c565 = p8_rgb565(vm->pal_map[col & 15u]);
    for (int32_t y = y0; y <= y1; ++y) {
        uint16_t *row = vm->fb + (uint32_t)y * 128u;
        for (int32_t x = x0; x <= x1; ++x) row[(uint32_t)x] = c565;
    }
}

static void p8_rect_vm(P8VmArena *vm, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t col) {
    if (x0 > x1) { int32_t t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int32_t t = y0; y0 = y1; y1 = t; }
    for (int32_t x = x0; x <= x1; ++x) { p8_px_raw(vm, x, y0, col); p8_px_raw(vm, x, y1, col); }
    for (int32_t y = y0; y <= y1; ++y) { p8_px_raw(vm, x0, y, col); p8_px_raw(vm, x1, y, col); }
}

__attribute__((noinline))
static void p8_line_vm(P8VmArena *vm, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t col) {
    uint16_t c565 = p8_rgb565(vm->pal_map[col & 15u]);
    int32_t dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = -((y1 > y0) ? (y1 - y0) : (y0 - y1));
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;
    for (uint32_t guard = 0u; guard < 512u; ++guard) {
        int32_t px = x0 - vm->cam_x, py = y0 - vm->cam_y;
        if (px >= vm->clip_x0 && px < vm->clip_x1 && py >= vm->clip_y0 && py < vm->clip_y1
            && (uint32_t)px < 128u && (uint32_t)py < 128u) {
            vm->fb[(uint32_t)py * 128u + (uint32_t)px] = c565;
        }
        if (x0 == x1 && y0 == y1) break;
        int32_t e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

__attribute__((noinline))
static void p8_circfill_vm(P8VmArena *vm, int32_t cx, int32_t cy, int32_t r, uint32_t col) {
    if (r < 0) return;
    if (r == 0) { p8_px_raw(vm, cx, cy, col); return; }
    int32_t x = r, y = 0, err = 1 - r;
    while (x >= y) {
        p8_rectfill_vm(vm, cx - x, cy + y, cx + x, cy + y, col);
        p8_rectfill_vm(vm, cx - x, cy - y, cx + x, cy - y, col);
        p8_rectfill_vm(vm, cx - y, cy + x, cx + y, cy + x, col);
        p8_rectfill_vm(vm, cx - y, cy - x, cx + y, cy - x, col);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x + 1); }
    }
}

static void p8_circ_vm(P8VmArena *vm, int32_t cx, int32_t cy, int32_t r, uint32_t col) {
    if (r < 0) return;
    int32_t x = r, y = 0, err = 1 - r;
    while (x >= y) {
        p8_px_raw(vm, cx + x, cy + y, col); p8_px_raw(vm, cx - x, cy + y, col);
        p8_px_raw(vm, cx + x, cy - y, col); p8_px_raw(vm, cx - x, cy - y, col);
        p8_px_raw(vm, cx + y, cy + x, col); p8_px_raw(vm, cx - y, cy + x, col);
        p8_px_raw(vm, cx + y, cy - x, col); p8_px_raw(vm, cx - y, cy - x, col);
        y++;
        if (err < 0) err += 2 * y + 1;
        else { x--; err += 2 * (y - x + 1); }
    }
}

static inline uint8_t p8_sget_raw(const P8VmArena *vm, int32_t sx, int32_t sy) {
    if ((uint32_t)sx >= 128u || (uint32_t)sy >= 128u) return 0u;
    uint8_t b = vm->gfx[(uint32_t)sy * 64u + ((uint32_t)sx >> 1)];
    return ((sx & 1) != 0) ? (b >> 4) : (b & 0x0Fu);
}

__attribute__((noinline))
static void p8_spr_vm(P8VmArena *vm, int32_t n, int32_t x, int32_t y, int32_t pw, int32_t ph, uint32_t fx, uint32_t fy) {
    if (n < 0 || n >= 256 || pw <= 0 || ph <= 0) return;
    int32_t sx0 = (n & 15) * 8;
    int32_t sy0 = (n >> 4) * 8;
    for (int32_t dy = 0; dy < ph; ++dy) {
        int32_t s_y = sy0 + (fy ? (ph - 1 - dy) : dy);
        if ((uint32_t)s_y >= 128u) continue;
        int32_t dst_y = y + dy - vm->cam_y;
        if (dst_y < vm->clip_y0 || dst_y >= vm->clip_y1) continue;
        uint16_t *fb_row = vm->fb + (uint32_t)dst_y * 128u;
        const uint8_t *g_row = vm->gfx + (uint32_t)s_y * 64u;
        for (int32_t dx = 0; dx < pw; ++dx) {
            int32_t dst_x = x + dx - vm->cam_x;
            if (dst_x < vm->clip_x0 || dst_x >= vm->clip_x1) continue;
            int32_t s_x = sx0 + (fx ? (pw - 1 - dx) : dx);
            if ((uint32_t)s_x >= 128u) continue;
            uint8_t b = g_row[(uint32_t)s_x >> 1];
            uint8_t col = ((s_x & 1) != 0) ? (b >> 4) : (b & 0x0Fu);
            if (((vm->palt_mask >> col) & 1u) == 0u) {
                fb_row[(uint32_t)dst_x] = p8_rgb565(vm->pal_map[col]);
            }
        }
    }
}

static uint8_t p8_mget_raw(const P8VmArena *vm, int32_t mx, int32_t my) {
    if ((uint32_t)mx >= 128u || (uint32_t)my >= 64u) return 0u;
    for (uint32_t i = 0u; i < P8_MSET_MAX; ++i) {
        if (vm->msets[i].used && vm->msets[i].x == (uint8_t)mx && vm->msets[i].y == (uint8_t)my) {
            return vm->msets[i].tile;
        }
    }
    return vm->map[(uint32_t)my * 128u + (uint32_t)mx];
}

static void p8_mset_raw(P8VmArena *vm, int32_t mx, int32_t my, uint8_t tile) {
    if ((uint32_t)mx >= 128u || (uint32_t)my >= 64u) return;
    for (uint32_t i = 0u; i < P8_MSET_MAX; ++i) {
        if (vm->msets[i].used && vm->msets[i].x == (uint8_t)mx && vm->msets[i].y == (uint8_t)my) {
            vm->msets[i].tile = tile;
            return;
        }
    }
    for (uint32_t i = 0u; i < P8_MSET_MAX; ++i) {
        if (!vm->msets[i].used) {
            vm->msets[i].x = (uint8_t)mx;
            vm->msets[i].y = (uint8_t)my;
            vm->msets[i].tile = tile;
            vm->msets[i].used = 1u;
            return;
        }
    }
}

__attribute__((noinline))
static void p8_map_vm_args(P8VmArena *vm, P8Val *args, uint32_t argc) {
    int32_t cx = (argc >= 1u) ? p8_as_int(args[0]) : 0;
    int32_t cy = (argc >= 2u) ? p8_as_int(args[1]) : 0;
    int32_t sx = (argc >= 3u) ? p8_as_int(args[2]) : 0;
    int32_t sy = (argc >= 4u) ? p8_as_int(args[3]) : 0;
    int32_t cw = (argc >= 5u) ? p8_as_int(args[4]) : 128;
    int32_t ch = (argc >= 6u) ? p8_as_int(args[5]) : 64;
    uint32_t layer = (argc >= 7u) ? (uint32_t)p8_as_int(args[6]) : 0u;
    for (int32_t ty = 0; ty < ch; ++ty) {
        int32_t my = cy + ty;
        if ((uint32_t)my >= 64u) continue;
        int32_t py = sy + ty * 8;
        if (py - vm->cam_y >= 128 || py - vm->cam_y + 8 <= 0) continue;
        for (int32_t tx = 0; tx < cw; ++tx) {
            int32_t mx = cx + tx;
            if ((uint32_t)mx >= 128u) continue;
            int32_t px = sx + tx * 8;
            if (px - vm->cam_x >= 128 || px - vm->cam_x + 8 <= 0) continue;
            uint8_t tile = p8_mget_raw(vm, mx, my);
            if (tile == 0u) continue;
            if (layer != 0u && ((uint32_t)vm->gff[tile] & layer) != layer) continue;
            p8_spr_vm(vm, (int32_t)tile, px, py, 8, 8, 0u, 0u);
        }
    }
}

__attribute__((noinline))
static void p8_print_vm(P8VmArena *vm, const char *s, int32_t x, int32_t y, uint32_t col) {
    int32_t cx = x;
    while (*s != '\0') {
        char ch = *s++;
        if (ch == '\n') { cx = x; y += 6; continue; }
        uint16_t g = eco_glyph_3x5(ch);
        for (uint32_t r = 0u; r < 5u; ++r) {
            for (uint32_t c_i = 0u; c_i < 3u; ++c_i) {
                if ((g & (1u << (14u - (r * 3u + c_i)))) != 0u) {
                    p8_px_raw(vm, cx + (int32_t)c_i, y + (int32_t)r, col);
                }
            }
        }
        cx += 4;
    }
    vm->cur_x = cx;
    vm->cur_y = y + 6;
}

/* ---- VM Execution Engine ---- */
static void p8_vm_run(P8VmArena *vm, uint32_t stop_fp, uint32_t step_budget);

static void p8_vm_call_value(P8VmArena *vm, P8Val fn, uint32_t argc, uint32_t want_res);

__attribute__((noinline))
static P8Val p8_call_builtin(P8VmArena *vm, uint32_t bid, P8Val *args, uint32_t argc) {
    switch (bid) {
        case 0u: /* cls */
            p8_cls_vm(vm, (argc >= 1u) ? (uint32_t)p8_as_int(args[0]) : 0u);
            return p8_nil();
        case 1u: /* pset */
            if (argc >= 2u) {
                if (argc >= 3u) vm->draw_col = (uint8_t)(p8_as_int(args[2]) & 15);
                p8_px_raw(vm, p8_as_int(args[0]), p8_as_int(args[1]), vm->draw_col);
            }
            return p8_nil();
        case 2u: /* pget */
            if (argc >= 2u) {
                int32_t x = p8_as_int(args[0]), y = p8_as_int(args[1]);
                if ((uint32_t)x < 128u && (uint32_t)y < 128u) {
                    return p8_num((int32_t)p8_rgb565_to_col(vm->fb[(uint32_t)y * 128u + (uint32_t)x]) << 16);
                }
            }
            return p8_num(0);
        case 3u: /* line */
            if (argc >= 4u) {
                if (argc >= 5u) vm->draw_col = (uint8_t)(p8_as_int(args[4]) & 15);
                p8_line_vm(vm, p8_as_int(args[0]), p8_as_int(args[1]), p8_as_int(args[2]), p8_as_int(args[3]), vm->draw_col);
            }
            return p8_nil();
        case 4u: /* rect */
            if (argc >= 4u) {
                if (argc >= 5u) vm->draw_col = (uint8_t)(p8_as_int(args[4]) & 15);
                p8_rect_vm(vm, p8_as_int(args[0]), p8_as_int(args[1]), p8_as_int(args[2]), p8_as_int(args[3]), vm->draw_col);
            }
            return p8_nil();
        case 5u: /* rectfill */
            if (argc >= 4u) {
                if (argc >= 5u) vm->draw_col = (uint8_t)(p8_as_int(args[4]) & 15);
                p8_rectfill_vm(vm, p8_as_int(args[0]), p8_as_int(args[1]), p8_as_int(args[2]), p8_as_int(args[3]), vm->draw_col);
            }
            return p8_nil();
        case 6u: /* circ */
            if (argc >= 2u) {
                int32_t r = (argc >= 3u) ? p8_as_int(args[2]) : 4;
                if (argc >= 4u) vm->draw_col = (uint8_t)(p8_as_int(args[3]) & 15);
                p8_circ_vm(vm, p8_as_int(args[0]), p8_as_int(args[1]), r, vm->draw_col);
            }
            return p8_nil();
        case 7u: /* circfill */
            if (argc >= 2u) {
                int32_t r = (argc >= 3u) ? p8_as_int(args[2]) : 4;
                if (argc >= 4u) vm->draw_col = (uint8_t)(p8_as_int(args[3]) & 15);
                p8_circfill_vm(vm, p8_as_int(args[0]), p8_as_int(args[1]), r, vm->draw_col);
            }
            return p8_nil();
        case 8u: case 9u: /* oval / ovalfill */
            if (argc >= 4u) {
                int32_t x0 = p8_as_int(args[0]), y0 = p8_as_int(args[1]);
                int32_t x1 = p8_as_int(args[2]), y1 = p8_as_int(args[3]);
                if (argc >= 5u) vm->draw_col = (uint8_t)(p8_as_int(args[4]) & 15);
                int32_t cx = (x0 + x1) >> 1, cy = (y0 + y1) >> 1;
                int32_t r = ((x1 - x0) > (y1 - y0) ? (x1 - x0) : (y1 - y0)) >> 1;
                if (r < 0) r = -r;
                if (bid == 9u) p8_circfill_vm(vm, cx, cy, r, vm->draw_col);
                else p8_circ_vm(vm, cx, cy, r, vm->draw_col);
            }
            return p8_nil();
        case 10u: /* spr(n, x, y, w=1, h=1, flip_x, flip_y) */
            if (argc >= 3u) {
                int32_t n = p8_as_int(args[0]);
                int32_t x = p8_as_int(args[1]);
                int32_t y = p8_as_int(args[2]);
                int32_t pw = (argc >= 4u && args[3].t == P8_NUM) ? ((args[3].v * 8) >> 16) : 8;
                int32_t ph = (argc >= 5u && args[4].t == P8_NUM) ? ((args[4].v * 8) >> 16) : 8;
                uint32_t fx = (argc >= 6u) ? p8_truthy(args[5]) : 0u;
                uint32_t fy = (argc >= 7u) ? p8_truthy(args[6]) : 0u;
                p8_spr_vm(vm, n, x, y, pw, ph, fx, fy);
            }
            return p8_nil();
        case 11u: /* sspr(sx, sy, sw, sh, dx, dy, [dw, dh, fx, fy]) */
            if (argc >= 6u) {
                int32_t sx = p8_as_int(args[0]), sy = p8_as_int(args[1]);
                int32_t sw = p8_as_int(args[2]), sh = p8_as_int(args[3]);
                int32_t dx = p8_as_int(args[4]), dy = p8_as_int(args[5]);
                int32_t dw = (argc >= 7u && args[6].t == P8_NUM) ? p8_as_int(args[6]) : sw;
                int32_t dh = (argc >= 8u && args[7].t == P8_NUM) ? p8_as_int(args[7]) : sh;
                uint32_t fx = (argc >= 9u) ? p8_truthy(args[8]) : 0u;
                uint32_t fy = (argc >= 10u) ? p8_truthy(args[9]) : 0u;
                if (dw > 0 && dh > 0 && sw > 0 && sh > 0) {
                    for (int32_t y = 0; y < dh; ++y) {
                        int32_t src_y = sy + ((fy ? (dh - 1 - y) : y) * sh) / dh;
                        for (int32_t x = 0; x < dw; ++x) {
                            int32_t src_x = sx + ((fx ? (dw - 1 - x) : x) * sw) / dw;
                            uint8_t col = p8_sget_raw(vm, src_x, src_y);
                            if (((vm->palt_mask >> col) & 1u) == 0u) {
                                p8_px_raw(vm, dx + x, dy + y, col);
                            }
                        }
                    }
                }
            }
            return p8_nil();
        case 12u: /* map(cel_x, cel_y, sx, sy, cel_w, cel_h, layer) */
            p8_map_vm_args(vm, args, argc);
            return p8_nil();
        case 13u: /* mget */
            return p8_num((argc >= 2u) ? ((int32_t)p8_mget_raw(vm, p8_as_int(args[0]), p8_as_int(args[1])) << 16) : 0);
        case 14u: /* mset */
            if (argc >= 3u) p8_mset_raw(vm, p8_as_int(args[0]), p8_as_int(args[1]), (uint8_t)p8_as_int(args[2]));
            return p8_nil();
        case 15u: /* fget(n, [f]) */
            if (argc >= 1u) {
                int32_t n = p8_as_int(args[0]);
                uint8_t fl = ((uint32_t)n < 256u) ? vm->gff[(uint32_t)n] : 0u;
                if (argc >= 2u) {
                    int32_t f = p8_as_int(args[1]);
                    return p8_bool(((uint32_t)f < 8u) && (((fl >> (uint32_t)f) & 1u) != 0u));
                }
                return p8_num((int32_t)fl << 16);
            }
            return p8_bool(0u);
        case 17u: /* sget */
            return p8_num((argc >= 2u) ? ((int32_t)p8_sget_raw(vm, p8_as_int(args[0]), p8_as_int(args[1])) << 16) : 0);
        case 19u: /* print(str, [x, y, col]) */
            if (argc >= 1u) {
                char tmp[16];
                const char *s = p8_get_str(vm, args[0], tmp);
                int32_t x = (argc >= 2u && args[1].t == P8_NUM) ? p8_as_int(args[1]) : vm->cur_x;
                int32_t y = (argc >= 3u && args[2].t == P8_NUM) ? p8_as_int(args[2]) : vm->cur_y;
                if (argc >= 4u && args[3].t == P8_NUM) vm->draw_col = (uint8_t)(p8_as_int(args[3]) & 15);
                else if (argc == 2u && args[1].t == P8_NUM) { vm->draw_col = (uint8_t)(p8_as_int(args[1]) & 15); x = vm->cur_x; }
                p8_print_vm(vm, s, x, y, vm->draw_col);
                return p8_num(vm->cur_x << 16);
            }
            return p8_num(0);
        case 20u: /* cursor */
            vm->cur_x = (argc >= 1u) ? p8_as_int(args[0]) : 0;
            vm->cur_y = (argc >= 2u) ? p8_as_int(args[1]) : 0;
            if (argc >= 3u) vm->draw_col = (uint8_t)(p8_as_int(args[2]) & 15);
            return p8_nil();
        case 21u: /* color */
            vm->draw_col = (argc >= 1u) ? (uint8_t)(p8_as_int(args[0]) & 15) : 6u;
            return p8_nil();
        case 22u: /* camera */
            vm->cam_x = (argc >= 1u) ? p8_as_int(args[0]) : 0;
            vm->cam_y = (argc >= 2u) ? p8_as_int(args[1]) : 0;
            return p8_nil();
        case 23u: /* clip */
            if (argc >= 4u) {
                vm->clip_x0 = p8_as_int(args[0]);
                vm->clip_y0 = p8_as_int(args[1]);
                vm->clip_x1 = vm->clip_x0 + p8_as_int(args[2]);
                vm->clip_y1 = vm->clip_y0 + p8_as_int(args[3]);
                if (vm->clip_x0 < 0) vm->clip_x0 = 0;
                if (vm->clip_y0 < 0) vm->clip_y0 = 0;
                if (vm->clip_x1 > 128) vm->clip_x1 = 128;
                if (vm->clip_y1 > 128) vm->clip_y1 = 128;
            } else {
                vm->clip_x0 = 0; vm->clip_y0 = 0; vm->clip_x1 = 128; vm->clip_y1 = 128;
            }
            return p8_nil();
        case 24u: /* pal */
            if (argc >= 2u && args[0].t == P8_NUM && args[1].t == P8_NUM) {
                vm->pal_map[p8_as_int(args[0]) & 15] = (uint8_t)(p8_as_int(args[1]) & 15);
            } else {
                for (uint32_t i = 0u; i < 16u; ++i) vm->pal_map[i] = (uint8_t)i;
                vm->palt_mask = 1u;
            }
            return p8_nil();
        case 25u: /* palt */
            if (argc >= 2u) {
                uint32_t col = (uint32_t)p8_as_int(args[0]) & 15u;
                if (p8_truthy(args[1])) vm->palt_mask |= (uint16_t)(1u << col);
                else vm->palt_mask &= (uint16_t)~(1u << col);
            } else if (argc == 1u && args[0].t == P8_NUM) {
                vm->palt_mask = (uint16_t)p8_as_int(args[0]);
            } else {
                vm->palt_mask = 1u;
            }
            return p8_nil();
        case 28u: /* btn([i]) */
            if (argc == 0u) return p8_num((int32_t)vm->btn_cur << 16);
            {
                int32_t bi = p8_as_int(args[0]);
                return p8_bool(((uint32_t)bi < 6u) && (((vm->btn_cur >> (uint32_t)bi) & 1u) != 0u));
            }
        case 29u: /* btnp([i]) */
            {
                uint8_t pressed = (uint8_t)(vm->btn_cur & (uint8_t)(~vm->btn_prev));
                if (argc == 0u) return p8_num((int32_t)pressed << 16);
                int32_t bi = p8_as_int(args[0]);
                return p8_bool(((uint32_t)bi < 6u) && (((pressed >> (uint32_t)bi) & 1u) != 0u));
            }
        case 32u: /* flr */
            return p8_num((argc >= 1u) ? (p8_as_num(args[0]) & (int32_t)0xFFFF0000u) : 0);
        case 33u: /* ceil */
            if (argc >= 1u) {
                int32_t v = p8_as_num(args[0]);
                return p8_num(((v & 0xFFFF) != 0) ? ((v & (int32_t)0xFFFF0000u) + 65536) : v);
            }
            return p8_num(0);
        case 34u: /* abs */
            if (argc >= 1u) { int32_t v = p8_as_num(args[0]); return p8_num(v < 0 ? -v : v); }
            return p8_num(0);
        case 35u: /* sgn */
            if (argc >= 1u) { return p8_num((p8_as_num(args[0]) < 0) ? -65536 : 65536); }
            return p8_num(65536);
        case 36u: /* min */
            if (argc >= 2u) { int32_t a = p8_as_num(args[0]), b = p8_as_num(args[1]); return p8_num(a < b ? a : b); }
            return (argc >= 1u) ? args[0] : p8_num(0);
        case 37u: /* max */
            if (argc >= 2u) { int32_t a = p8_as_num(args[0]), b = p8_as_num(args[1]); return p8_num(a > b ? a : b); }
            return (argc >= 1u) ? args[0] : p8_num(0);
        case 38u: /* mid */
            if (argc >= 3u) {
                int32_t a = p8_as_num(args[0]), b = p8_as_num(args[1]), c = p8_as_num(args[2]);
                if (a > b) { int32_t t = a; a = b; b = t; }
                if (b > c) { int32_t t = b; b = c; c = t; }
                if (a > b) { b = a; }
                return p8_num(b);
            }
            return p8_num(0);
        case 39u: /* rnd */
            vm->rng = vm->rng * 1664525u + 1013904223u;
            if (argc == 0u || args[0].t == P8_NIL) {
                return p8_num((int32_t)((vm->rng >> 16) & 0xFFFFu));
            }
            if (args[0].t == P8_TBL) {
                uint32_t n = p8_tbl_len(vm, args[0]);
                if (n == 0u) return p8_nil();
                uint32_t idx = ((vm->rng >> 16) % n) + 1u;
                return p8_tbl_get(vm, args[0], p8_num((int32_t)(idx << 16)));
            }
            {
                int32_t lim = p8_as_num(args[0]);
                if (lim <= 0) return p8_num(0);
                uint64_t r = ((uint64_t)((vm->rng >> 8) & 0xFFFFFFu) * (uint64_t)(uint32_t)lim) >> 24;
                return p8_num((int32_t)r);
            }
        case 40u: /* srand */
            vm->rng = (argc >= 1u) ? ((uint32_t)p8_as_num(args[0]) ^ 0xA5A55A5Au) : 0xC051C7A1u;
            return p8_nil();
        case 41u: /* sin */
            return p8_num((argc >= 1u) ? p8_sin_q16(p8_as_num(args[0])) : 0);
        case 42u: /* cos */
            return p8_num((argc >= 1u) ? p8_cos_q16(p8_as_num(args[0])) : 65536);
        case 43u: /* atan2 */
            return p8_num((argc >= 2u) ? p8_atan2_q16(p8_as_num(args[0]), p8_as_num(args[1])) : 0);
        case 44u: /* sqrt */
            return p8_num((argc >= 1u) ? p8_sqrt_q16(p8_as_num(args[0])) : 0);
        case 45u: /* band */ return p8_num((argc >= 2u) ? (p8_as_num(args[0]) & p8_as_num(args[1])) : 0);
        case 46u: /* bor  */ return p8_num((argc >= 2u) ? (p8_as_num(args[0]) | p8_as_num(args[1])) : 0);
        case 47u: /* bxor */ return p8_num((argc >= 2u) ? (p8_as_num(args[0]) ^ p8_as_num(args[1])) : 0);
        case 48u: /* bnot */ return p8_num((argc >= 1u) ? ~p8_as_num(args[0]) : -1);
        case 49u: /* shl  */ return p8_num((argc >= 2u) ? (p8_as_num(args[0]) << (p8_as_int(args[1]) & 31)) : 0);
        case 50u: /* shr  */ return p8_num((argc >= 2u) ? (p8_as_num(args[0]) >> (p8_as_int(args[1]) & 31)) : 0);
        case 51u: /* lshr */ return p8_num((argc >= 2u) ? (int32_t)((uint32_t)p8_as_num(args[0]) >> (p8_as_int(args[1]) & 31)) : 0);
        case 52u: /* add(t, v) */
            if (argc >= 2u) return p8_tbl_add(vm, args[0], args[1]);
            return p8_nil();
        case 53u: /* del(t, v) */
            if (argc >= 2u) return p8_tbl_del(vm, args[0], args[1]);
            return p8_nil();
        case 54u: /* deli(t, [i]) */
            if (argc >= 1u && args[0].t == P8_TBL) {
                uint32_t n = p8_tbl_len(vm, args[0]);
                if (n == 0u) return p8_nil();
                uint32_t idx = (argc >= 2u) ? (uint32_t)p8_as_int(args[1]) : n;
                if (idx < 1u || idx > n) return p8_nil();
                P8Val old = p8_tbl_get(vm, args[0], p8_num((int32_t)(idx << 16)));
                for (uint32_t j = idx; j < n; ++j) {
                    p8_tbl_set(vm, args[0], p8_num((int32_t)(j << 16)), p8_tbl_get(vm, args[0], p8_num((int32_t)((j + 1u) << 16))));
                }
                p8_tbl_set(vm, args[0], p8_num((int32_t)(n << 16)), p8_nil());
                return old;
            }
            return p8_nil();
        case 55u: /* count(t) */
            return p8_num((argc >= 1u) ? ((int32_t)p8_tbl_len(vm, args[0]) << 16) : 0);
        case 56u: /* foreach(t, fn) — exact PICO-8 safe-delete-during-iteration semantics! */
            if (argc >= 2u && args[0].t == P8_TBL && (args[1].t == P8_FUNC || args[1].t == P8_BUILT)) {
                P8Val tbl = args[0];
                P8Val fn = args[1];
                uint32_t i = 1u;
                for (uint32_t guard = 0u; guard < 256u; ++guard) {
                    P8Val elem = p8_tbl_get(vm, tbl, p8_num((int32_t)(i << 16)));
                    if (elem.t == P8_NIL) break;
                    uint32_t saved_fp = vm->fp;
                    if (vm->sp + 2u >= P8_STACK_MAX) break;
                    vm->stack[vm->sp++] = elem;
                    p8_vm_call_value(vm, fn, 1u, 0u);
                    if (vm->fp > saved_fp) {
                        if (vm->callback_depth >= 4u) { vm->halted = 1; break; }
                        ++vm->callback_depth;
                        p8_vm_run(vm, saved_fp, 40000u);
                        --vm->callback_depth;
                        if (vm->halted) break;
                    }
                    /* If fn deleted elem from tbl, t[i] is now the next element so don't increment i! */
                    P8Val after = p8_tbl_get(vm, tbl, p8_num((int32_t)(i << 16)));
                    if (p8_val_eq(vm, after, elem)) i++;
                }
            }
            return p8_nil();
        case 57u: /* sub(s, i, [j]) */
            if (argc >= 2u) {
                char tmp[16];
                const char *s = p8_get_str(vm, args[0], tmp);
                int32_t slen = 0;
                while (s[slen] != '\0') slen++;
                int32_t i1 = p8_as_int(args[1]);
                int32_t i2 = (argc >= 3u) ? p8_as_int(args[2]) : slen;
                if (i1 < 0) i1 = slen + i1 + 1;
                if (i2 < 0) i2 = slen + i2 + 1;
                if (i1 < 1) i1 = 1;
                if (i2 > slen) i2 = slen;
                if (i1 > i2) return p8_alloc_dstr(vm, "", 0u);
                return p8_alloc_dstr(vm, s + (i1 - 1), (uint32_t)(i2 - i1 + 1));
            }
            return p8_alloc_dstr(vm, "", 0u);
        case 58u: /* tostr */
            if (argc >= 1u) {
                char tmp[16];
                const char *s = p8_get_str(vm, args[0], tmp);
                uint32_t n = 0u;
                while (s[n] != '\0') n++;
                return p8_alloc_dstr(vm, s, n);
            }
            return p8_alloc_dstr(vm, "", 0u);
        case 62u: /* time / t */
            return p8_num((int32_t)((vm->frame_cnt * 65536u) / 30u));
        default:
            return p8_nil();
    }
}

static void p8_vm_call_value(P8VmArena *vm, P8Val fn, uint32_t argc, uint32_t want_res) {
    if (fn.t == P8_BUILT) {
        P8Val args[10];
        uint32_t n = (argc > 10u) ? 10u : argc;
        uint32_t base = (vm->sp >= argc) ? (vm->sp - argc) : 0u;
        for (uint32_t i = 0u; i < n; ++i) args[i] = vm->stack[base + i];
        vm->sp = (uint16_t)base;
        P8Val res = p8_call_builtin(vm, (uint32_t)fn.v, args, n);
        if (want_res && vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = res;
        return;
    }
    if (fn.t != P8_FUNC || vm->fp >= P8_FRAMES_MAX) {
        if (vm->sp >= argc) vm->sp -= (uint16_t)argc;
        if (want_res && vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_nil();
        return;
    }
    uint16_t cl_idx = 0xFFFFu;
    uint16_t fidx = (uint16_t)fn.v;
    if ((fidx & 0x8000u) != 0u) {
        cl_idx = (uint16_t)(fidx & 0x7FFFu);
        if (cl_idx >= P8_CLOSURES_MAX || vm->cls[cl_idx].func_idx >= vm->hdr->func_cnt) {
            if (vm->sp >= argc) vm->sp -= (uint16_t)argc;
            if (want_res && vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_nil();
            return;
        }
        fidx = vm->cls[cl_idx].func_idx;
    }
    if (fidx >= vm->hdr->func_cnt) {
        if (vm->sp >= argc) vm->sp -= (uint16_t)argc;
        if (want_res && vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_nil();
        return;
    }
    const P8FuncMeta *fm = &vm->funcs[fidx];
    uint16_t bp = (vm->sp >= argc) ? (uint16_t)(vm->sp - argc) : 0u;
    uint32_t nl = fm->n_locals;
    if (nl < fm->n_params) nl = fm->n_params;
    if (bp + nl > P8_STACK_MAX) { vm->halted = 1; return; }
    /* Pad missing params/locals with nil */
    for (uint32_t i = argc; i < nl; ++i) {
        if (bp + i < P8_STACK_MAX) vm->stack[bp + i] = p8_nil();
    }
    vm->sp = (uint16_t)((bp + nl < P8_STACK_MAX) ? (bp + nl) : P8_STACK_MAX);
    P8Frame *fr = &vm->frames[vm->fp++];
    fr->func_idx = fidx;
    fr->cl_idx = cl_idx;
    fr->pc = fm->code_off;
    fr->bp = bp;
    fr->want_res = (uint8_t)want_res;
    fr->n_locals = (uint8_t)nl;
}

__attribute__((noinline))
static void p8_vm_run(P8VmArena *vm, uint32_t stop_fp, uint32_t step_budget) {
    const uint8_t *code = vm->code;
    uint32_t code_len = vm->hdr->code_len;
    while (!vm->halted && vm->fp > stop_fp && step_budget-- > 0u) {
        P8Frame *fr = &vm->frames[vm->fp - 1u];
        if (fr->pc >= code_len) { vm->fp--; continue; }
        uint8_t op = code[fr->pc++];
        switch (op) {
            case 0x00u: break;
            case 0x01u: if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_nil(); break;
            case 0x02u: if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_bool(1u); break;
            case 0x03u: if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_bool(0u); break;
            case 0x04u: {
                uint16_t id = (uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8);
                fr->pc += 2u;
                int32_t v = (id < vm->hdr->const_num_cnt) ? vm->nums[id] : 0;
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_num(v);
                break;
            }
            case 0x05u: {
                uint16_t id = (uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8);
                fr->pc += 2u;
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_val(P8_FSTR, (int32_t)id);
                break;
            }
            case 0x06u: {
                uint16_t id = (uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8);
                fr->pc += 2u;
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_val(P8_FUNC, (int32_t)id);
                break;
            }
            case 0x07u: { /* OP_CLOSURE */
                uint16_t fidx = (uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8);
                uint8_t nup = code[fr->pc + 2u];
                fr->pc += 3u;
                uint16_t ci = 0xFFFFu;
                for (uint32_t pass = 0u; pass < 2u && ci == 0xFFFFu; ++pass) {
                    for (uint32_t i = 0u; i < P8_CLOSURES_MAX; ++i) {
                        if (vm->cls[i].func_idx == 0xFFFFu) { ci = (uint16_t)i; break; }
                    }
                    if (ci == 0xFFFFu && pass == 0u) p8_gc_collect(vm);
                }
                if (ci != 0xFFFFu) {
                    vm->cls[ci].func_idx = fidx;
                    vm->cls[ci].n_up = 0u;
                    vm->cls[ci].mark = 0u;
                    /* Push closure onto stack FIRST so GC automatically roots it and its partial upvals! */
                    if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_val(P8_FUNC, (int32_t)(0x8000u | ci));
                    for (uint32_t u = 0u; u < nup; ++u) {
                        uint8_t is_loc = code[fr->pc++];
                        uint8_t idx = code[fr->pc++];
                        if (u >= 6u) continue;
                        if (is_loc) {
                            uint16_t ui = 0xFFFFu;
                            for (uint32_t pass = 0u; pass < 2u && ui == 0xFFFFu; ++pass) {
                                for (uint32_t k = 0u; k < P8_UPVALS_MAX; ++k) {
                                    if (!vm->up_used[k]) { ui = (uint16_t)k; vm->up_used[k] = 1u; break; }
                                }
                                if (ui == 0xFFFFu && pass == 0u) {
                                    p8_gc_collect(vm);
                                }
                            }
                            if (ui == 0xFFFFu) ui = 0u;
                            vm->upvals[ui] = (fr->bp + idx < P8_STACK_MAX) ? vm->stack[fr->bp + idx] : p8_nil();
                            vm->cls[ci].up_idx[u] = ui;
                        } else if (fr->cl_idx != 0xFFFFu && idx < 6u) {
                            vm->cls[ci].up_idx[u] = vm->cls[fr->cl_idx].up_idx[idx];
                        } else {
                            vm->cls[ci].up_idx[u] = 0u;
                        }
                        vm->cls[ci].n_up = (uint8_t)(u + 1u);
                    }
                } else {
                    fr->pc += (uint32_t)nup * 2u;
                    if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_val(P8_FUNC, (int32_t)fidx);
                }
                break;
            }
            case 0x08u: {
                uint8_t bid = code[fr->pc++];
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_val(P8_BUILT, (int32_t)bid);
                break;
            }
            case 0x09u: if (vm->sp > fr->bp) vm->sp--; break;
            case 0x0Au: if (vm->sp > 0u && vm->sp < P8_STACK_MAX) { P8Val t = vm->stack[vm->sp - 1u]; vm->stack[vm->sp++] = t; } break;
            case 0x0Bu: if (vm->sp >= 2u) { P8Val a = vm->stack[vm->sp - 1u]; vm->stack[vm->sp - 1u] = vm->stack[vm->sp - 2u]; vm->stack[vm->sp - 2u] = a; } break;
            case 0x10u: {
                uint8_t s = code[fr->pc++];
                P8Val v = (fr->bp + s < P8_STACK_MAX) ? vm->stack[fr->bp + s] : p8_nil();
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = v;
                break;
            }
            case 0x11u: {
                uint8_t s = code[fr->pc++];
                P8Val v = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                if (fr->bp + s < P8_STACK_MAX) vm->stack[fr->bp + s] = v;
                break;
            }
            case 0x12u: {
                uint8_t g = code[fr->pc++];
                P8Val v = (g < P8_GLOBALS_MAX) ? vm->globals[g] : p8_nil();
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = v;
                break;
            }
            case 0x13u: {
                uint8_t g = code[fr->pc++];
                P8Val v = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                if (g < P8_GLOBALS_MAX) vm->globals[g] = v;
                break;
            }
            case 0x14u: {
                uint8_t u = code[fr->pc++];
                P8Val v = p8_nil();
                if (fr->cl_idx != 0xFFFFu && u < 6u) v = vm->upvals[vm->cls[fr->cl_idx].up_idx[u]];
                if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = v;
                break;
            }
            case 0x15u: {
                uint8_t u = code[fr->pc++];
                P8Val v = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                if (fr->cl_idx != 0xFFFFu && u < 6u) vm->upvals[vm->cls[fr->cl_idx].up_idx[u]] = v;
                break;
            }
            case 0x18u: if (vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = p8_new_tbl(vm); break;
            case 0x19u: if (vm->sp >= 2u) { P8Val k = vm->stack[--vm->sp]; P8Val t = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_tbl_get(vm, t, k); } break;
            case 0x1Au: if (vm->sp >= 3u) { P8Val v = vm->stack[--vm->sp]; P8Val k = vm->stack[--vm->sp]; P8Val t = vm->stack[--vm->sp]; p8_tbl_set(vm, t, k, v); } break;
            case 0x1Bu: if (vm->sp >= 2u) { P8Val v = vm->stack[--vm->sp]; p8_tbl_add(vm, vm->stack[vm->sp - 1u], v); } break;
            case 0x1Cu: if (vm->sp >= 3u) { P8Val v = vm->stack[--vm->sp]; P8Val k = vm->stack[--vm->sp]; p8_tbl_set(vm, vm->stack[vm->sp - 1u], k, v); } break;
            case 0x20u: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_num(p8_as_num(a) + p8_as_num(b)); } break;
            case 0x21u: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_num(p8_as_num(a) - p8_as_num(b)); } break;
            case 0x22u: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_num(p8_mul_q16(p8_as_num(a), p8_as_num(b))); } break;
            case 0x23u: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_num(p8_div_q16(p8_as_num(a), p8_as_num(b))); } break;
            case 0x24u: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_num(p8_div_q16(p8_as_num(a), p8_as_num(b)) & (int32_t)0xFFFF0000u); } break;
            case 0x25u: if (vm->sp >= 2u) {
                int32_t b = p8_as_num(vm->stack[--vm->sp]);
                int32_t a = p8_as_num(vm->stack[--vm->sp]);
                int32_t r = 0;
                if (b != 0) {
                    int32_t q = p8_div_q16(a, b) & (int32_t)0xFFFF0000u;
                    r = a - p8_mul_q16(q, b);
                }
                vm->stack[vm->sp++] = p8_num(r);
                break;
            }
            case 0x26u: if (vm->sp >= 2u) {
                int32_t e = p8_as_int(vm->stack[--vm->sp]);
                int32_t a = p8_as_num(vm->stack[--vm->sp]);
                int32_t r = 65536;
                if (e > 0 && e <= 16) { for (int32_t k = 0; k < e; ++k) r = p8_mul_q16(r, a); }
                vm->stack[vm->sp++] = p8_num(r);
                break;
            }
            case 0x27u: if (vm->sp >= 1u) { vm->stack[vm->sp - 1u] = p8_num(-p8_as_num(vm->stack[vm->sp - 1u])); } break;
            case 0x28u: if (vm->sp >= 1u) { vm->stack[vm->sp - 1u] = p8_bool(!p8_truthy(vm->stack[vm->sp - 1u])); } break;
            case 0x29u: if (vm->sp >= 1u) {
                P8Val a = vm->stack[vm->sp - 1u];
                uint32_t len = 0u;
                if (a.t == P8_TBL) len = p8_tbl_len(vm, a);
                else if (a.t == P8_FSTR || a.t == P8_DSTR) {
                    char tmp[16]; const char *s = p8_get_str(vm, a, tmp);
                    while (s[len] != '\0') len++;
                }
                vm->stack[vm->sp - 1u] = p8_num((int32_t)len << 16);
                break;
            }
            case 0x2Au: if (vm->sp >= 2u) {
                P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp];
                char t1[16], t2[16], buf[P8_DSTR_LEN];
                const char *s1 = p8_get_str(vm, a, t1);
                const char *s2 = p8_get_str(vm, b, t2);
                uint32_t p = 0u;
                while (*s1 != '\0' && p + 1u < P8_DSTR_LEN) buf[p++] = *s1++;
                while (*s2 != '\0' && p + 1u < P8_DSTR_LEN) buf[p++] = *s2++;
                vm->stack[vm->sp++] = p8_alloc_dstr(vm, buf, p);
                break;
            }
            case 0x2Bu: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_bool(p8_val_eq(vm, a, b)); } break;
            case 0x2Cu: if (vm->sp >= 2u) { P8Val b = vm->stack[--vm->sp]; P8Val a = vm->stack[--vm->sp]; vm->stack[vm->sp++] = p8_bool(!p8_val_eq(vm, a, b)); } break;
            case 0x2Du: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_bool(a < b); } break;
            case 0x2Eu: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_bool(a <= b); } break;
            case 0x2Fu: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_bool(a > b); } break;
            case 0x30u: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_bool(a >= b); } break;
            case 0x31u: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_num(a & b); } break;
            case 0x32u: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_num(a | b); } break;
            case 0x33u: if (vm->sp >= 2u) { int32_t b = p8_as_num(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_num(a ^ b); } break;
            case 0x34u: if (vm->sp >= 1u) { vm->stack[vm->sp - 1u] = p8_num(~p8_as_num(vm->stack[vm->sp - 1u])); } break;
            case 0x35u: if (vm->sp >= 2u) { int32_t b = p8_as_int(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_num(a << (b & 31)); } break;
            case 0x36u: if (vm->sp >= 2u) { int32_t b = p8_as_int(vm->stack[--vm->sp]); int32_t a = p8_as_num(vm->stack[--vm->sp]); vm->stack[vm->sp++] = p8_num(a >> (b & 31)); } break;
            case 0x40u: {
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc = (uint32_t)((int32_t)fr->pc + 2 + (int32_t)rel);
                break;
            }
            case 0x41u: {
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                P8Val c = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                if (!p8_truthy(c)) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                break;
            }
            case 0x42u: {
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                P8Val c = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                if (p8_truthy(c)) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                break;
            }
            case 0x43u: { /* OP_AND */
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                if (vm->sp > 0u && !p8_truthy(vm->stack[vm->sp - 1u])) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                else if (vm->sp > 0u) vm->sp--;
                break;
            }
            case 0x44u: { /* OP_OR */
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                if (vm->sp > 0u && p8_truthy(vm->stack[vm->sp - 1u])) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                else if (vm->sp > 0u) vm->sp--;
                break;
            }
            case 0x48u: { /* OP_CALL */
                uint8_t argc = code[fr->pc++];
                uint8_t want = code[fr->pc++];
                if (vm->sp > argc) {
                    uint16_t fn_pos = (uint16_t)(vm->sp - argc - 1u);
                    P8Val fn = vm->stack[fn_pos];
                    /* Shift args down 1 slot over fn */
                    for (uint32_t i = 0u; i < argc; ++i) vm->stack[fn_pos + i] = vm->stack[fn_pos + i + 1u];
                    vm->sp--;
                    p8_vm_call_value(vm, fn, argc, want);
                }
                break;
            }
            case 0x49u: { /* OP_RET */
                uint8_t has_v = code[fr->pc++];
                P8Val rv = (has_v && vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                uint16_t bp = fr->bp;
                uint8_t want = fr->want_res;
                vm->fp--;
                vm->sp = bp;
                if (want && vm->sp < P8_STACK_MAX) vm->stack[vm->sp++] = rv;
                break;
            }
            case 0x4Au: { /* OP_FORPREP */
                uint8_t slot = code[fr->pc++];
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                P8Val stp = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_num(65536);
                P8Val lim = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_num(0);
                P8Val ini = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_num(0);
                if (fr->bp + slot + 2u < P8_STACK_MAX) {
                    vm->stack[fr->bp + slot]      = ini;
                    vm->stack[fr->bp + slot + 1u] = lim;
                    vm->stack[fr->bp + slot + 2u] = stp;
                }
                int32_t s = p8_as_num(stp);
                int32_t a = p8_as_num(ini), b = p8_as_num(lim);
                if ((s >= 0 && a > b) || (s < 0 && a < b)) {
                    fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                }
                break;
            }
            case 0x4Bu: { /* OP_FORLOOP */
                uint8_t slot = code[fr->pc++];
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                if (fr->bp + slot + 2u < P8_STACK_MAX) {
                    int32_t cur = p8_as_num(vm->stack[fr->bp + slot]);
                    int32_t lim = p8_as_num(vm->stack[fr->bp + slot + 1u]);
                    int32_t stp = p8_as_num(vm->stack[fr->bp + slot + 2u]);
                    cur += stp;
                    vm->stack[fr->bp + slot] = p8_num(cur);
                    if ((stp >= 0 && cur <= lim) || (stp < 0 && cur >= lim)) {
                        fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                    }
                }
                break;
            }
            case 0x4Cu: { /* OP_ALLPREP */
                uint8_t slot = code[fr->pc++];
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                P8Val t = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                P8Val first = p8_tbl_get(vm, t, p8_num(65536));
                if (fr->bp + slot + 2u < P8_STACK_MAX) {
                    vm->stack[fr->bp + slot]      = t;
                    vm->stack[fr->bp + slot + 1u] = p8_num(65536);
                    vm->stack[fr->bp + slot + 2u] = first;
                }
                if (first.t == P8_NIL) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                break;
            }
            case 0x4Du: { /* OP_ALLLOOP */
                uint8_t slot = code[fr->pc++];
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                if (fr->bp + slot + 2u < P8_STACK_MAX) {
                    P8Val t = vm->stack[fr->bp + slot];
                    int32_t idx = p8_as_num(vm->stack[fr->bp + slot + 1u]);
                    P8Val prev = vm->stack[fr->bp + slot + 2u];
                    P8Val check = p8_tbl_get(vm, t, p8_num(idx));
                    if (p8_val_eq(vm, check, prev)) idx += 65536;
                    P8Val nxt = p8_tbl_get(vm, t, p8_num(idx));
                    vm->stack[fr->bp + slot + 1u] = p8_num(idx);
                    vm->stack[fr->bp + slot + 2u] = nxt;
                    if (nxt.t != P8_NIL) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                }
                break;
            }
            case 0x4Eu: { /* OP_PAIRS_PREP */
                uint8_t slot = code[fr->pc++];
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                P8Val t = (vm->sp > 0u) ? vm->stack[--vm->sp] : p8_nil();
                uint16_t e = (t.t == P8_TBL && (uint32_t)t.v < P8_TBLS_MAX) ? vm->tbls[(uint32_t)t.v].head : 0xFFFFu;
                if (fr->bp + slot + 3u < P8_STACK_MAX) {
                    vm->stack[fr->bp + slot] = t;
                    vm->stack[fr->bp + slot + 1u] = p8_num((int32_t)e);
                    if (e != 0xFFFFu) {
                        vm->stack[fr->bp + slot + 2u] = p8_val(vm->ents[e].kt, vm->ents[e].kv);
                        vm->stack[fr->bp + slot + 3u] = p8_val(vm->ents[e].vt, vm->ents[e].vv);
                    }
                }
                if (e == 0xFFFFu) fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                break;
            }
            case 0x4Fu: { /* OP_PAIRS_LOOP */
                uint8_t slot = code[fr->pc++];
                int16_t rel = (int16_t)((uint16_t)code[fr->pc] | ((uint16_t)code[fr->pc + 1u] << 8));
                fr->pc += 2u;
                if (fr->bp + slot + 3u < P8_STACK_MAX) {
                    uint16_t e = (uint16_t)vm->stack[fr->bp + slot + 1u].v;
                    e = (e < P8_ENTRIES_MAX) ? vm->ents[e].next : 0xFFFFu;
                    vm->stack[fr->bp + slot + 1u] = p8_num((int32_t)e);
                    if (e != 0xFFFFu) {
                        vm->stack[fr->bp + slot + 2u] = p8_val(vm->ents[e].kt, vm->ents[e].kv);
                        vm->stack[fr->bp + slot + 3u] = p8_val(vm->ents[e].vt, vm->ents[e].vv);
                        fr->pc = (uint32_t)((int32_t)fr->pc + (int32_t)rel);
                    }
                }
                break;
            }
            default:
                vm->fp--;
                break;
        }
    }
    /* Never start a draw or another update atop an unfinished VM call. */
    if (vm->fp > stop_fp) vm->halted = 1;
}

__attribute__((noinline))
static uint32_t p8_vm_load_cart(P8VmArena *vm, const uint8_t *cart_ptr, uint16_t *fb) {
    uint8_t *raw = (uint8_t *)vm;
    for (uint32_t i = 0u; i < sizeof(P8VmArena); ++i) raw[i] = 0u;
    const P8CartHdr *h = (const P8CartHdr *)cart_ptr;
    if (h->magic != P8_CART_MAGIC_U32) return 0u;

    vm->cart = cart_ptr;
    vm->hdr = h;
    vm->gfx = cart_ptr + h->off_gfx;
    vm->map = cart_ptr + h->off_map;
    vm->gff = cart_ptr + h->off_gff;
    vm->nums = (const int32_t *)(cart_ptr + h->off_nums);
    vm->str_offs = (const uint32_t *)(cart_ptr + h->off_str_offs);
    vm->strs = (const char *)(cart_ptr + h->off_strs);
    vm->funcs = (const P8FuncMeta *)(cart_ptr + h->off_funcs);
    vm->code = cart_ptr + h->off_code;
    vm->fb = fb;

    vm->clip_x0 = 0; vm->clip_y0 = 0; vm->clip_x1 = 128; vm->clip_y1 = 128;
    vm->draw_col = 7u;
    for (uint32_t i = 0u; i < 16u; ++i) vm->pal_map[i] = (uint8_t)i;
    vm->palt_mask = 1u;
    vm->rng = 0xC051C7A1u;

    /* Initialize free entry list */
    vm->free_ent = 0u;
    for (uint32_t i = 0u; i < P8_ENTRIES_MAX; ++i) {
        vm->ents[i].kt = 0xFFu;
        vm->ents[i].next = (i + 1u < P8_ENTRIES_MAX) ? (uint16_t)(i + 1u) : 0xFFFFu;
    }
    for (uint32_t i = 0u; i < P8_CLOSURES_MAX; ++i) vm->cls[i].func_idx = 0xFFFFu;

    /* Execute top-level chunk (func 0) */
    p8_vm_call_value(vm, p8_val(P8_FUNC, 0), 0u, 0u);
    p8_vm_run(vm, 0u, 150000u);

    /* Execute _init() if defined */
    if (!vm->halted && h->init_fn != 0xFFFFu) {
        p8_vm_call_value(vm, p8_val(P8_FUNC, (int32_t)h->init_fn), 0u, 0u);
        p8_vm_run(vm, 0u, 150000u);
    }
    return !vm->halted;
}

static void p8_vm_update(P8VmArena *vm, uint16_t *fb, uint8_t btn_mask) {
    vm->fb = fb;
    vm->btn_prev = vm->btn_cur;
    vm->btn_cur = btn_mask;
    vm->frame_cnt++;

    if (vm->hdr->update_fn != 0xFFFFu) {
        p8_vm_call_value(vm, p8_val(P8_FUNC, (int32_t)vm->hdr->update_fn), 0u, 0u);
        p8_vm_run(vm, 0u, 600000u);
    }
}

__attribute__((noinline))
static void p8_vm_tick_and_draw(P8VmArena *vm, uint16_t *fb, uint8_t btn_mask) {
    if (vm->halted) return;
    p8_vm_update(vm, fb, btn_mask);
    if (vm->halted) return;
    if (vm->hdr->draw_fn != 0xFFFFu) {
        p8_vm_call_value(vm, p8_val(P8_FUNC, (int32_t)vm->hdr->draw_fn), 0u, 0u);
        p8_vm_run(vm, 0u, 300000u);
    }
    if (!vm->halted && vm->used_ents > (P8_ENTRIES_MAX - 96u)) {
        p8_gc_collect(vm);
    }
}

#ifndef P8_HOST_TEST
/* ============================================================================
 * TAMAGOTCHI PARADISE SPLORE MULTI-CART LAUNCHER + HARDWARE CONTROL MAPPER
 * ============================================================================ */
typedef struct {
    uint32_t vm_ptr;        /* owned PICO-8 virtual machine allocation */
    uint8_t  mode;          /* 0 = SPLORE, 1 = RUNNING CART, 2 = PAUSE MENU */
    uint8_t  sel_cart;
    uint8_t  pause_sel;
    uint8_t  ctrl_mode;     /* 0 = platform, 1 = D-pad, 2 = cart */
    uint8_t  last_detent;
    int8_t   dial_dir;      /* -1 left, 0 none, +1 right */
    uint8_t  dial_hold;     /* frames to hold L/R momentum per detent */
    uint8_t  btn_latch;     /* live PICO-8 button mask */
    uint8_t  first_cart;    /* top of the four-row launcher window */
    uint16_t prev_p0;
    uint16_t frame;
    uint8_t controls[7]; /* two dial directions, A, B, click, A+B, hold frames */
    uint8_t show_fps;
    uint8_t skip_draw;
    uint8_t reverse;
    uint8_t short_turn;
} Pico8ShellState;

_Static_assert(sizeof(Pico8ShellState) <= 80u, "Pico8ShellState must fit in EcoScratch.app_buf");

static inline Pico8ShellState *p8_shell(const EcoConfig *c) {
    return (Pico8ShellState *)(uintptr_t)&eco_scratch(c)->app_buf[0];
}

static const P8BankHdr *p8_get_bank(const EcoConfig *c) {
    if (c->p8_bank_va == 0u) return 0;
    const P8BankHdr *bk = (const P8BankHdr *)(uintptr_t)c->p8_bank_va;
    if (bk->magic != P8_BANK_MAGIC_U32 || bk->cart_count == 0u || bk->cart_count > 16u) return 0;
    return bk;
}

static uint32_t pico8_app_enter(const EcoConfig *c) {
    Pico8ShellState *st = p8_shell(c);
    uint8_t *raw = (uint8_t *)st;
    for (uint32_t i = 0u; i < sizeof(Pico8ShellState); ++i) raw[i] = 0u;
    st->vm_ptr = prog_heap_alloc(c, sizeof(P8VmArena));
    if (!st->vm_ptr) return 0u;
    st->mode = 0u;
    st->last_detent = app_dial_position(c);
    st->prev_p0 = (uint16_t)(REG_GPIO_P0_DATA & 0xFFFFu);
    return 1u;
}

static void pico8_app_exit(const EcoConfig *c, uint32_t *obj) {
    Pico8ShellState *st = p8_shell(c);
    prog_heap_free(c, st->vm_ptr, sizeof(P8VmArena), 0u);
    st->vm_ptr = 0u;
    prog_exit_to_menu(c, obj);
}

/* Flag 2 denotes a per-cart map after the word-aligned code. Older carts
 * use the platform preset. C remains available even with every binding off. */
__attribute__((noinline))
static void p8_load_controls(Pico8ShellState *st, const P8CartHdr *h) {
    st->ctrl_mode = 0u;
    st->controls[6] = 0u;
    st->dial_hold = st->btn_latch = 0u;
    st->dial_dir = 0;
    if (!(h->flags & 2u)) return;
    const uint8_t *map = (const uint8_t *)h + ((h->off_code + h->code_len + 3u) & ~3u);
    if (!map[6] || map[6] > 12u) return;
    for (unsigned i = 0; i < 6u; ++i) {
        if (map[i] > 6u) return;
        st->controls[i] = map[i];
    }
    st->controls[6] = map[6];
    st->ctrl_mode = 2u;
}

static uint32_t p8_button_bit(uint8_t binding) {
    return binding && binding <= 6u ? 1u << (binding - 1u) : 0u;
}

__attribute__((noinline))
static uint8_t p8_map_input(Pico8ShellState *st, int32_t dial, uint32_t held) {
    static const uint8_t presets[2][7] = {{1,2,3,5,6,0,6}, {1,2,4,3,5,0,6}};
    const uint8_t *map = st->ctrl_mode == 2u ? st->controls : presets[st->ctrl_mode & 1u];
    if (st->reverse) dial = -dial;
    if (dial) {
        st->dial_dir = dial > 0 ? 1 : -1;
        st->dial_hold = st->short_turn ? 1u : map[6];
    } else if (st->dial_hold && !--st->dial_hold) st->dial_dir = 0;
    uint32_t mask = st->dial_dir ? p8_button_bit(map[st->dial_dir > 0]) : 0u;
    if (map[5] && (held & (PIN_BIT_A | PIN_BIT_B)) == (PIN_BIT_A | PIN_BIT_B)) {
        mask |= p8_button_bit(map[5]);
    } else {
        if (held & PIN_BIT_A) mask |= p8_button_bit(map[2]);
        if (held & PIN_BIT_B) mask |= p8_button_bit(map[3]);
    }
    if (held & PIN_BIT_DIAL_CLICK) mask |= p8_button_bit(map[4]);
    return (uint8_t)mask;
}

__attribute__((noinline))
static void pico8_app_update(const EcoConfig *c, uint32_t *obj) {
    Pico8ShellState *st = p8_shell(c);
    st->frame++;
    int32_t dial = app_poll_dial_delta(c, &st->last_detent);
    uint32_t edges = app_poll_edges(&st->prev_p0);
    uint32_t held = (~(REG_GPIO_P0_DATA & 0xFFFFu));
    btn_trig_fn btn_trig = (btn_trig_fn)c->fn_btn_trig;
    uint32_t trig_a = (btn_trig(1u) != 0u);
    uint32_t trig_b = (btn_trig(2u) != 0u);
    uint32_t trig_c = (btn_trig(4u) != 0u);
    uint32_t trig_d = ((edges & PIN_BIT_DIAL_CLICK) != 0u);
    sfx_play_fn sfx_play = (sfx_play_fn)c->fn_sfx_play;
    const P8BankHdr *bk = p8_get_bank(c);

    if (st->mode == 0u) {
        uint32_t n = (bk != 0) ? bk->cart_count : 0u;
        if (n > 0u) {
            const uint8_t next = app_scroll_index(st->sel_cart, n, dial, trig_a);
            if (next != st->sel_cart) {
                st->sel_cart = next;
                if (next < st->first_cart) st->first_cart = next;
                else if (next >= st->first_cart + 4) st->first_cart = (uint8_t)(next - 3);
                sfx_play(0u, 100u);
            }
            if ((trig_b || trig_d) && st->vm_ptr != 0u) {
                const uint8_t *cart_ptr = ((const uint8_t *)bk) + bk->cart_offsets[st->sel_cart];
                uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
                if (fb != 0 && p8_vm_load_cart((P8VmArena *)(uintptr_t)st->vm_ptr, cart_ptr, fb)) {
                    st->mode = 1u;
                    p8_load_controls(st, (const P8CartHdr *)cart_ptr);
                    sfx_play(0u, 100u);
                } else st->mode = 3u;
            }
        }
        if (trig_c) pico8_app_exit(c, obj);
        return;
    }

    if (st->mode == 3u) {
        if (trig_b || trig_c || trig_d) st->mode = 0u;
        return;
    }
    if (st->mode == 2u) {
        const uint8_t next = app_scroll_index(st->pause_sel, 8u, dial, trig_a);
        if (next != st->pause_sel) {
            st->pause_sel = next;
            sfx_play(0u, 100u);
        }
        if (trig_b || trig_d) {
            if (st->pause_sel == 0u) {
                st->mode = 1u;
            } else if (st->pause_sel == 1u) {
                st->ctrl_mode = (st->ctrl_mode + 1u) % (st->controls[6] ? 3u : 2u);
            } else if (st->pause_sel == 2u) {
                st->show_fps ^= 1u;
            } else if (st->pause_sel == 3u) {
                st->skip_draw ^= 1u;
            } else if (st->pause_sel == 4u) {
                st->reverse ^= 1u;
            } else if (st->pause_sel == 5u) {
                st->short_turn ^= 1u;
            } else if (st->pause_sel == 6u && bk != 0 && st->vm_ptr != 0u) {
                const uint8_t *cart_ptr = ((const uint8_t *)bk) + bk->cart_offsets[st->sel_cart];
                uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
                st->mode = fb && p8_vm_load_cart((P8VmArena *)(uintptr_t)st->vm_ptr, cart_ptr, fb) ? 1u : 3u;
            } else {
                st->mode = 0u;
            }
            sfx_play(0u, 100u);
        } else if (trig_c) {
            st->mode = 1u;
            sfx_play(1u, 100u);
        }
        return;
    }

    /* Running cart: C opens pause menu */
    if (trig_c) {
        st->dial_dir = 0;
        st->btn_latch = st->dial_hold = 0u;
        st->mode = 2u;
        st->pause_sel = 0u;
        sfx_play(1u, 100u);
        return;
    }

    st->btn_latch = p8_map_input(st, dial, held);
}

__attribute__((noinline))
static void p8_draw_entry(const EcoConfig *c, const P8CartHdr *ch, uint32_t slot, uint32_t selected) {
    uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
    /* A full-width title need not have a terminator in the bank. */
    char title[sizeof(ch->title) + 1u];
    uint32_t len = 0u;
    while (len < sizeof(ch->title) && ch->title[len]) {
        char ch0 = ch->title[len];
        if (ch0 >= 'a' && ch0 <= 'z') ch0 -= 'a' - 'A';
        title[len++] = (ch0 >= ' ' && ch0 <= '~') ? ch0 : '?';
    }
    title[len] = 0;
    app_row(c, slot, selected, len ? title : "UNTITLED");
    /* Show the imported cart's own thumbnail when it fits beside its name. */
    if (len && len <= 8u) {
        const uint8_t *gfx = ((const uint8_t *)ch) + ch->off_gfx;
        for (uint32_t py = 0; py < 8u; ++py) {
            for (uint32_t px = 0; px < 8u; ++px) {
                uint8_t b = gfx[py * 64u + 4u + (px >> 1)];
                uint8_t col = (px & 1u) ? (b >> 4) : (b & 15u);
                if (col) eco_fb_px(fb, 110 + px, 22 + slot * 25u + py, p8_rgb565(col));
            }
        }
    }
}

__attribute__((noinline))
static void pico8_app_draw(const EcoConfig *c) {
    uint16_t *fb = (uint16_t *)(uintptr_t)(*reg32(c->reg_fb_ptr));
    if (fb == 0) return;
    Pico8ShellState *st = p8_shell(c);
    const P8BankHdr *bk = p8_get_bank(c);

    if (st->mode == 1u && st->vm_ptr != 0u) {
        P8VmArena *vm = (P8VmArena *)(uintptr_t)st->vm_ptr;
        /* Stock uses the same 16 KiB staging area for sprite decoding.
         * Reject a displaced cart before following pointers into the VM. */
        if (!bk || st->sel_cart >= bk->cart_count ||
            vm->cart != (const uint8_t *)bk + bk->cart_offsets[st->sel_cart] ||
            (const uint8_t *)vm->hdr != vm->cart || vm->fp || vm->sp > P8_STACK_MAX) {
            st->mode = 3u;
        } else {
            /* Frame skip advances twice for each render. A skipped frame
             * never presents a cleared stock framebuffer to the panel. */
            if (st->skip_draw && vm->hdr->update_fn != 0xffffu)
                p8_vm_update(vm, fb, st->btn_latch);
            p8_vm_tick_and_draw(vm, fb, st->btn_latch);
            if (vm->halted) st->mode = 3u;
            else {
                if (st->show_fps) {
                    char fps[8] = "FPS ";
                    uint32_t rate = *reg32(c->reg_fps_stat);
                    *append_u_compact(fps + 4, rate > 99 ? 99 : rate) = 0;
                    eco_fb_rectfill(fb, 100, 0, 127, 8, 0);
                    eco_fb_text(fb, 102, 2, COL_WHITE, 1, fps);
                }
                return;
            }
        }
    }

    app_background(fb);
    if (st->mode == 3u) {
        app_notice(c, "CART STOPPED", "RUNTIME LIMIT", "OR MEMORY BUSY", "B OR C BACK");
        return;
    }
    if (st->mode == 2u) {
        const char *rows[] = {"RESUME", st->ctrl_mode == 2u ? "CART MAP" :
            (st->ctrl_mode ? "D-PAD" : "PLATFORM"),
            st->show_fps ? "FPS ON" : "FPS OFF", st->skip_draw ? "SKIP 1" : "NO SKIP",
            st->reverse ? "DIAL REV" : "DIAL STD", st->short_turn ? "TAP DIAL" : "HOLD DIAL",
            "RESET CART", "CART LIST"};
        app_list_heading(c, "PAUSE", st->pause_sel, 8);
        uint32_t first = st->pause_sel < 4 ? 0 : 4;
        for (uint32_t i=0; i<4; ++i)
            app_row(c, i, st->pause_sel == first+i, rows[first+i]);
        app_center(c, 117, st->pause_sel && st->pause_sel < 6 ? "B CHANGE  C BACK" : "B OK    C RESUME");
        return;
    }

    if (bk == 0) {
        app_heading(c, "PICO-8");
        app_notice(c, "NO CARTS", "ADD CARTS IN", "ECO STUDIO", "C BACK");
        return;
    }

    uint32_t n = bk->cart_count;
    uint32_t top = st->first_cart;
    app_list_heading(c, "PICO-8", st->sel_cart, n);
    for (uint32_t slot = 0u; slot < 4u && top + slot < n; ++slot) {
        uint32_t idx = top + slot;
        const P8CartHdr *ch = (const P8CartHdr *)(((const uint8_t *)bk) + bk->cart_offsets[idx]);
        p8_draw_entry(c, ch, slot, idx == st->sel_cart);
    }
    app_center(c, 117, "B PLAY    C BACK");
}
#endif /* P8_HOST_TEST */

#endif /* ECO_PICO8_H */
