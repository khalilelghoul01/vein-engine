/* Two pieces of music that are played while they are heard, so they never come round: `calm` for a place, `chase` for a hurry. Both in D,
   as the coin and the chime are, so that nothing sounds wrong together. */
#include <math.h>
#include <string.h>
#include "made.h"

#define TAU 6.28318530718f
#define WAVE 1024
#define DT ((float)BLOCK / HZ)

static float note(float n) { return 440.0f * powf(2, (n - 69) / 12); }
static float held(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float ease(float x) { x = held(x, 0, 1); return x * x * (3 - 2 * x); }

/* One turn of a string, from round to sharp. Few enough overtones that none comes back as a wrong tone. */
enum { ROUND, WARM, SHARP, WAVES };
typedef struct { float at[WAVES][WAVE + 1]; } Waves;
static void waves_make(Waves *w) {
    static const int most[WAVES] = { 3, 7, 18 };
    static const float falls[WAVES] = { 2.3f, 1.7f, 1.05f };
    for (int i = 0; i < WAVES; i++) for (int h = 1; h <= most[i]; h++) {
        float loud = 0.6f / powf((float)h, falls[i]) * (1 - 0.6f * (float)(h - 1) / (float)most[i]);
        double c = cos(6.283185307179586 * h / WAVE), s = sin(6.283185307179586 * h / WAVE), x = 1, y = 0;
        for (int n = 0; n <= WAVE; n++) { w->at[i][n] += loud * (float)y; double t = x * c - y * s; y = x * s + y * c; x = t; }
    }
}
static inline float wave_at(const float *w, float phase) { float x = phase * WAVE; int i = (int)x; return w[i] + (w[i + 1] - w[i]) * (x - (float)i); }

/* A played note: two strings a little apart, one more on each side, through a filter that closes while it rings. */
typedef struct {
    float hz, loud, side, wait;                     /* `wait` seconds until it begins, for hands that are never exact */
    float attack, tau, keep, hold, release;         /* falls to `keep` with `tau`, and to nothing after `hold` */
    float cut, open, close, q;                      /* the filter: `cut`, and `open` more that goes with `close` */
    float spread, send;
    int wave;
    float age, now, phase[2];
    Bin z[2];
    int on;
} Note;
static float strength(const Note *v, float t) {
    float e = t < v->attack ? ease(t / v->attack) : v->keep + (1 - v->keep) * expf(-(t - v->attack) / v->tau);
    return t > v->hold ? e * expf(-(t - v->hold) / v->release) : e;
}
static void play(Note *all, int most, Note n) {
    int best = 0;
    float least = 1e9f;
    for (int i = 0; i < most && least > 0; i++) {
        /* One that has just begun is not a quiet one. */
        float e = !all[i].on ? 0 : (all[i].age < all[i].attack ? 1 : all[i].now) * all[i].loud;
        if (e < least) { least = e; best = i; }
    }
    n.on = 1; n.age = -n.wait; n.now = 0;
    n.phase[0] = 0; n.phase[1] = 0.25f;
    if (n.q == 0) n.q = 0.7f;
    if (n.close == 0) n.close = 1;
    if (n.hold == 0) n.hold = 99;
    if (n.release == 0) n.release = 0.1f;
    all[best] = n;
}
static void sound_notes(Note *all, int most, const Waves *w, float *l, float *r, float *sl, float *sr, float turn) {
    for (int i = 0; i < most; i++) {
        Note *v = &all[i];
        if (!v->on) continue;
        v->age += DT;
        if (v->age <= 0) continue;
        float to = strength(v, v->age), e = v->now, up = (to - e) / BLOCK;
        const float *wave = w->at[v->wave];
        float s0 = v->hz * (1 - v->spread) * turn / HZ, s1 = v->hz * (1 + v->spread) * turn / HZ;
        float gl = v->loud * cosf((v->side + 1) * TAU / 8), gr = v->loud * sinf((v->side + 1) * TAU / 8);
        Cut c = cut_at(held(v->cut + v->open * expf(-v->age / v->close), 40, 15000), v->q);
        for (int n = 0; n < BLOCK; n++) {
            v->phase[0] += s0; v->phase[0] -= (float)(int)v->phase[0];
            v->phase[1] += s1; v->phase[1] -= (float)(int)v->phase[1];
            float a = wave_at(wave, v->phase[0]), b = wave_at(wave, v->phase[1]);
            float x = sift(&v->z[0], c, a * 0.75f + b * 0.35f).low * e * gl, y = sift(&v->z[1], c, b * 0.75f + a * 0.35f).low * e * gr;
            l[n] += x; r[n] += y; sl[n] += x * v->send; sr[n] += y * v->send;
            e += up;
        }
        v->now = to;
        if (v->age > v->attack && to * v->loud < 0.00006f) v->on = 0;
    }
}

/* ---- calm: 63 beats in a minute, soft chords that lead into each other, and now and then a few notes that come back changed. ---- */

typedef struct { int bass; int tones[4]; int next[4]; } Chord;
/* What may follow is written down, so that it always moves on and never lands badly. */
static const Chord CALM[7] = {
    { 38, { 57, 61, 64, 66 }, { 1, 2, 4, 5 } },     /* D  with 7 and 9 */
    { 47, { 57, 62, 64, 66 }, { 2, 2, 5, 4 } },     /* Bm with 7 and 4 */
    { 43, { 59, 62, 66, 69 }, { 0, 3, 3, 1 } },     /* G  with 7 and 9 */
    { 45, { 57, 62, 64, 71 }, { 0, 0, 1, 6 } },     /* A  open */
    { 42, { 57, 61, 64, 69 }, { 1, 2, 2, 5 } },     /* F sharp minor with 7 */
    { 40, { 59, 62, 66, 67 }, { 3, 3, 2, 6 } },     /* Em with 7 and 9 */
    { 43, { 57, 62, 64, 71 }, { 0, 0, 3, 1 } },     /* G  with 6 and 9 */
};
/* Five tones that fit to all of these chords. */
static const int FIVE[5] = { 62, 64, 66, 69, 71 };
static int five(int i) { int o = i >= 0 ? i / 5 : -((4 - i) / 5); return FIVE[i - o * 5] + 12 * o; }

typedef struct { int count, at[7], step[7]; float loud[7]; } Phrase;
typedef struct {
    Waves waves; Note notes[34]; Room room; Luck k;
    Phrase phrase; int left, base, chord, eighth, playing, silent;
    float next;
    double sway;
} Calm;
static void phrase_new(Calm *w) {
    static const int gaps[8] = { 1, 1, 2, 2, 3, 1, 4, 2 };
    Phrase *p = &w->phrase;
    int at = 0, step = 0;
    p->count = 3 + (int)(chance(&w->k) * 3.6f);
    for (int i = 0; i < p->count; i++) {
        p->at[i] = at; p->step[i] = step; p->loud[i] = i == 0 ? 1 : between(&w->k, 0.6f, 0.95f);
        at += gaps[roll(&w->k) % 8];
        /* Mostly to the neighbour, sometimes a leap, and then back. */
        int leap = chance(&w->k) < 0.24f ? 3 : chance(&w->k) < 0.4f ? 2 : 1;
        step += (step > 2 || (step > -2 && chance(&w->k) < 0.5f)) ? -leap : leap;
    }
    w->left = 2 + (int)(roll(&w->k) % 3);
    w->base = 2 + (int)(roll(&w->k) % 5);
}
static void calm_begin(void *me, uint64_t seed) {
    Calm *w = me;
    w->k = luck(seed);
    waves_make(&w->waves);
    room_set(&w->room, 3.4f, 0.4f);
    w->chord = (int)(chance(&w->k) * 2.99f);
    w->silent = 1;
    phrase_new(w);
}
static void calm_eighth(Calm *w) {
    Luck *k = &w->k;
    int in = w->eighth % 16;
    if (in == 0) {
        if (w->eighth) w->chord = CALM[w->chord].next[roll(k) % 4];
        const Chord *c = &CALM[w->chord];
        for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++)
            play(w->notes, 34, (Note){ .hz = note((float)c->tones[i]) * (j ? 1.0017f : 0.9985f), .loud = 0.06f - 0.005f * (float)i, .side = (j ? 0.75f : -0.75f) * (0.45f + 0.18f * (float)i), .wait = between(k, 0, 0.35f),
                .attack = between(k, 1.7f, 2.6f), .tau = 4, .keep = 0.75f, .hold = 7.3f, .release = 1.1f, .cut = 620, .open = 500, .close = 3.5f, .spread = 0.0022f, .send = 0.55f, .wave = WARM });
        play(w->notes, 34, (Note){ .hz = note((float)c->bass), .loud = 0.23f, .wait = 0.02f, .attack = 0.06f, .tau = 2.6f, .keep = 0.25f, .hold = 6.6f, .release = 0.5f, .cut = 260, .open = 260, .close = 0.5f, .spread = 0.0007f, .send = 0.12f, .wave = WARM });
        /* A phrase, or a rest: what is heard all the time is not heard any more. */
        w->playing = !w->silent && chance(k) < 0.74f;
        w->silent = 0;
        if (w->playing && w->left-- <= 0) phrase_new(w);
        if (w->playing) { int to = w->base + (int)(roll(k) % 3) - 1; w->base = to < 0 ? 1 : to > 7 ? 6 : to; if (chance(k) < 0.35f) { int i = 1 + (int)(roll(k) % (uint32_t)(w->phrase.count - 1)); w->phrase.step[i] += chance(k) < 0.5f ? 1 : -1; } }
    }
    if (in == 8 && chance(k) < 0.6f) { const Chord *c = &CALM[w->chord]; play(w->notes, 34, (Note){ .hz = note((float)c->bass + (chance(k) < 0.5f ? 7 : 12)), .loud = 0.13f, .wait = between(k, 0, 0.03f), .attack = 0.05f, .tau = 1.6f, .hold = 3, .release = 0.4f, .cut = 300, .open = 200, .close = 0.4f, .spread = 0.0007f, .send = 0.15f, .wave = WARM }); }
    if (w->playing) for (int i = 0; i < w->phrase.count; i++) if (w->phrase.at[i] + 2 == in) {
        int n = five(w->base + w->phrase.step[i]);
        float loud = w->phrase.loud[i] * between(k, 0.85f, 1.1f), side = noise(k) * 0.45f;
        while (n > 88) n -= 12;
        while (n < 62) n += 12;
        play(w->notes, 34, (Note){ .hz = note((float)n), .loud = 0.27f * loud, .side = side, .wait = between(k, 0.004f, 0.03f), .attack = 0.004f, .tau = 0.75f * powf(2, (74 - (float)n) / 24), .cut = 900 + 700 * loud, .open = 5200 * loud, .close = 0.22f, .spread = 0.0009f, .send = 0.6f, .wave = WARM });
        play(w->notes, 34, (Note){ .hz = note((float)n + 12) * 1.001f, .loud = 0.06f * loud, .side = -side, .wait = 0.01f, .attack = 0.004f, .tau = 0.4f, .cut = 5000, .send = 0.9f, .wave = ROUND });
    }
    /* The chord once more, one tone after the other, very softly. */
    if (!w->playing && in >= 4 && in % 2 == 0 && chance(k) < 0.5f) {
        const Chord *c = &CALM[w->chord];
        play(w->notes, 34, (Note){ .hz = note((float)c->tones[roll(k) % 4] + 12), .loud = between(k, 0.06f, 0.13f), .side = noise(k) * 0.7f, .wait = between(k, 0, 0.04f), .attack = 0.006f, .tau = 0.9f, .cut = 1400, .open = 3000, .close = 0.25f, .spread = 0.001f, .send = 0.9f, .wave = WARM });
    }
    w->eighth++;
}
static void calm_next(void *me, float *l, float *r) {
    Calm *w = me;
    w->next -= DT;
    if (w->next <= 0) { w->next += 60.0f / 63 / 2; calm_eighth(w); }
    w->sway += DT * 0.11; w->sway -= (int)w->sway;
    float sl[BLOCK] = {0}, sr[BLOCK] = {0}, a, b;
    sound_notes(w->notes, 34, &w->waves, l, r, sl, sr, 1 + 0.0007f * sinf((float)w->sway * TAU));
    for (int n = 0; n < BLOCK; n++) { room_step(&w->room, sl[n], sr[n], &a, &b); l[n] += a * 0.8f; r[n] += b * 0.8f; }
}

/* ---- chase: 140 beats in a minute, a bass that runs, drums, and short horns. Eight bars at a time, and never the same twice. ---- */

enum { KICK, SNARE, HAT, OPEN, CRASH, TOM };
typedef struct { int kind; float loud, side, e, keep, e2, keep2, hz, to, glide; double phase; Bin z[2]; } Drum;
typedef struct {
    Waves waves; Note bass[6], notes[22]; Drum drums[10]; Room room; Luck k;
    int step, bar, part, before, row, riff[16], tune[16], horn[16], beat;
    float next, duck, rise; Bin wind[2];
} Chase;

/* Two bars each: the lowest tone, and three to put on top. */
typedef struct { int bass, tones[3]; } Three;
static const Three ROWS[4][4] = {
    { { 38, { 62, 65, 69 } }, { 34, { 62, 65, 70 } }, { 41, { 60, 65, 69 } }, { 36, { 60, 64, 67 } } },
    { { 38, { 62, 65, 69 } }, { 43, { 62, 67, 70 } }, { 34, { 62, 65, 70 } }, { 33, { 61, 64, 69 } } },
    { { 38, { 62, 65, 69 } }, { 36, { 60, 64, 67 } }, { 34, { 62, 65, 70 } }, { 33, { 61, 64, 69 } } },
    { { 34, { 62, 65, 70 } }, { 36, { 60, 64, 67 } }, { 38, { 62, 65, 69 } }, { 38, { 62, 65, 69 } } },
};
static const int MINOR[7] = { 62, 64, 65, 67, 69, 70, 72 };

static void hit(Chase *w, int kind, float loud, float side) {
    int best = 0;
    for (int i = 1; i < 10; i++) if (w->drums[i].e + w->drums[i].e2 < w->drums[best].e + w->drums[best].e2) best = i;
    static const float tau[6] = { 0.095f, 0.085f, 0.018f, 0.11f, 0.75f, 0.14f }, tau2[6] = { 0.004f, 0.05f, 0.004f, 0.02f, 0.05f, 0.01f };
    Drum d = { .kind = kind, .loud = loud, .side = side, .e = 1, .keep = expf(-1 / (tau[kind] * HZ)), .e2 = 1, .keep2 = expf(-1 / (tau2[kind] * HZ)) };
    d.to = kind == KICK ? 47 : kind == SNARE ? 182 : between(&w->k, 84, 150);
    d.hz = kind == KICK ? 190 : kind == SNARE ? 290 : d.to * 1.7f;
    d.glide = 1 - expf(-1 / ((kind == KICK ? 0.022f : 0.03f) * HZ));
    w->drums[best] = d;
    if (kind == KICK) w->duck = 1;
}
static void sound_drums(Chase *w, float *l, float *r, float *sl, float *sr) {
    static const float send[6] = { 0.02f, 0.3f, 0.06f, 0.12f, 0.35f, 0.25f };
    for (int i = 0; i < 10; i++) {
        Drum *d = &w->drums[i];
        if (d->e + d->e2 < 0.0004f) continue;
        Cut c = d->kind == SNARE ? cut_at(2100, 0.6f) : d->kind == KICK || d->kind == TOM ? cut_at(2600, 0.7f) : cut_at(d->kind == CRASH ? 4200 : 7600, 0.8f);
        float gl = d->loud * (1 - d->side), gr = d->loud * (1 + d->side);
        for (int n = 0; n < BLOCK; n++) {
            float x = noise(&w->k), v, u;
            d->hz += (d->to - d->hz) * d->glide; d->phase += d->hz / HZ; d->phase -= (int)d->phase;
            if (d->kind == KICK || d->kind == TOM) { v = sinf((float)d->phase * TAU) * d->e + sift(&d->z[0], c, x).band * d->e2 * (d->kind == KICK ? 1.3f : 0.6f); u = v; }
            else if (d->kind == SNARE) { float t = sinf((float)d->phase * TAU) * d->e2 * 0.7f; v = t + sift(&d->z[0], c, x).band * d->e * 0.75f; u = t + sift(&d->z[1], c, noise(&w->k)).band * d->e * 0.75f; }
            else { v = sift(&d->z[0], c, x).high * d->e; u = d->kind == CRASH ? sift(&d->z[1], c, noise(&w->k)).high * d->e : v; }
            d->e *= d->keep; d->e2 *= d->keep2;
            v *= gl; u *= gr;
            l[n] += v; r[n] += u; sl[n] += v * send[d->kind]; sr[n] += u * send[d->kind];
        }
    }
}

/* What the next eight bars are made of. 0 runs, 1 is everything, 2 takes a breath, 3 is everything with a tune. */
static void chase_part(Chase *w) {
    Luck *k = &w->k;
    static const int after[4][4] = { { 1, 1, 3, 3 }, { 3, 2, 3, 2 }, { 1, 3, 1, 0 }, { 2, 1, 0, 2 } };
    int to = w->bar == 0 ? 0 : after[w->part][roll(k) % 4];
    w->part = to;
    int row = (int)(roll(k) % 4);
    w->row = row == w->row ? (row + 1) % 4 : row;
    /* Threes against four: it always pushes. */
    static const int accents[3][16] = { { 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 1, 0 }, { 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0 }, { 1, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0 } };
    const int *a = accents[roll(k) % 3];
    for (int i = 0; i < 16; i++) w->riff[i] = a[i] ? 4 + (int)(roll(k) % 3) : chance(k) < 0.72f ? (int)(roll(k) % 3) : -1;
    static const int horns[4][16] = { { 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0 }, { 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0 } };
    memcpy(w->horn, horns[roll(k) % 4], sizeof w->horn);
    /* A tune of two bars, in eighths. -1 is a rest, -2 holds. */
    int at = 2 + (int)(roll(k) % 5);
    for (int i = 0; i < 16; i++) {
        if (i % 8 != 0 && chance(k) < (i % 2 ? 0.62f : 0.34f)) { w->tune[i] = i % 8 == 7 ? -1 : -2; continue; }
        at += (int)(roll(k) % 5) - 2; at = at < 0 ? 1 : at > 9 ? 8 : at;
        w->tune[i] = at;
    }
    w->beat = (int)(roll(k) % 3);
}
static void chase_step(Chase *w) {
    Luck *k = &w->k;
    int s = w->step % 16, bar = w->bar % 8, part;
    if (s == 0 && bar == 0) { chase_part(w); if (w->bar) hit(w, CRASH, 0.13f, -0.2f); }
    part = w->part;
    const Three *c = &ROWS[w->row][bar / 2];
    int full = part == 1 || part == 3, last = bar == 7;
    /* Drums. */
    static const int kicks[3][16] = { { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 }, { 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0 }, { 1, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 0 } };
    if (part != 2 ? kicks[part ? w->beat : 0][s] : s == 0 && !last) hit(w, KICK, part ? 0.36f : 0.3f, 0);
    if (full && (s == 4 || s == 12) && !(last && s == 12)) hit(w, SNARE, 0.4f, 0.03f);
    if (full && s % 4 != 0 && s % 2 == 1 && chance(k) < 0.09f) hit(w, SNARE, 0.09f, 0.03f);
    if (last && s >= 8 && part != 0) { if (chance(k) < 0.8f) hit(w, s >= 12 && part != 2 ? SNARE : TOM, 0.13f + 0.022f * (float)(s - 8), s % 4 < 2 ? -0.3f : 0.3f); }
    if (part != 2) { float soft_ = s % 4 == 0 ? 0.6f : s % 2 == 0 ? 1 : 0.42f; if (s % 2 == 0 || full) hit(w, HAT, 0.11f * soft_ * between(k, 0.8f, 1.15f), 0.3f); if (full && s % 8 == 6) hit(w, OPEN, 0.06f, 0.3f); }
    else if (s % 4 == 2) hit(w, HAT, 0.08f, 0.3f);
    /* The bass runs in sixteenths, and leaves room for the kick. */
    if (part != 2 || s % 4 == 0) {
        int up = s % 8 == 3 || s % 8 == 6 ? 12 : s == 15 && chance(k) < 0.5f ? 10 : 0;
        float loud = (s % 4 == 0 ? 1.0f : s % 2 == 0 ? 0.8f : 0.62f) * between(k, 0.92f, 1.05f);
        play(w->bass, 6, (Note){ .hz = note((float)(c->bass + up)), .loud = 0.27f * loud, .attack = 0.003f, .tau = part == 2 ? 0.3f : 0.12f, .keep = 0.1f, .hold = part == 2 ? 0.35f : 0.085f, .release = 0.018f, .cut = 170, .open = (full ? 1500.0f : 900.0f) * loud, .close = 0.05f, .q = 1.5f, .spread = 0.0016f, .send = 0.03f, .wave = SHARP });
    }
    /* What runs above it. */
    int r = w->riff[(s + (bar % 4 == 3 ? 2 : 0)) % 16];
    if (r >= 0 && part != 2) {
        float loud = r >= 4 ? 1 : 0.5f; int t = r >= 4 ? r - 4 : r;
        play(w->notes, 22, (Note){ .hz = note((float)(c->tones[t] + (r >= 4 ? 12 : 0))), .loud = 0.2f * loud, .side = s % 2 ? 0.45f : -0.45f, .wait = between(k, 0, 0.004f), .attack = 0.002f, .tau = 0.085f, .hold = 0.16f, .release = 0.04f, .cut = 600, .open = 3000 * loud + 700.0f * (float)bar / 8, .close = 0.05f, .q = 1.3f, .spread = 0.003f, .send = 0.32f, .wave = SHARP });
    }
    /* Strings under it all when it takes a breath. */
    if (part == 2 && s == 0 && bar % 2 == 0) for (int i = 0; i < 3; i++) play(w->notes, 22, (Note){ .hz = note((float)c->tones[i]), .loud = 0.13f, .side = 0.5f * (float)(i - 1), .attack = 0.3f, .tau = 2, .keep = 0.8f, .hold = 3.25f, .release = 0.15f, .cut = 700 + 260.0f * (float)bar, .spread = 0.004f, .send = 0.4f, .wave = SHARP });
    /* Horns. */
    if (full && w->horn[s] && (bar % 2 == 1 || (part == 1 && bar % 4 == 2))) for (int i = 0; i < 3; i++) for (int j = 0; j < 2; j++)
        play(w->notes, 22, (Note){ .hz = note((float)c->tones[i] - (j ? 12 : 0)) * (j ? 1.002f : 0.999f), .loud = 0.13f, .side = 0.4f * (float)(i - 1), .wait = between(k, 0, 0.007f), .attack = 0.012f, .tau = 0.25f, .keep = 0.3f, .hold = 0.15f, .release = 0.05f, .cut = 500, .open = 3600, .close = 0.12f, .spread = 0.0035f, .send = 0.45f, .wave = SHARP });
    /* The tune. */
    if (part == 3 && s % 2 == 0) {
        int i = s / 2 + (bar % 2) * 8, t = w->tune[i];
        if (t >= 0) {
            int n = MINOR[t % 7] + 12 * (t / 7), length = 1;
            while (i + length < 16 && w->tune[i + length] == -2) length++;
            /* On the beat it belongs to the chord. */
            if (i % 4 == 0) { int near = 99, best = n; for (int j = 0; j < 9; j++) { int q = c->tones[j % 3] + 12 * (j / 3), d = q > n ? q - n : n - q; if (d < near) { near = d; best = q; } } n = best; }
            if (c->bass == 33 && n % 12 == 0) n += 1;
            float hold = (float)length * 60 / 140 / 2 * 0.86f;
            play(w->notes, 22, (Note){ .hz = note((float)n), .loud = 0.24f, .side = -0.1f, .wait = 0.004f, .attack = 0.014f, .tau = 0.5f, .keep = 0.55f, .hold = hold, .release = 0.05f, .cut = 1100, .open = 2400, .close = 0.18f, .spread = 0.0028f, .send = 0.4f, .wave = SHARP });
        }
    }
    if (++w->step % 16 == 0) w->bar++;
}
static void chase_begin(void *me, uint64_t seed) {
    Chase *w = me;
    w->k = luck(seed);
    w->row = -1;
    waves_make(&w->waves);
    room_set(&w->room, 1.25f, 0.45f);
}
static void chase_next(void *me, float *l, float *r) {
    Chase *w = me;
    w->next -= DT;
    if (w->next <= 0) { w->next += 60.0f / 140 / 4; chase_step(w); }
    float sl[BLOCK] = {0}, sr[BLOCK] = {0}, bl[BLOCK] = {0}, br[BLOCK] = {0}, a, b;
    sound_notes(w->bass, 6, &w->waves, bl, br, sl, sr, 1);
    sound_notes(w->notes, 22, &w->waves, bl, br, sl, sr, 1);
    /* The rest gives way for a moment when the kick comes. */
    for (int n = 0; n < BLOCK; n++) { float g = 1 - 0.42f * w->duck; w->duck *= 0.99975f; l[n] += bl[n] * g; r[n] += br[n] * g; }
    sound_drums(w, l, r, sl, sr);
    /* Air that rises into the next part. */
    int in = w->step % 128;
    float up = w->part == 2 && in >= 64 ? (float)(in - 64) / 64 : 0;
    w->rise += (up - w->rise) * 0.02f;
    if (w->rise > 0.001f) {
        Cut c = cut_at(500 + 5000 * w->rise * w->rise, 1.6f);
        for (int n = 0; n < BLOCK; n++) { l[n] += sift(&w->wind[0], c, noise(&w->k)).band * 0.07f * w->rise; r[n] += sift(&w->wind[1], c, noise(&w->k)).band * 0.07f * w->rise; }
    }
    for (int n = 0; n < BLOCK; n++) { room_step(&w->room, sl[n], sr[n], &a, &b); l[n] += a * 0.6f; r[n] += b * 0.6f; }
}

const Kind MUSIC[2] = {
    { .name = "calm", .size = sizeof(Calm), .begin = calm_begin, .next = calm_next, .gain = 0.955f, .wide = 0.9f },
    { .name = "chase", .size = sizeof(Chase), .begin = chase_begin, .next = chase_next, .gain = 0.638f, .wide = 1.15f },
};
