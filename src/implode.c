/* implode.c
 * Copyright 2025 Daniela Petruzalek
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "implode.h"

#define MAXWIN 4096             /* Maximum window size */
#define MAX_MATCH 518           /* Maximum match length (519 is EOS) */
#define MIN_MATCH 2             /* Minimum match length */
#define HASH_SIZE 4096          /* Hash table size */
#define NIL 0xFFFF              /* Null index for hash chains */

/* Output state */
struct out_state {
    implode_out outfun;
    void *outhow;
    uint8_t buf[MAXWIN];        /* Output buffer */
    unsigned next;              /* Next byte to write in buf */
    uint32_t bitbuf;            /* Bit buffer */
    int bitcnt;                 /* Number of bits in bit buffer */
    int error;                  /* Error flag */
};

/* Input state (sliding window) */
struct in_state {
    implode_in infun;
    void *inhow;
    uint8_t window[2 * MAXWIN]; /* Sliding window (double size for lookahead) */
    unsigned win_pos;           /* Current position in window */
    unsigned win_len;           /* Valid data length in window */
    const unsigned char *pending_ptr; /* Unconsumed bytes from last infun() call */
    unsigned pending_len;       /* Number of unconsumed bytes at pending_ptr */
    int eof;                    /* End of input flag */
};

/* Huffman code entry */
struct code {
    uint16_t val;               /* Code value */
    uint8_t len;                /* Code bit length */
};

/* Fixed Huffman tables */
/* Bit lengths for length codes 0..15 (from blast.c) */
static const uint8_t lenlen[] = {2, 35, 36, 53, 38, 23};

/* Bit lengths for distance codes 0..63 (from blast.c) */
static const uint8_t distlen[] = {2, 20, 53, 230, 247, 151, 248};

/* Base values for length codes (from blast.c) */
static const uint16_t base[16] = {
    3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264
};

/* Extra bits for length codes (from blast.c) */
static const uint8_t extra[16] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8
};

/* Reverse bits in a 16-bit integer */
static uint16_t reverse_bits16(uint16_t v, int bits) {
    uint16_t r = 0;
    for (int i = 0; i < bits; i++) {
        r |= ((v >> i) & 1) << (bits - 1 - i);
    }
    return r;
}

/* Build canonical Huffman codes from length counts */
static void build_codes(struct code *codes, const uint8_t *rep, int n, int max_sym) {
    int16_t count[16] = {0}; /* Max bits is 13 in blast.c, safe to use 16 */
    int16_t next_code[16];
    uint8_t lengths[256]; /* Max symbols */
    int symbol = 0;
    
    /* Decode the compact representation from blast.c */
    /* "byte is a count (high four bits + 1) and a code length (low four bits)" */
    int n_rep = n;
    const uint8_t *p = rep;
    while (n_rep--) {
        int len = *p & 15;
        int repeat = (*p >> 4) + 1;
        p++;
        while (repeat--) {
            if (symbol < max_sym) {
                lengths[symbol++] = len;
            }
        }
    }

    /* Count number of codes of each length */
    for (int i = 0; i < symbol; i++) {
        if (lengths[i] > 0)
            count[lengths[i]]++;
    }

    /* Determine starting code for each length */
    int code = 0;
    count[0] = 0;
    for (int i = 1; i <= 13; i++) {
        next_code[i] = code;
        code = (code + count[i]) << 1;
    }

    /* Assign codes */
    for (int i = 0; i < symbol; i++) {
        int len = lengths[i];
        if (len > 0) {
            codes[i].len = len;
            /* blast.c decodes using bit-reversed logic AND inverts the bits.
               So we must write Reverse(~Canonical). */
            codes[i].val = reverse_bits16(~(next_code[len]++), len);
        } else {
            codes[i].len = 0;
            codes[i].val = 0;
        }
    }
}

/* Write bits to output */
static void put_bits(struct out_state *os, uint32_t val, int n) {
    if (os->error) return;
    os->bitbuf |= val << os->bitcnt;
    os->bitcnt += n;
    while (os->bitcnt >= 8) {
        os->buf[os->next++] = os->bitbuf & 0xFF;
        os->bitbuf >>= 8;
        os->bitcnt -= 8;
        if (os->next == MAXWIN) {
            if (os->outfun(os->outhow, os->buf, os->next)) {
                os->error = 1;
                os->next = 0;
                return;
            }
            os->next = 0;
        }
    }
}

/* Flush remaining bits */
static void flush_bits(struct out_state *os) {
    if (os->error) return;
    if (os->bitcnt > 0) {
        os->buf[os->next++] = os->bitbuf & 0xFF;
        if (os->next == MAXWIN) {
            if (os->outfun(os->outhow, os->buf, os->next)) {
                os->error = 1;
                os->next = 0;
                return;
            }
            os->next = 0;
        }
    }
    if (os->next > 0) {
        if (os->outfun(os->outhow, os->buf, os->next)) {
            os->error = 1;
        }
        os->next = 0;
    }
}

/* Fill input window without dropping partial/oversized input chunks */
static int fill_window(struct in_state *is) {
    /* Move remaining data to beginning of window (keep MAXWIN history) */
    if (is->win_pos >= 2 * MAXWIN - MAX_MATCH && is->win_len >= MAXWIN) {
        memmove(is->window, is->window + MAXWIN, is->win_len - MAXWIN);
        is->win_pos -= MAXWIN;
        is->win_len -= MAXWIN;
    }

    /* Drain any unconsumed bytes from the previous infun() buffer first */
    if (is->pending_len > 0 && is->win_len < 2 * MAXWIN) {
        unsigned space = (2 * MAXWIN) - is->win_len;
        unsigned take = is->pending_len < space ? is->pending_len : space;
        memcpy(is->window + is->win_len, is->pending_ptr, take);
        is->win_len += take;
        is->pending_ptr += take;
        is->pending_len -= take;
    }

    if (is->eof) return 0;

    /* Read new data up to 2 * MAXWIN */
    while (is->win_len < 2 * MAXWIN) {
        unsigned char *in_ptr = NULL;
        unsigned n = is->infun(is->inhow, &in_ptr);
        if (n == 0) {
            is->eof = 1;
            return 0;
        }

        unsigned space = (2 * MAXWIN) - is->win_len;
        unsigned take = n < space ? n : space;
        memcpy(is->window + is->win_len, in_ptr, take);
        is->win_len += take;
        if (n > take) {
            is->pending_ptr = in_ptr + take;
            is->pending_len = n - take;
            break;
        }
    }
    return 1;
}

int implode(implode_in infun, void *inhow, implode_out outfun, void *outhow) {
    struct out_state os = {0};
    struct in_state is = {0};
    struct code lencodes[16];
    struct code distcodes[64];

    os.outfun = outfun;
    os.outhow = outhow;
    is.infun = infun;
    is.inhow = inhow;

    /* Build encoding tables */
    build_codes(lencodes, lenlen, sizeof(lenlen), 16);
    build_codes(distcodes, distlen, sizeof(distlen), 64);

    /* Write Header */
    /* Byte 0: 0 (Uncoded literals) */
    put_bits(&os, 0, 8);
    /* Byte 1: 6 (Dictionary size 4KB -> log2(4096)-6 = 6) */
    put_bits(&os, 6, 8);

    fill_window(&is);

    while (!os.error && is.win_pos < is.win_len) {
        /* If we are near the end of the window, try to refill */
        if (is.win_len - is.win_pos < MAX_MATCH + 1 && (!is.eof || is.pending_len > 0)) {
             fill_window(&is);
        }

        /* LZ77 Match Finding: require at least MIN_MATCH bytes remaining and prior history */
        int best_len = 0;
        int best_dist = 0;
        unsigned remaining = is.win_len - is.win_pos;

        if (is.win_pos > 0 && remaining >= MIN_MATCH) {
            unsigned start_search = is.win_pos > MAXWIN ? is.win_pos - MAXWIN : 0;
            unsigned max_len = remaining < MAX_MATCH ? remaining : MAX_MATCH;
            unsigned i = is.win_pos;

            while (i > start_search) {
                i--;
                /* Safe: remaining >= MIN_MATCH (2) guarantees i+1 < is.win_pos+1 < is.win_len */
                if (is.window[i] == is.window[is.win_pos] &&
                    is.window[i + 1] == is.window[is.win_pos + 1]) {
                    unsigned len = 2;
                    while (len < max_len &&
                           is.window[i + len] == is.window[is.win_pos + len]) {
                        len++;
                    }

                    if ((int)len > best_len) {
                        best_len = (int)len;
                        best_dist = (int)(is.win_pos - i);
                    }
                    if (len == max_len) break;
                }
            }
        }

        /* Encode */
        if (best_len >= 3 || (best_len == 2 && best_dist <= 256)) { 
            /* Heuristic: len 2 is only worth it for small distances */
            /* put 1 bit (pair) */
            put_bits(&os, 1, 1);

            /* Encode Length */
            /* Find symbol for length */
            /* We need to map actual len to symbol */
            /* base[symbol] <= len. Need largest base <= len. */
            int sym = 0;
            int max_val = -1;
            for (int k = 0; k < 16; k++) {
                if (lencodes[k].len != 0 && base[k] <= best_len) {
                    if (base[k] > max_val) {
                        max_val = base[k];
                        sym = k;
                    }
                }
            }
            
            /* Write length code */
            put_bits(&os, lencodes[sym].val, lencodes[sym].len);
            /* Write extra bits */
            put_bits(&os, best_len - base[sym], extra[sym]);

            /* Encode Distance */
            /* dist = best_dist - 1 */
            uint32_t d = best_dist - 1;
            
            /* Logic from blast.c:
               symbol = len == 2 ? 2 : dict; (dict=6)
               dist_sym = decode(s, &distcode);
               dist = dist_sym << symbol;
               dist += bits(s, symbol);
            */
            
            int dist_extra_bits = (best_len == 2) ? 2 : 6;
            uint32_t dist_lower = d & ((1 << dist_extra_bits) - 1);
            uint32_t dist_upper = d >> dist_extra_bits;
            
            /* dist_upper is the symbol to encode */
            if (dist_upper >= 64) {
                /* Should not happen with 4KB window and dict=6 */
                /* 4095 >> 6 = 63. Fits exactly. */
                os.error = 1;
                break;
            }
            
            put_bits(&os, distcodes[dist_upper].val, distcodes[dist_upper].len);
            put_bits(&os, dist_lower, dist_extra_bits);

            is.win_pos += best_len;
        } else {
            /* Literal */
            /* put 0 bit */
            put_bits(&os, 0, 1);
            /* put 8 bits literal (uncoded) */
            put_bits(&os, is.window[is.win_pos], 8);
            is.win_pos++;
        }
    }

    if (!os.error) {
        /* Write End of Stream Code */
        /* EOS is a length-distance pair with length 519 */
        put_bits(&os, 1, 1);
        
        /* Length 519 maps to... */
        /* base[15] = 264. extra[15] = 8. */
        /* 264 + 255 = 519. So symbol 15, extra bits = 255 (all 1s) */
        put_bits(&os, lencodes[15].val, lencodes[15].len);
        put_bits(&os, 0xFF, 8); 
        
        /* Distance part of EOS? */
        /* blast.c: "if (len == 519) break;" immediately. */
        /* It doesn't read distance for EOS. */
        /* So we stop here. */
        
        flush_bits(&os);
    }

    return os.error ? 2 : 0;
}
