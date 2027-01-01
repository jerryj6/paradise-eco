/*
 * Paradise Eco — Clean-Room RFC 1951 Raw Inflate (tinf-style) for ARMv7-M Thumb-2
 *
 * 100% position-independent, zero heap allocations, strict byte-aligned access
 * (-mno-unaligned-access safe), full bounds checking on every input/output byte.
 * Dispatched from Wave-3's XIP LZ4 veneer (0x10093AC2):
 *   - If comp_len >= 3 && src[0] == 0x00 && src[1] == 0xDF: decode RFC 1951 raw Deflate.
 *     (Note: in raw LZ4, a stream of length >= 2 starting with byte 0x00 is
 *      mathematically impossible because token 0x00 encodes 0 literals followed
 *      by a back-reference match at output offset 0.)
 *   - Otherwise: tail-call Bandai's stock PRAM LZ4_decompress_safe untouched.
 */
#ifndef ECO_DEFLATE_H
#define ECO_DEFLATE_H

#include <stdint.h>

typedef int32_t (*lz4_dec_fn)(const uint8_t *src, uint8_t *dst, int32_t comp_len, int32_t dst_cap);

typedef struct {
    uint16_t cnt[16];
    uint16_t sym[288];
} EcoHuffLit;

typedef struct {
    uint16_t cnt[16];
    uint16_t sym[32];
} EcoHuffDst;

typedef struct {
    const uint8_t *src;
    const uint8_t *src_end;
    uint32_t bitbuf;
    uint32_t bitcnt;
    uint32_t truncated;
    EcoHuffLit lt;
    EcoHuffDst dt;
    uint8_t lens[320];
} EcoInfState;

static inline uint32_t inf_get_bits(EcoInfState *s, uint32_t n) {
    while (s->bitcnt < n) {
        if (s->src == s->src_end) {
            s->truncated = 1u;
            return 0u;
        }
        uint32_t b = *s->src++;
        s->bitbuf |= (b << s->bitcnt);
        s->bitcnt += 8u;
    }
    uint32_t v = s->bitbuf & ((1u << n) - 1u);
    s->bitbuf >>= n;
    s->bitcnt -= n;
    return v;
}

static inline int32_t inf_build_tree(uint16_t *cnt, uint16_t *sym, const uint8_t *lens, uint32_t num) {
    uint16_t offs[16];
    for (uint32_t i = 0u; i < 16u; ++i) cnt[i] = 0u;
    for (uint32_t i = 0u; i < num; ++i) {
        uint8_t l = lens[i];
        if (l > 15u) return -1;
        cnt[l]++;
    }
    cnt[0] = 0u;
    uint32_t sum = 0u;
    for (uint32_t i = 0u; i < 16u; ++i) {
        offs[i] = (uint16_t)sum;
        sum += cnt[i];
    }
    for (uint32_t i = 0u; i < num; ++i) {
        uint8_t l = lens[i];
        if (l != 0u) {
            sym[offs[l]++] = (uint16_t)i;
        }
    }
    return 0;
}

static inline int32_t inf_decode_sym(EcoInfState *s, const uint16_t *cnt, const uint16_t *sym) {
    int32_t code = 0;
    int32_t first = 0;
    int32_t index = 0;
    for (uint32_t len = 1u; len <= 15u; ++len) {
        if (s->bitcnt == 0u) {
            if (s->src >= s->src_end) return -1;
            s->bitbuf = (uint32_t)(*s->src++);
            s->bitcnt = 8u;
        }
        code |= (int32_t)(s->bitbuf & 1u);
        s->bitbuf >>= 1;
        s->bitcnt--;
        int32_t c = (int32_t)cnt[len];
        if (code - c < first) {
            return (int32_t)sym[index + (code - first)];
        }
        index += c;
        first = (first + c) << 1;
        code <<= 1;
    }
    return -1;
}

static uint32_t inf_len_base(uint32_t idx) {
    static const uint16_t tbl[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    return (idx < 29u) ? (uint32_t)tbl[idx] : 0u;
}

static uint32_t inf_len_extra(uint32_t idx) {
    static const uint8_t tbl[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    return (idx < 29u) ? (uint32_t)tbl[idx] : 0u;
}

static uint32_t inf_dist_base(uint32_t idx) {
    static const uint16_t tbl[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    return (idx < 30u) ? (uint32_t)tbl[idx] : 0u;
}

static uint32_t inf_dist_extra(uint32_t idx) {
    static const uint8_t tbl[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    return (idx < 30u) ? (uint32_t)tbl[idx] : 0u;
}

/* Keep the large Huffman tables off the stock LZ4 call path. */
__attribute__((noinline))
static int32_t eco_inflate_raw(const uint8_t *src, uint32_t src_len, uint8_t *dst, uint32_t dst_cap) {
    EcoInfState st;
    st.truncated = 0u;
    st.src = src;
    st.src_end = src + src_len;
    st.bitbuf = 0u;
    st.bitcnt = 0u;

    uint32_t out_pos = 0u;
    uint32_t bfinal = 0u;

    while (!bfinal) {
        bfinal = inf_get_bits(&st, 1u);
        uint32_t btype = inf_get_bits(&st, 2u);
        if (btype == 0u) {
            /* Stored uncompressed block */
            st.bitbuf = 0u;
            st.bitcnt = 0u;
            if ((uint32_t)(st.src_end - st.src) < 4u) return -1;
            uint32_t len = (uint32_t)st.src[0] | ((uint32_t)st.src[1] << 8);
            uint32_t nlen = (uint32_t)st.src[2] | ((uint32_t)st.src[3] << 8);
            st.src += 4;
            if ((len ^ nlen) != 0xFFFFu) return -1;
            if ((uint32_t)(st.src_end - st.src) < len || out_pos + len > dst_cap) return -1;
            for (uint32_t k = 0u; k < len; ++k) {
                dst[out_pos++] = *st.src++;
            }
            continue;
        } else if (btype == 1u) {
            /* Fixed Huffman codes */
            for (uint32_t i = 0u; i < 144u; ++i) st.lens[i] = 8u;
            for (uint32_t i = 144u; i < 256u; ++i) st.lens[i] = 9u;
            for (uint32_t i = 256u; i < 280u; ++i) st.lens[i] = 7u;
            for (uint32_t i = 280u; i < 288u; ++i) st.lens[i] = 8u;
            if (inf_build_tree(st.lt.cnt, st.lt.sym, st.lens, 288u) != 0) return -1;
            for (uint32_t i = 0u; i < 32u; ++i) st.lens[i] = 5u;
            if (inf_build_tree(st.dt.cnt, st.dt.sym, st.lens, 32u) != 0) return -1;
        } else if (btype == 2u) {
            /* Dynamic Huffman codes */
            static const uint8_t cl_order[19] = {
                16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
            };
            uint32_t hlit = inf_get_bits(&st, 5u) + 257u;
            uint32_t hdist = inf_get_bits(&st, 5u) + 1u;
            uint32_t hclen = inf_get_bits(&st, 4u) + 4u;
            if (hlit > 286u || hdist > 30u || hlit + hdist > 320u) return -1;

            for (uint32_t i = 0u; i < 19u; ++i) st.lens[i] = 0u;
            for (uint32_t i = 0u; i < hclen; ++i) {
                st.lens[cl_order[i]] = (uint8_t)inf_get_bits(&st, 3u);
            }
            if (inf_build_tree(st.dt.cnt, st.dt.sym, st.lens, 19u) != 0) return -1;

            uint32_t total = hlit + hdist;
            uint32_t idx = 0u;
            while (idx < total) {
                int32_t s = inf_decode_sym(&st, st.dt.cnt, st.dt.sym);
                if (s < 0) return -1;
                if (s < 16) {
                    st.lens[idx++] = (uint8_t)s;
                } else {
                    uint8_t rep_val = 0u;
                    uint32_t rep_cnt = 0u;
                    if (s == 16) {
                        if (idx == 0u) return -1;
                        rep_val = st.lens[idx - 1u];
                        rep_cnt = inf_get_bits(&st, 2u) + 3u;
                    } else if (s == 17) {
                        rep_cnt = inf_get_bits(&st, 3u) + 3u;
                    } else if (s == 18) {
                        rep_cnt = inf_get_bits(&st, 7u) + 11u;
                    } else {
                        return -1;
                    }
                    if (idx + rep_cnt > total) return -1;
                    for (uint32_t k = 0u; k < rep_cnt; ++k) {
                        st.lens[idx++] = rep_val;
                    }
                }
            }
            if (inf_build_tree(st.lt.cnt, st.lt.sym, st.lens, hlit) != 0) return -1;
            if (inf_build_tree(st.dt.cnt, st.dt.sym, st.lens + hlit, hdist) != 0) return -1;
        } else {
            return -1;
        }

        /* Decode Huffman symbol stream */
        for (;;) {
            int32_t sym = inf_decode_sym(&st, st.lt.cnt, st.lt.sym);
            if (sym < 0) return -1;
            if (sym < 256) {
                if (out_pos >= dst_cap) return -1;
                dst[out_pos++] = (uint8_t)sym;
            } else if (sym == 256) {
                break;
            } else {
                uint32_t lidx = (uint32_t)(sym - 257);
                if (lidx >= 29u) return -1;
                uint32_t mlen = inf_len_base(lidx);
                uint32_t lex = inf_len_extra(lidx);
                if (lex != 0u) mlen += inf_get_bits(&st, lex);

                int32_t dsym = inf_decode_sym(&st, st.dt.cnt, st.dt.sym);
                if (dsym < 0 || dsym >= 30) return -1;
                uint32_t dist = inf_dist_base((uint32_t)dsym);
                uint32_t dex = inf_dist_extra((uint32_t)dsym);
                if (dex != 0u) dist += inf_get_bits(&st, dex);

                if (dist == 0u || dist > out_pos || out_pos + mlen > dst_cap) return -1;
                uint32_t copy_src = out_pos - dist;
                for (uint32_t k = 0u; k < mlen; ++k) {
                    dst[out_pos++] = dst[copy_src + k];
                }
            }
        }
    }
    return st.truncated ? -1 : (int32_t)out_pos;
}

__attribute__((used))
int32_t v2_lz4_or_deflate_dispatch(const uint8_t *src, uint8_t *dst, int32_t comp_len, int32_t dst_cap) {
    const EcoConfig *c = eco_cfg();
    if (src != 0 && dst != 0 && comp_len >= 3 && dst_cap > 0 && src[0] == 0x00u && src[1] == 0xDFu) {
        return eco_inflate_raw(src + 2, (uint32_t)(comp_len - 2), dst, (uint32_t)dst_cap);
    }
    if (c->fn_lz4_decompress != 0u) {
        return ((lz4_dec_fn)c->fn_lz4_decompress)(src, dst, comp_len, dst_cap);
    }
    return -1;
}

#endif /* ECO_DEFLATE_H */
