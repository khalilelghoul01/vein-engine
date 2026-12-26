/* Packs what bake.m made: pack OUT flame RAW FRAMES W | puff RAW FRAMES W ... ; clang -O2 pack.c -o pack
   flame: brightness, heat, movement along x and y; its last pictures are blended into its first, so that it goes round.
   puff: two sheets. Light from the right, left, above, how much it covers; light from below, from the camera, movement along x and y. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "dust_unpack.h"
typedef struct { uint8_t *b; size_t n, room; uint64_t low; uint32_t range; uint8_t cache; uint64_t waits; } Out;
static void put(Out *o, uint8_t v) { if (o->n == o->room) o->b = realloc(o->b, o->room = o->room * 2 + 4096); o->b[o->n++] = v; }
static void shift(Out *o) {
    if (o->low < 0xff000000u || o->low >> 32) { const uint8_t c = (uint8_t)(o->low >> 32); if (o->waits) { put(o, o->cache + c); while (--o->waits) put(o, 0xff + c); } o->cache = (uint8_t)(o->low >> 24); }
    o->waits++; o->low = (o->low & 0xffffff) << 8;
}
static void bit(Out *o, uint16_t *p, int v) {
    const uint32_t part = (o->range >> 11) * *p;
    if (!v) { o->range = part; *p += (2048 - *p) >> 5; } else { o->low += part; o->range -= part; *p -= *p >> 5; }
    while (o->range < 1u << 24) { o->range <<= 8; shift(o); }
}
static void plane(Out *out, const uint8_t *v, uint32_t w, uint32_t h, uint32_t frames) {
    DustOdds o; dust_odds(&o); out->range = 0xffffffffu; out->low = 0; out->waits = 1; out->cache = 0;
    uint8_t *line = calloc(2, w + 2);
    for (uint32_t f = 0; f < frames; f++) {
        uint8_t *above = line, *row = line + w + 2; memset(line, 0, 2 * (w + 2));
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                int near; const int is = *v++, d = is - dust_guess(row, above, x, y, &near), n = abs(d);
                bit(out, &o.zero[near], n > 0);
                if (n) {
                    bit(out, &o.sign[near], d < 0);
                    for (int k = 1; k < DUST_LONG && k <= n; k++) bit(out, &o.more[near][k], n > k);
                    if (n >= DUST_LONG) for (int k = 7; k >= 0; k--) bit(out, &o.tail[k], (n - DUST_LONG) >> k & 1);
                }
                row[x] = (uint8_t)is;
            }
            row[w] = row[w - 1]; uint8_t *t = above; above = row; row = t;
        }
    }
    for (int k = 0; k < 5; k++) shift(out);
    free(line);
}
static float *load(const char *name, size_t n) { FILE *f = fopen(name, "rb"); float *d = malloc(n * 4); if (!f || fread(d, 4, n, f) != n) { fprintf(stderr, "cannot read %s\n", name); exit(1); } fclose(f); return d; }
static uint8_t level(float v, uint32_t bits) { const float m = (float)((1 << bits) - 1); return (uint8_t)lroundf(fminf(fmaxf(v, 0), 1) * m); }
/* Movement: half the widths of a frame per picture, a quarter at most, finer near zero. */
static float moved(float v) { return 0.5f + 0.5f * copysignf(sqrtf(fminf(fabsf(v) / 0.25f, 1)), v); }

int main(int argc, char **argv) {
    if (argc < 6) return 1;
    DustPack head = { DUST_MARK, 0, { { 0 } } };
    Out all = { 0 }; uint8_t *check[DUST_SHEETS][4];
    for (int a = 2; a + 3 < argc; a += 4) {
        const int flame = !strcmp(argv[a], "flame"); const uint32_t given = (uint32_t)atoi(argv[a + 2]), w = (uint32_t)atoi(argv[a + 3]), h = flame ? 2 * w : w;
        const uint32_t frames = flame ? 64 : given, over = given - frames; const size_t cells = (size_t)w * h;
        float *d = load(argv[a + 1], cells * given * 12);
        if (flame) for (uint32_t f = 0; f < over; f++) for (size_t k = 0; k < cells; k++) {       /* picture 0 follows picture 63 as 64 did */
            const float t = (f + 0.5f) / over, s = t * t * (3 - 2 * t); float *is = d + (f * cells + k) * 12; const float *was = d + ((f + frames) * cells + k) * 12;
            const float ga = was[7] * (1 - s), gb = is[7] * s, g = ga + gb;
            is[7] = g; if (g > 1e-6f) { is[10] = (was[10] * ga + is[10] * gb) / g; for (int j = 8; j < 10; j++) is[j] = (was[j] * ga + is[j] * gb) / g; }
        }
        float most = 0; for (size_t k = 0; k < cells * frames; k++) most = fmaxf(most, d[k * 12 + 7]);
        for (int sheet = 0; sheet < (flame ? 1 : 2); sheet++) {
            DustSheet *s = &head.all[head.sheets];
            *s = (DustSheet){ w, h, frames, flame ? 8 : 6, { 0 }, { 0 }, { 0 } };
            const uint32_t bits[3][4] = { { 7, 6, 6, 6 }, { 6, 6, 6, 7 }, { 6, 6, 6, 6 } }; memcpy(s->bits, bits[flame ? 0 : 1 + sheet], sizeof s->bits);
            for (int c = 0; c < 4; c++) {
                uint8_t *v = malloc(cells * frames);
                for (size_t k = 0; k < cells * frames; k++) {
                    const float *t = d + k * 12;
                    const size_t x = k % w, y = k % cells / w;
                    float edge = fminf(fminf(x, w - 1 - x), y) / (0.06f * w); if (!flame) edge = fminf(edge, (h - 1 - y) / (0.06f * w)); edge = fminf(edge, 1);       /* nothing at the edge of a frame */
                    const float covers = t[3] * edge; const int there = flame ? t[7] * edge > 0.004f : covers > 0.006f;
                    float is = 0;
                    if (flame) is = c == 0 ? sqrtf(fminf(t[7] * edge / 3, 1)) : c == 1 ? t[10] / 3 : moved(t[6 + c]);
                    else if (sheet == 0) is = c == 3 ? covers : t[c];
                    else is = c == 0 ? t[4] : c == 1 ? t[5] : moved(t[6 + c]);
                    /* Where there is nothing, what stood to the left stays: it costs nothing. */
                    v[k] = there || (flame ? c == 0 : sheet == 0 && c == 3) ? level(is, s->bits[c]) : k % w ? v[k - 1] : k % cells ? v[k - w] : (uint8_t)(1 << (s->bits[c] - 1));
                }
                Out o = { 0 }; plane(&o, v, w, h, frames);
                s->at[c] = (uint32_t)(sizeof head + all.n); s->size[c] = (uint32_t)o.n;
                for (size_t k = 0; k < o.n; k++) put(&all, o.b[k]);
                check[head.sheets][c] = v; free(o.b);
            }
            printf("%s %ux%u, %u pictures: %u + %u + %u + %u bytes of %zu each, brightest %.2f\n", argv[a], w, h, frames, s->size[0], s->size[1], s->size[2], s->size[3], cells * frames, most);
            head.sheets++;
        }
        free(d);
    }
    uint8_t *whole = malloc(sizeof head + all.n); memcpy(whole, &head, sizeof head); memcpy(whole + sizeof head, all.b, all.n);
    FILE *f = fopen(argv[1], "wb"); fwrite(whole, 1, sizeof head + all.n, f); fclose(f);
    size_t wrong = 0;                                        /* unpacks it again and compares every number */
    for (uint32_t s = 0; s < head.sheets; s++) {
        const DustSheet *t = &head.all[s]; const size_t rows = (t->frames + t->across - 1) / t->across; uint8_t *out = calloc(rows * t->h * t->w * t->across, 4), *line = malloc(2 * (t->w + 2));
        for (uint32_t c = 0; c < 4; c++) { dust_unpack(whole, t, c, out, line); const uint32_t m = (1u << t->bits[c]) - 1;
            for (size_t k = 0; k < (size_t)t->w * t->h * t->frames; k++) { const size_t n = k / (t->w * t->h), x = k % t->w, y = k % (t->w * t->h) / t->w;
                wrong += out[((n / t->across * t->h + y) * t->w * t->across + n % t->across * t->w + x) * 4 + c] != (check[s][c][k] * 255 + m / 2) / m; } }
        char name[300]; snprintf(name, sizeof name, "%s.%u.rgba", argv[1], s); f = fopen(name, "wb"); fwrite(out, 4, rows * t->h * t->w * t->across, f); fclose(f); free(out); free(line);
    }
    printf("%zu bytes in all, %zu numbers wrong after unpacking\n", sizeof head + all.n, wrong);
    return wrong != 0;
}
