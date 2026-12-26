/* The pictures of smoke and fire, packed: each number is guessed from its neighbours, and what is left goes through a coder of adaptive bits.
   Used by dust.c, and by dust_bake/pack.c, which writes them. */
#ifndef DUST_UNPACK_H
#define DUST_UNPACK_H
#include <stdint.h>
#include <string.h>

enum { DUST_SHEETS = 5, DUST_MARK = 0x31545344 };            /* "DST1" */
/* One picture of many: `frames` of w by h, `across` of them side by side. `bits` is how fine each of the four numbers is, `at` where its stream begins. */
typedef struct { uint32_t w, h, frames, across, bits[4], at[4], size[4]; } DustSheet;
typedef struct { uint32_t mark, sheets; DustSheet all[DUST_SHEETS]; } DustPack;

enum { DUST_NEAR = 12, DUST_LONG = 14 };                     /* kinds of neighbourhood; from here on the length of a number is written */
typedef struct { uint16_t zero[DUST_NEAR], sign[DUST_NEAR], more[DUST_NEAR][DUST_LONG], tail[9]; } DustOdds;
static void dust_odds(DustOdds *o) { uint16_t *p = (uint16_t *)o; for (size_t k = 0; k < sizeof *o / sizeof *p; k++) p[k] = 1024; }

/* What a number is guessed to be from those to the left, above and between them, and how restless it is there. */
static inline int dust_guess(const uint8_t *row, const uint8_t *above, uint32_t x, uint32_t y, int *near) {
    const int a = x ? row[x - 1] : y ? above[x] : 0, b = y ? above[x] : a, c = x && y ? above[x - 1] : b;
    const int low = a < b ? a : b, high = a < b ? b : a;
    static const uint8_t steps[33] = { 0, 1, 2, 3, 4, 4, 5, 5, 6, 6, 6, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9, 10, 10, 10, 10 };
    const int two = x > 1 ? row[x - 2] : a, right = y ? above[x + 1] : b;       /* there is always one number more in a row */
    int d = (a > c ? a - c : c - a) + (b > c ? b - c : c - b) + (a > two ? a - two : two - a) / 2 + (right > b ? right - b : b - right) / 2;
    *near = d > 32 ? 11 : steps[d];
    return c >= high ? low : c <= low ? high : a + b - c;
}

typedef struct { const uint8_t *at, *end; uint32_t range, code; } DustIn;
static inline int dust_bit(DustIn *u, uint16_t *p) {
    const uint32_t part = (u->range >> 11) * *p;
    int bit;
    if (u->code < part) { u->range = part; *p += (2048 - *p) >> 5; bit = 0; } else { u->range -= part; u->code -= part; *p -= *p >> 5; bit = 1; }
    while (u->range < 1u << 24) { u->range <<= 8; u->code = u->code << 8 | (u->at < u->end ? *u->at++ : 0); }
    return bit;
}
/* Unpacks one of the four numbers of a sheet into every fourth byte of `out`, which holds the whole picture. `line`: room for 2 * (w + 2) numbers. */
static void dust_unpack(const uint8_t *all, const DustSheet *s, uint32_t part, uint8_t *out, uint8_t *line) {
    DustIn u = { all + s->at[part], all + s->at[part] + s->size[part], 0xffffffffu, 0 };
    for (int k = 0; k < 5; k++) u.code = u.code << 8 | (u.at < u.end ? *u.at++ : 0);
    DustOdds o; dust_odds(&o);
    const uint32_t wide = s->w * s->across, most = (1u << s->bits[part]) - 1;
    uint8_t full[256];
    for (uint32_t k = 0; k <= most; k++) full[k] = (uint8_t)((k * 255 + most / 2) / most);
    for (uint32_t f = 0; f < s->frames; f++) {
        uint8_t *above = line, *row = line + s->w + 2;
        memset(line, 0, 2 * (s->w + 2));
        for (uint32_t y = 0; y < s->h; y++) {
            uint8_t *to = out + ((f / s->across * s->h + y) * (size_t)wide + f % s->across * s->w) * 4 + part;
            for (uint32_t x = 0; x < s->w; x++) {
                int near, v = dust_guess(row, above, x, y, &near);
                if (dust_bit(&u, &o.zero[near])) {
                    const int less = dust_bit(&u, &o.sign[near]);
                    int n = 1;
                    while (n < DUST_LONG && dust_bit(&u, &o.more[near][n])) n++;
                    if (n == DUST_LONG) for (int k = 7; k >= 0; k--) n += dust_bit(&u, &o.tail[k]) << k;
                    v += less ? -n : n;
                }
                row[x] = (uint8_t)v;
                to[x * 4] = full[v & most];
            }
            row[s->w] = row[s->w - 1];
            uint8_t *t = above; above = row; row = t;
        }
    }
}
#endif
