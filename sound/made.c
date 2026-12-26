/* The built-in sounds, worked out from numbers: hits, tones and noise in the shapes that real things give them.
   All tones belong to D major, so that a coin fits to the music that plays. */
#include "made.h"
#include <math.h>
#include <string.h>

#define TAU 6.28318530718f

static float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float soft(float x) { x = clampf(x, 0, 1); return x * x * (3 - 2 * x); }

Cut cut_at(float hz, float q) {
    float g = tanf(3.14159265f * clampf(hz, 10, 21000) / HZ), k = 1.0f / q, a1 = 1.0f / (1.0f + g * (g + k));
    return (Cut){ k, a1, g * a1, g * g * a1 };
}

/* Eight echoes of different length that feed each other. */
static const uint32_t length_of[8] = { 1423, 1663, 1879, 2141, 2411, 2741, 3083, 3467 };
void room_set(Room *r, float seconds, float dark) {
    memset(r, 0, sizeof *r);
    r->keep = powf(0.001f, 2350.0f / HZ / seconds);
    r->dark = 0.15f + 0.75f * dark;
    for (int i = 0; i < 8; i++) r->off[i] = 62 + 60 * sinf((float)i * 2.4f);
}
void room_step(Room *r, float l, float r_in, float *wet_l, float *wet_r) {
    float v[8], sum = 0;
    if (r->at % 256 == 0) for (int i = 0; i < 8; i++) {
        float t = (float)(r->at % (HZ * 600)) / HZ, to = 62 + 60 * sinf(TAU * t * (0.13f + 0.041f * (float)i) + (float)i * 2.4f);
        r->slide[i] = (to - r->off[i]) / 256;
    }
    for (int i = 0; i < 8; i++) {
        r->off[i] += r->slide[i];
        uint32_t whole = (uint32_t)r->off[i], from = r->at - length_of[i] - whole;
        float part = r->off[i] - (float)whole, x = r->line[i][from & 4095];
        x += (r->line[i][(from - 1) & 4095] - x) * part;
        r->dull[i] += (x - r->dull[i]) * (1.0f - r->dark);
        v[i] = r->dull[i] * r->keep;
        sum += v[i];
    }
    sum *= 0.25f;
    for (int i = 0; i < 8; i++) r->line[i][r->at & 4095] = v[i] - sum + (i & 1 ? r_in : l) * 0.5f;
    r->at++;
    *wet_l = v[0] - v[2] + v[4] - v[7];
    *wet_r = v[1] - v[3] + v[5] - v[6];
}

/* What a sound that ends is made of. Times in seconds, `side` from -1, left, to 1, right. */

typedef struct { float at, hz, bend, bend_for, loud, attack, tau, side, second, third; } Tone;
/* Falls or rises from `bend` times its pitch, and dies away. `second` and `third` are the overtones. */
static void tone(float *out, uint32_t n, Tone t) {
    uint32_t from = (uint32_t)(t.at * HZ);
    double phase = 0;
    float l = cosf((t.side + 1) * TAU / 8) * 1.414f * t.loud, r = sinf((t.side + 1) * TAU / 8) * 1.414f * t.loud;
    for (uint32_t i = from; i < n; i++) {
        float s = (float)(i - from) / HZ, e = expf(-s / t.tau) * soft(s / t.attack);
        if (s > t.attack && e < 1e-5f) break;
        float hz = t.hz * (t.bend > 0 ? powf(t.bend, expf(-s / t.bend_for)) : 1);
        phase += hz / HZ;
        float p = (float)(phase - floor(phase)) * TAU, x = sinf(p) + t.second * sinf(2 * p) + t.third * sinf(3 * p);
        out[2 * i] += x * e * l; out[2 * i + 1] += x * e * r;
    }
}

enum { LOW, BAND, HIGH };
typedef struct { float at, hz, to, glide, q, loud, attack, tau, side, wide; int part; } Puff;
/* Noise through a filter that moves from `hz` to `to` in `glide` seconds. As loud at every pitch and width. */
static void puff(float *out, uint32_t n, Luck *k, Puff p) {
    uint32_t from = (uint32_t)(p.at * HZ);
    float l = cosf((p.side + 1) * TAU / 8) * 1.414f * p.loud, r = sinf((p.side + 1) * TAU / 8) * 1.414f * p.loud;
    Bin zl = {0}, zr = {0};
    Cut c = {0};
    float even = 1;
    for (uint32_t i = from; i < n; i++) {
        float s = (float)(i - from) / HZ, e = expf(-s / p.tau) * soft(s / p.attack);
        if (s > p.attack && e < 1e-5f) break;
        if ((i - from) % 16 == 0) {
            float hz = p.to > 0 ? p.hz * powf(p.to / p.hz, soft(s / p.glide)) : p.hz;
            c = cut_at(hz, p.q);
            even = p.part == HIGH ? 1 : sqrtf(24000.0f / (hz * (p.part == LOW ? 1.1f : 1.57f / p.q)));
            if (even < 1) even = 1;
        }
        float m = noise(k), a = m + (noise(k) - m) * p.wide, b = m + (noise(k) - m) * p.wide;
        Parts x = sift(&zl, c, a), y = sift(&zr, c, b);
        float u = p.part == LOW ? x.low : p.part == BAND ? x.band : x.high, v = p.part == LOW ? y.low : p.part == BAND ? y.band : y.high;
        out[2 * i] += u * e * l * even; out[2 * i + 1] += v * e * r * even;
    }
}

/* Puts everything so far into a room. */
static void in_room(float *out, uint32_t n, float seconds, float dark, float wet) {
    static _Thread_local Room r;
    room_set(&r, seconds, dark);
    for (uint32_t i = 0; i < n; i++) {
        float a, b;
        room_step(&r, out[2 * i], out[2 * i + 1], &a, &b);
        out[2 * i] += a * wet; out[2 * i + 1] += b * wet;
    }
}

/* Something hard that is struck: tones that belong together as in wood, glass or metal, high ones shorter. */
static void struck(float *out, uint32_t n, float at, float hz, float loud, float tau, const float (*parts)[3], int count, float side) {
    for (int i = 0; i < count; i++) tone(out, n, (Tone){ .at = at, .hz = hz * parts[i][0], .loud = loud * parts[i][1], .attack = 0.0012f, .tau = tau * parts[i][2], .side = side });
}
static const float WOOD[5][3] = { { 1, 1, 1 }, { 2.42f, 0.55f, 0.6f }, { 3.9f, 0.3f, 0.34f }, { 5.85f, 0.16f, 0.2f }, { 8.1f, 0.08f, 0.13f } };
static const float BOX[7][3] = { { 1, 1, 1 }, { 1.58f, 0.8f, 0.8f }, { 2.24f, 0.75f, 0.62f }, { 2.92f, 0.5f, 0.48f }, { 3.6f, 0.42f, 0.38f }, { 5.1f, 0.25f, 0.25f }, { 7.3f, 0.12f, 0.16f } };
static const float BELL[7][3] = { { 1, 1, 1 }, { 1.0021f, 0.2f, 0.7f }, { 2.0f, 0.34f, 0.62f }, { 3.01f, 0.16f, 0.4f }, { 4.17f, 0.12f, 0.28f }, { 5.43f, 0.07f, 0.18f }, { 6.8f, 0.04f, 0.12f } };
static const float MALLET[4][3] = { { 1, 1, 1 }, { 3.93f, 0.22f, 0.22f }, { 9.4f, 0.05f, 0.08f }, { 0.5f, 0.12f, 0.8f } };

static float note(float n) { return 440.0f * powf(2, (n - 69) / 12); }

static void make_click(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(100 + form);
    float up = form ? 1.06f : 1;
    struck(o, n, 0, 940 * up, 0.5f, 0.016f, WOOD, 4, 0);
    tone(o, n, (Tone){ .hz = 330 * up, .bend = 1.6f, .bend_for = 0.006f, .loud = 0.35f, .attack = 0.001f, .tau = 0.014f });
    puff(o, n, &k, (Puff){ .hz = 3800, .q = 0.8f, .loud = 0.14f, .attack = 0.0004f, .tau = 0.0022f, .part = BAND });
}

/* A shoe on firm ground: the heel, then the sole that rolls down, and a little dust under it. */
static void make_step(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(200 + form);
    float body = between(&k, 92, 124), toe = between(&k, 0.062f, 0.098f), hard = between(&k, 0.75f, 1.2f), side = form & 1 ? 0.12f : -0.12f;
    tone(o, n, (Tone){ .hz = body, .bend = 1.9f, .bend_for = 0.012f, .loud = 0.4f, .attack = 0.002f, .tau = 0.02f, .side = side, .second = 0.3f });
    /* What the floor and the shoe answer: a few short notes that nobody hears as notes. */
    for (int i = 0; i < 6; i++) {
        float hz = 190 * powf(2, 0.42f * (float)i + between(&k, -0.18f, 0.18f)), loud = between(&k, 0.55f, 1) * powf(0.8f, (float)i);
        puff(o, n, &k, (Puff){ .hz = hz, .q = 3.5f, .loud = 0.38f * loud, .attack = 0.0012f, .tau = 0.022f * powf(0.84f, (float)i), .side = side, .wide = 0.15f, .part = BAND });
        puff(o, n, &k, (Puff){ .at = toe + between(&k, 0, 0.007f), .hz = hz * between(&k, 1.3f, 1.6f), .q = 3, .loud = 0.17f * loud, .attack = 0.003f, .tau = 0.017f, .side = side, .wide = 0.25f, .part = BAND });
    }
    puff(o, n, &k, (Puff){ .hz = between(&k, 1700, 2600), .q = 0.7f, .loud = 0.25f * hard, .attack = 0.0008f, .tau = 0.006f, .side = side, .wide = 0.3f, .part = BAND });
    puff(o, n, &k, (Puff){ .at = toe * 0.55f, .hz = between(&k, 2400, 3600), .q = 0.6f, .loud = 0.075f * hard, .attack = 0.014f, .tau = 0.03f, .side = side, .wide = 0.6f, .part = BAND });
    for (int i = 0; i < 9; i++)
        puff(o, n, &k, (Puff){ .at = between(&k, 0.004f, 0.15f), .hz = between(&k, 2200, 6500), .q = 2.5f, .loud = between(&k, 0.03f, 0.12f), .attack = 0.0005f, .tau = between(&k, 0.0012f, 0.004f), .side = side + noise(&k) * 0.3f, .part = BAND });
    in_room(o, n, 0.22f, 0.6f, 0.16f);
}

static void make_land(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(300 + form);
    float second = between(&k, 0.016f, 0.032f), body = between(&k, 60, 72);
    for (int i = 0; i < 2; i++) {
        float at = (float)i * second, l = i ? 0.72f : 1, side = i ? 0.2f : -0.2f;
        tone(o, n, (Tone){ .at = at, .hz = body * (1 + 0.12f * (float)i), .bend = 2.3f, .bend_for = 0.03f, .loud = 0.52f * l, .attack = 0.002f, .tau = 0.045f, .side = side * 0.5f, .second = 0.4f, .third = 0.15f });
        for (int j = 0; j < 6; j++)
            puff(o, n, &k, (Puff){ .at = at, .hz = 130 * powf(2, 0.5f * (float)j + between(&k, -0.2f, 0.2f)), .q = 2.6f, .loud = 0.42f * l * powf(0.78f, (float)j), .attack = 0.0015f, .tau = 0.045f * powf(0.8f, (float)j), .side = side, .wide = 0.2f, .part = BAND });
        puff(o, n, &k, (Puff){ .at = at, .hz = between(&k, 1300, 1900), .q = 0.7f, .loud = 0.26f * l, .attack = 0.001f, .tau = 0.011f, .side = side, .wide = 0.3f, .part = BAND });
    }
    puff(o, n, &k, (Puff){ .at = 0.02f, .hz = 2600, .to = 1500, .glide = 0.2f, .q = 0.6f, .loud = 0.085f, .attack = 0.03f, .tau = 0.07f, .wide = 0.8f, .part = BAND });
    for (int i = 0; i < 14; i++)
        puff(o, n, &k, (Puff){ .at = 0.02f + 0.24f * powf(chance(&k), 1.6f), .hz = between(&k, 1800, 5500), .q = 2.5f, .loud = between(&k, 0.02f, 0.1f), .attack = 0.0005f, .tau = between(&k, 0.0015f, 0.005f), .side = noise(&k) * 0.6f, .part = BAND });
    in_room(o, n, 0.3f, 0.65f, 0.18f);
}

/* Up on the toes, and the air that is left behind. */
static void make_jump(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(400 + form);
    float up = powf(2, (float)((int)form - 1) * 0.7f / 12);
    double phase = 0;
    for (uint32_t i = 0; i < n; i++) {
        float s = (float)i / HZ, hz = up * (247 + 270 * soft(s / 0.15f) + 420 * s), e = soft(s / 0.012f) * expf(-s / 0.072f);
        phase += hz / HZ;
        float p = (float)(phase - floor(phase)) * TAU, x = (sinf(p) + 0.22f * sinf(2 * p) + 0.1f * sinf(3 * p)) * e * 0.55f;
        o[2 * i] += x; o[2 * i + 1] += x;
    }
    puff(o, n, &k, (Puff){ .hz = 520, .to = 2500, .glide = 0.17f, .q = 1.3f, .loud = 0.34f, .attack = 0.05f, .tau = 0.06f, .wide = 0.7f, .part = BAND });
    tone(o, n, (Tone){ .hz = 120, .bend = 1.5f, .bend_for = 0.015f, .loud = 0.35f, .attack = 0.002f, .tau = 0.022f });
    puff(o, n, &k, (Puff){ .hz = 900, .q = 0.7f, .loud = 0.14f, .attack = 0.001f, .tau = 0.012f, .part = BAND });
    in_room(o, n, 0.35f, 0.5f, 0.14f);
}

static void make_coin(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(500 + form);
    float cents = (float)((int)(form % 5) - 2) * 0.05f, gap = between(&k, 0.062f, 0.074f), side = noise(&k) * 0.18f;
    struck(o, n, 0, note(81 + cents), 0.42f, 0.13f, BELL, 7, -side);
    struck(o, n, gap, note(90 + cents), 0.6f, 0.34f, BELL, 7, side);
    struck(o, n, gap + 0.002f, note(78 + cents), 0.1f, 0.22f, BELL, 3, side);
    puff(o, n, &k, (Puff){ .hz = 7200, .q = 1.2f, .loud = 0.06f, .attack = 0.0005f, .tau = 0.004f, .side = -side, .part = BAND });
    puff(o, n, &k, (Puff){ .at = gap, .hz = 8200, .q = 1.2f, .loud = 0.08f, .attack = 0.0005f, .tau = 0.006f, .side = side, .part = BAND });
    in_room(o, n, 0.9f, 0.35f, 0.16f);
}

/* Strings and horns, far away: a chord that swells. */
static void chord(float *o, uint32_t n, float at, float length, const float *notes, int count, float loud, float rise, float bright) {
    uint32_t from = (uint32_t)(at * HZ);
    for (int c = 0; c < count; c++) {
        Luck k = luck((uint64_t)(notes[c] * 10) + 7);
        for (int v = 0; v < 3; v++) {
            double phase = chance(&k);
            float hz = note(notes[c] + (float)(v - 1) * 0.07f), side = (float)(v - 1) * 0.7f;
            float l = cosf((side + 1) * TAU / 8) * loud, r = sinf((side + 1) * TAU / 8) * loud;
            Bin z = {0}, y = {0};
            Cut cut = {0};
            for (uint32_t i = from; i < n; i++) {
                float s = (float)(i - from) / HZ, e = soft(s / rise) * (s > length ? expf(-(s - length) / 0.32f) : 1);
                if (s > length && e < 1e-4f) break;
                if ((i - from) % 32 == 0) cut = cut_at(clampf(hz * (1.2f + bright * e), 60, 9000), 0.6f);
                phase += hz * (1 + 0.0022f * sinf(TAU * (4.9f + 0.3f * (float)v) * s) * soft(s / 0.5f)) / HZ;
                float p = (float)(phase - floor(phase)), x = 2 * p - 1;
                x = sift(&y, cut, sift(&z, cut, x).low).low * e;
                o[2 * i] += x * l; o[2 * i + 1] += x * r;
            }
        }
    }
}

static void make_win(float *o, uint32_t n, uint32_t form) {
    (void)form;
    static const float run[4] = { 74, 78, 81, 86 }, at[4] = { 0, 0.125f, 0.25f, 0.42f };
    for (int i = 0; i < 4; i++) {
        float long_ = i == 3 ? 0.62f : 0.24f;
        struck(o, n, at[i], note(run[i]), 0.5f, long_, MALLET, 4, -0.3f + 0.2f * (float)i);
        struck(o, n, at[i], note(run[i] + 12), 0.13f, long_ * 0.8f, BELL, 6, 0.3f - 0.2f * (float)i);
    }
    static const float home[5] = { 50, 57, 66, 69, 74 }, lift[4] = { 55, 62, 71, 74 };
    chord(o, n, 0, 0.36f, lift, 4, 0.16f, 0.14f, 3.5f);
    chord(o, n, 0.42f, 1.0f, home, 5, 0.22f, 0.05f, 5.0f);
    tone(o, n, (Tone){ .at = 0.42f, .hz = note(38), .bend = 1.5f, .bend_for = 0.03f, .loud = 0.5f, .attack = 0.004f, .tau = 0.4f, .second = 0.3f });
    static const float glitter[6] = { 90, 93, 98, 93, 98, 102 };
    for (int i = 0; i < 6; i++) struck(o, n, 0.62f + 0.085f * (float)i, note(glitter[i]), 0.075f, 0.3f, BELL, 4, i & 1 ? 0.6f : -0.6f);
    in_room(o, n, 1.7f, 0.45f, 0.24f);
}

static void make_lose(float *o, uint32_t n, uint32_t form) {
    (void)form;
    static const float down[4] = { 69, 65, 64, 62 }, at[4] = { 0, 0.21f, 0.42f, 0.7f };
    for (int i = 0; i < 4; i++) {
        float last = i == 3 ? 0.55f : 0.2f;
        struck(o, n, at[i], note(down[i] - 12), 0.55f, last * 1.2f, MALLET, 4, 0.1f * (float)(i - 1));
        tone(o, n, (Tone){ .at = at[i], .hz = note(down[i] - 12) * (i == 3 ? 0.985f : 1), .bend = i == 3 ? 1.0155f : 1.004f, .bend_for = i == 3 ? 0.35f : 0.05f, .loud = 0.32f, .attack = 0.02f, .tau = last, .second = 0.35f, .third = 0.12f });
    }
    static const float dim[3] = { 50, 53, 57 };
    chord(o, n, 0.7f, 0.7f, dim, 3, 0.15f, 0.12f, 1.6f);
    tone(o, n, (Tone){ .at = 0.7f, .hz = note(38), .bend = 1.06f, .bend_for = 0.3f, .loud = 0.42f, .attack = 0.01f, .tau = 0.5f, .second = 0.4f });
    in_room(o, n, 1.6f, 0.7f, 0.24f);
}

static void make_hurt(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(800 + form);
    float body = between(&k, 0.92f, 1.08f);
    tone(o, n, (Tone){ .hz = 88 * body, .bend = 2.6f, .bend_for = 0.022f, .loud = 0.5f, .attack = 0.0015f, .tau = 0.034f, .second = 0.4f });
    puff(o, n, &k, (Puff){ .hz = 1500, .to = 500, .glide = 0.05f, .q = 0.8f, .loud = 0.55f, .attack = 0.001f, .tau = 0.016f, .wide = 0.3f, .part = BAND });
    /* A voice without words. */
    double phase = 0;
    Bin z[3] = {0};
    Cut c[3] = { cut_at(560 * body, 5), cut_at(1080 * body, 7), cut_at(2450 * body, 8) };
    static const float share[3] = { 1, 0.6f, 0.22f };
    for (uint32_t i = 0; i < n; i++) {
        float s = (float)i / HZ - 0.012f;
        if (s < 0) continue;
        float hz = body * (128 + 120 * expf(-s / 0.075f)), e = soft(s / 0.012f) * expf(-s / 0.07f);
        phase += hz * (1 + 0.012f * noise(&k)) / HZ;
        float p = (float)(phase - floor(phase)), x = (2 * p - 1) + 0.25f * noise(&k), v = 0;
        for (int j = 0; j < 3; j++) v += sift(&z[j], c[j], x).band * share[j];
        o[2 * i] += v * e * 1.9f; o[2 * i + 1] += v * e * 1.9f;
    }
    in_room(o, n, 0.3f, 0.6f, 0.12f);
}

static void make_shoot(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(900 + form);
    float up = between(&k, 0.94f, 1.07f);
    tone(o, n, (Tone){ .hz = 150 * up, .bend = 11, .bend_for = 0.055f, .loud = 0.7f, .attack = 0.001f, .tau = 0.045f, .second = 0.35f, .third = 0.2f });
    tone(o, n, (Tone){ .hz = 78, .bend = 2.4f, .bend_for = 0.02f, .loud = 0.4f, .attack = 0.0015f, .tau = 0.032f });
    puff(o, n, &k, (Puff){ .hz = 5200 * up, .to = 700, .glide = 0.12f, .q = 0.9f, .loud = 0.42f, .attack = 0.0008f, .tau = 0.036f, .wide = 0.35f, .part = BAND });
    puff(o, n, &k, (Puff){ .hz = 3500, .q = 0.7f, .loud = 0.3f, .attack = 0.0003f, .tau = 0.003f, .part = HIGH });
    in_room(o, n, 0.5f, 0.5f, 0.2f);
}

/* A latch, wood that slides and rubs, and the stop at the end. */
static void make_door(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(1000 + form);
    const float end = 0.74f;
    struck(o, n, 0, 610, 0.3f, 0.018f, WOOD, 5, -0.25f);
    puff(o, n, &k, (Puff){ .hz = 2900, .q = 1.2f, .loud = 0.24f, .attack = 0.0006f, .tau = 0.007f, .side = -0.25f, .part = BAND });
    struck(o, n, 0.058f, 470, 0.34f, 0.022f, WOOD, 5, -0.25f);
    puff(o, n, &k, (Puff){ .at = 0.058f, .hz = 2100, .q = 1.0f, .loud = 0.22f, .attack = 0.0006f, .tau = 0.009f, .side = -0.25f, .part = BAND });
    /* What rubs, sticks and lets go, many times a second. */
    Bin z[5] = {0};
    Cut c[5];
    static const float body[5] = { 210, 390, 760, 1320, 2500 }, share[5] = { 0.9f, 1, 0.55f, 0.35f, 0.18f };
    for (int j = 0; j < 5; j++) c[j] = cut_at(body[j] * (form ? 1.07f : 1), j < 2 ? 5 : 8);
    float next = 0, hit = 0;
    Bin zl = {0}, zr = {0};
    for (uint32_t i = 0; i < n; i++) {
        float s = (float)i / HZ - 0.1f;
        if (s < 0 || s > end) continue;
        float speed = soft(s / 0.16f) * soft((end - s) / 0.2f), x = 0;
        if (s >= next) { hit = between(&k, 0.35f, 1) * speed; next = s + between(&k, 0.8f, 1.25f) / (22 + 40 * speed); }
        x = hit * noise(&k); hit *= 0.988f;
        float v = 0;
        for (int j = 0; j < 5; j++) v += sift(&z[j], c[j], x).band * share[j];
        Cut slide = cut_at(420 + 380 * speed, 0.8f);
        float l = sift(&zl, slide, noise(&k)).band, r = sift(&zr, slide, noise(&k)).band, side = -0.2f + 0.4f * s / end;
        o[2 * i] += v * 0.85f * (1 - side) + l * 0.42f * speed;
        o[2 * i + 1] += v * 0.85f * (1 + side) + r * 0.42f * speed;
    }
    const float stop = 0.1f + end - 0.03f;
    tone(o, n, (Tone){ .at = stop, .hz = 84, .bend = 1.7f, .bend_for = 0.02f, .loud = 0.85f, .attack = 0.002f, .tau = 0.06f, .second = 0.3f, .side = 0.15f });
    struck(o, n, stop, 215, 0.32f, 0.05f, WOOD, 5, 0.2f);
    puff(o, n, &k, (Puff){ .at = stop, .hz = 900, .q = 0.7f, .loud = 0.36f, .attack = 0.001f, .tau = 0.02f, .side = 0.15f, .wide = 0.3f, .part = BAND });
    in_room(o, n, 0.7f, 0.6f, 0.22f);
}

static void make_explosion(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(1100 + form);
    puff(o, n, &k, (Puff){ .hz = 2500, .q = 0.6f, .loud = 0.9f, .attack = 0.0006f, .tau = 0.012f, .wide = 0.5f, .part = HIGH });
    puff(o, n, &k, (Puff){ .hz = 5200, .to = 240, .glide = 0.55f, .q = 0.6f, .loud = 1.0f, .attack = 0.002f, .tau = 0.2f, .wide = 0.7f, .part = LOW });
    puff(o, n, &k, (Puff){ .at = 0.03f, .hz = 700, .to = 130, .glide = 1.2f, .q = 0.6f, .loud = 0.55f, .attack = 0.05f, .tau = 0.55f, .wide = 0.8f, .part = LOW });
    tone(o, n, (Tone){ .hz = between(&k, 34, 40), .bend = 3.4f, .bend_for = 0.07f, .loud = 1.1f, .attack = 0.002f, .tau = 0.3f, .second = 0.35f });
    /* The voice of the fire ball: a second push, a little later. */
    puff(o, n, &k, (Puff){ .at = between(&k, 0.07f, 0.12f), .hz = 1500, .to = 300, .glide = 0.4f, .q = 0.8f, .loud = 0.5f, .attack = 0.025f, .tau = 0.16f, .side = noise(&k) * 0.4f, .wide = 0.7f, .part = BAND });
    for (uint32_t i = 0; i < 2 * n; i++) o[i] = tanhf(o[i] * 1.7f) / 1.7f;
    /* What comes down again. */
    for (int i = 0; i < 46; i++) {
        float at = 0.22f + 1.5f * powf(chance(&k), 1.6f), l = between(&k, 0.03f, 0.17f) * expf(-(at - 0.2f) / 0.8f);
        puff(o, n, &k, (Puff){ .at = at, .hz = between(&k, 500, 3600), .q = 3, .loud = l, .attack = 0.0006f, .tau = between(&k, 0.003f, 0.016f), .side = noise(&k) * 0.9f, .part = BAND });
    }
    in_room(o, n, 1.9f, 0.75f, 0.3f);
}

/* Something falls into water: the slap, the spray, and bubbles that ring as they come up. */
static void make_splash(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(1200 + form);
    puff(o, n, &k, (Puff){ .hz = 1100, .to = 2600, .glide = 0.07f, .q = 0.6f, .loud = 0.6f, .attack = 0.004f, .tau = 0.05f, .wide = 0.6f, .part = BAND });
    puff(o, n, &k, (Puff){ .at = 0.03f, .hz = 3200, .to = 1700, .glide = 0.6f, .q = 0.6f, .loud = 0.36f, .attack = 0.06f, .tau = 0.17f, .wide = 0.9f, .part = BAND });
    tone(o, n, (Tone){ .hz = 130, .bend = 1.9f, .bend_for = 0.02f, .loud = 0.6f, .attack = 0.003f, .tau = 0.05f });
    tone(o, n, (Tone){ .at = 0.075f, .hz = 430, .bend = 0.42f, .bend_for = 0.05f, .loud = 0.4f, .attack = 0.018f, .tau = 0.05f });
    for (int i = 0; i < 70; i++) {
        float at = 0.05f + 0.95f * powf(chance(&k), 1.7f), hz = 420 * powf(2, between(&k, 0, 2.7f));
        tone(o, n, (Tone){ .at = at, .hz = hz * 1.25f, .bend = 0.8f, .bend_for = between(&k, 0.01f, 0.03f), .loud = between(&k, 0.03f, 0.2f) * expf(-at / 0.55f), .attack = 0.0015f, .tau = between(&k, 0.006f, 0.02f) * powf(700 / hz, 0.4f), .side = noise(&k) * 0.8f });
    }
    for (int i = 0; i < 60; i++) {
        float at = 0.12f + 0.9f * chance(&k);
        puff(o, n, &k, (Puff){ .at = at, .hz = between(&k, 2500, 7500), .q = 3, .loud = between(&k, 0.01f, 0.09f) * expf(-at / 0.5f), .attack = 0.0005f, .tau = between(&k, 0.001f, 0.004f), .side = noise(&k), .part = BAND });
    }
    in_room(o, n, 0.8f, 0.5f, 0.2f);
}

/* Two things that bump into each other. */
static void make_knock(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(1300 + form);
    float hz = between(&k, 168, 236);
    struck(o, n, 0, hz, 0.42f, between(&k, 0.03f, 0.042f), BOX, 7, noise(&k) * 0.1f);
    tone(o, n, (Tone){ .hz = between(&k, 86, 104), .bend = 1.7f, .bend_for = 0.012f, .loud = 0.32f, .attack = 0.0015f, .tau = 0.026f });
    puff(o, n, &k, (Puff){ .hz = between(&k, 1100, 1900), .q = 0.7f, .loud = 0.32f, .attack = 0.0006f, .tau = 0.006f, .wide = 0.2f, .part = BAND });
    if (form & 1) struck(o, n, between(&k, 0.028f, 0.05f), hz * 1.12f, 0.15f, 0.028f, BOX, 6, noise(&k) * 0.2f);
    in_room(o, n, 0.3f, 0.6f, 0.15f);
}

/* The horn of a car: two plates of steel a third apart, that buzz for as long as somebody presses. */
static void make_horn(float *o, uint32_t n, uint32_t form) {
    static const float hz[2] = { 415, 508 };
    float held = form ? 0.19f : 0.42f;
    double phase[2] = { 0, 0 };
    for (uint32_t i = 0; i < n; i++) {
        float s = (float)i / HZ, e = soft(s / 0.012f) * (s > held ? expf(-(s - held) / 0.018f) : 1), x = 0;
        if (s > held && e < 1e-5f) break;
        for (int k = 0; k < 2; k++) {
            phase[k] += hz[k] * (1 - 0.03f * expf(-s / 0.02f)) / HZ;
            float p = (float)(phase[k] - floor(phase[k])) * TAU;
            for (int h = 1; h <= 9; h++) x += sinf((float)h * p) / powf((float)h, 0.75f) * (h == 3 || h == 5 ? 1.5f : 1);
        }
        o[2 * i] += x * e * 0.085f; o[2 * i + 1] += x * e * 0.085f;
    }
    in_room(o, n, 0.7f, 0.45f, 0.22f);
}

/* Soft glass, three tones one after the other: something is safe now, or was given. */
static void make_chime(float *o, uint32_t n, uint32_t form) {
    static const float notes[2][3] = { { 74, 81, 88 }, { 74, 81, 90 } };
    for (int i = 0; i < 3; i++) {
        float at = 0.085f * (float)i, loud = 0.46f - 0.06f * (float)i, side = 0.35f * (float)(i - 1);
        struck(o, n, at, note(notes[form][i]), loud, 0.42f + 0.12f * (float)i, MALLET, 4, side);
        tone(o, n, (Tone){ .at = at, .hz = note(notes[form][i] + 12) * 1.001f, .loud = 0.09f, .attack = 0.03f, .tau = 0.5f, .side = -side });
    }
    in_room(o, n, 1.8f, 0.5f, 0.3f);
}

/* Air, for what flies by or is somewhere else at once. */
static void make_whoosh(float *o, uint32_t n, uint32_t form) {
    Luck k = luck(1400 + form);
    Bin zl = {0}, zr = {0}, yl = {0}, yr = {0};
    float way = form & 1 ? -1 : 1;
    for (uint32_t i = 0; i < n; i++) {
        float s = (float)i / HZ / 0.52f;
        if (s > 1.4f) break;
        float e = powf(soft(s / 0.45f), 1.5f) * expf(-3.2f * clampf(s - 0.45f, 0, 9) * clampf(s - 0.45f, 0, 9) * 6), hz = 320 + 2100 * powf(soft(s / 0.45f), 2) * (s < 0.45f ? 1 : expf(-(s - 0.45f) * 2.4f));
        Cut c = cut_at(hz, 1.6f), d = cut_at(hz * 0.42f, 1.0f);
        float a = noise(&k), b = noise(&k), side = way * (s * 1.5f - 0.7f), even = sqrtf(3000 / hz);
        float l = (sift(&zl, c, a).band + 0.7f * sift(&yl, d, a).band) * e * even, r = (sift(&zr, c, a * 0.5f + b * 0.7f).band + 0.7f * sift(&yr, d, b).band) * e * even;
        side = clampf(side, -0.7f, 0.7f);
        o[2 * i] += l * (1 - side); o[2 * i + 1] += r * (1 + side);
    }
    in_room(o, n, 0.9f, 0.45f, 0.24f);
}

/* Endless ones. They are worked out while they play, so they never come round again. */

/* Something that wanders between -1 and 1, one step per block. */
typedef struct { float from, to, at, step; } Drift;
static float drift(Drift *d, Luck *k, float shortest, float longest) {
    if (d->step == 0) { d->to = noise(k); d->at = 1; }
    if (d->at >= 1) { d->from = d->to; d->to = noise(k); d->at = 0; d->step = BLOCK / (HZ * between(k, shortest, longest)); }
    d->at += d->step;
    return d->from + (d->to - d->from) * soft(d->at);
}

/* A small thing that rings for a moment. */
typedef struct { float x, y, c, s, l, r; } Ping;
static void ping(Ping *all, int most, float hz, float tau, float loud, float side) {
    int best = 0;
    float least = 1e9f;
    for (int i = 0; i < most; i++) { float e = (all[i].x * all[i].x + all[i].y * all[i].y) * (all[i].l + all[i].r); if (e < least) { least = e; best = i; } }
    float keep = expf(-1.0f / (tau * HZ));
    all[best] = (Ping){ 1, 0, keep * cosf(TAU * hz / HZ), keep * sinf(TAU * hz / HZ), loud * cosf((side + 1) * TAU / 8), loud * sinf((side + 1) * TAU / 8) };
}
static void ring(Ping *all, int most, float *l, float *r) {
    for (int i = 0; i < most; i++) {
        Ping p = all[i];
        if (p.x * p.x + p.y * p.y < 1e-10f) continue;
        for (int n = 0; n < BLOCK; n++) {
            float x = p.x * p.c - p.y * p.s;
            p.y = p.x * p.s + p.y * p.c; p.x = x;
            l[n] += p.y * p.l; r[n] += p.y * p.r;
        }
        all[i] = p;
    }
}
/* How many things happen in this block, when `rate` happen in a second. */
static int happen(Luck *k, float rate) { float x = rate * BLOCK / HZ; int n = (int)x; return n + (chance(k) < x - (float)n); }

typedef struct { Luck k; Drift slow, gust, flutter, ear[2]; Bin low[2], low2[2], howl[2], song[2], air[2], air2[2]; } Wind;
static void wind_begin(void *me, uint64_t seed) { ((Wind *)me)->k = luck(seed); }
static void wind_next(void *me, float *l, float *r) {
    Wind *w = me;
    float g = 0.52f + 0.26f * drift(&w->slow, &w->k, 5, 13) + 0.2f * drift(&w->gust, &w->k, 1.4f, 4) + 0.07f * drift(&w->flutter, &w->k, 0.25f, 0.8f);
    float *out[2] = { l, r };
    for (int e = 0; e < 2; e++) {
        float h = clampf(g + 0.07f * drift(&w->ear[e], &w->k, 0.8f, 3), 0.17f, 1.1f);
        Cut low = cut_at(120 + 430 * h, 0.7f), howl = cut_at(300 + 520 * h + (e ? 34 : 0), 3.2f), song = cut_at(760 + 900 * h + (e ? 25 : 0), 11), air = cut_at(1500, 0.7f), air2 = cut_at(2400 + 3600 * h, 0.7f);
        float a = 1.5f * (0.25f + h), b = 0.95f * h * h, c = 0.22f * h * h * h, d = 0.16f * h * h;
        for (int n = 0; n < BLOCK; n++) {
            float x = noise(&w->k);
            float v = sift(&w->low2[e], low, sift(&w->low[e], low, x).low).low * a + sift(&w->howl[e], howl, x).band * b + sift(&w->song[e], song, x).band * c;
            v += sift(&w->air2[e], air2, sift(&w->air[e], air, x).high).low * d;
            out[e][n] = v * 0.62f;
        }
    }
}

typedef struct { Luck k; Drift slow, quick; Bin a[2], b[2], c[2]; Ping drops[40], plops[10]; } Rain;
static void rain_begin(void *me, uint64_t seed) { ((Rain *)me)->k = luck(seed); }
static void rain_next(void *me, float *l, float *r) {
    Rain *w = me;
    float much = 1 + 0.22f * drift(&w->slow, &w->k, 6, 17) + 0.07f * drift(&w->quick, &w->k, 0.6f, 2);
    Cut hp = cut_at(1100, 0.6f), lp = cut_at(6800 * much, 0.6f), roof = cut_at(420, 0.7f);
    float *out[2] = { l, r };
    for (int e = 0; e < 2; e++) for (int n = 0; n < BLOCK; n++) {
        float x = noise(&w->k);
        out[e][n] = (sift(&w->b[e], lp, sift(&w->a[e], hp, x).high).low * 0.16f + sift(&w->c[e], roof, x).low * 0.2f) * much;
    }
    for (int i = happen(&w->k, 260 * much); i > 0; i--) { float u = chance(&w->k); ping(w->drops, 40, 1700 * powf(2, between(&w->k, 0, 2.1f)), between(&w->k, 0.0008f, 0.0032f), 0.035f + 0.42f * u * u * u * u * u * u, noise(&w->k)); }
    for (int i = happen(&w->k, 9 * much); i > 0; i--) { float u = chance(&w->k); ping(w->plops, 10, 480 * powf(2, between(&w->k, 0, 1.5f)), between(&w->k, 0.005f, 0.016f), 0.02f + 0.13f * u * u, noise(&w->k) * 0.8f); }
    ring(w->drops, 40, l, r); ring(w->plops, 10, l, r);
}

typedef struct { float at, length, loud, side, way; } Wave;
typedef struct { Luck k; Wave waves[3]; float next; Drift far, ear[2]; Bin body[3][2], body2[3][2], foam[3][2], deep[2], deep2[2], open[2]; Ping fizz[24]; } Sea;
static void sea_begin(void *me, uint64_t seed) {
    Sea *w = me;
    w->k = luck(seed);
    for (int i = 0; i < 3; i++) w->waves[i] = (Wave){ 1, 1, 0, 0, 0 };
    /* Begins in the middle of a wave, not with silence. */
    w->waves[0] = (Wave){ 0.38f, 9, 0.9f, -0.2f, 0.3f };
    w->next = 5;
}
static void sea_next(void *me, float *l, float *r) {
    Sea *w = me;
    w->next -= (float)BLOCK / HZ;
    if (w->next <= 0) {
        for (int i = 0; i < 3; i++) if (w->waves[i].at >= 1) {
            w->waves[i] = (Wave){ 0, between(&w->k, 7.5f, 12.5f), between(&w->k, 0.5f, 1), noise(&w->k) * 0.5f, noise(&w->k) * 0.6f };
            break;
        }
        w->next = between(&w->k, 4.2f, 8.2f);
    }
    float *out[2] = { l, r }, far = 0.55f + 0.2f * drift(&w->far, &w->k, 4, 11);
    Cut deep = cut_at(260, 0.6f), open_ = cut_at(720, 0.5f);
    for (int e = 0; e < 2; e++) {
        float f = far * (1 + 0.15f * drift(&w->ear[e], &w->k, 1, 4));
        for (int n = 0; n < BLOCK; n++) {
            float x = noise(&w->k);
            out[e][n] = sift(&w->deep2[e], deep, sift(&w->deep[e], deep, x).low).low * f * 1.7f + sift(&w->open[e], open_, x).band * f * 0.1f;
        }
    }
    for (int i = 0; i < 3; i++) {
        Wave *v = &w->waves[i];
        if (v->at >= 1) continue;
        float p = v->at, t0 = 0.36f;
        v->at += BLOCK / (HZ * v->length);
        /* It comes near, breaks, and runs back over the sand. */
        float come = soft(p / t0), crash = soft((p - t0 + 0.05f) / 0.09f) * expf(-clampf(p - t0 - 0.05f, 0, 1) / 0.13f), wash = soft((p - t0) / 0.12f) * powf(1 - soft((p - 0.45f) / 0.55f), 1.4f);
        float body = (0.5f * come * (1 - soft((p - t0) / 0.3f)) + 0.36f * crash) * v->loud, foam = (0.1f * crash + 0.24f * wash) * v->loud;
        float hz = 190 + 260 * come + 2100 * crash * v->loud, side = clampf(v->side + v->way * (p - t0), -0.7f, 0.7f);
        Cut c = cut_at(hz, 0.65f), h = cut_at(2300 + 1500 * wash, 0.55f);
        for (int e = 0; e < 2; e++) {
            float g = e ? 1 + side * 0.7f : 1 - side * 0.7f;
            for (int n = 0; n < BLOCK; n++) {
                float x = noise(&w->k);
                out[e][n] += (sift(&w->body2[i][e], c, sift(&w->body[i][e], c, x).low).low * body * 0.9f + sift(&w->foam[i][e], h, x).band * foam * 0.62f) * g;
            }
        }
        for (int j = happen(&w->k, 130 * wash * v->loud); j > 0; j--) { float u = chance(&w->k); ping(w->fizz, 24, between(&w->k, 2200, 7000), between(&w->k, 0.0006f, 0.002f), 0.02f + 0.1f * u * u * u, clampf(side + noise(&w->k) * 0.6f, -1, 1)); }
    }
    ring(w->fizz, 24, l, r);
}

typedef struct { Luck k; Drift flame, lick[2], breath, busy; Bin roar[2], roar2[2], hiss[2]; Ping bits[28], pops[6]; float burst; } Fire;
static void fire_begin(void *me, uint64_t seed) { ((Fire *)me)->k = luck(seed); }
static void fire_next(void *me, float *l, float *r) {
    Fire *w = me;
    float *out[2] = { l, r }, flame = 0.62f + 0.3f * drift(&w->flame, &w->k, 0.5f, 2.2f), breath = 0.5f + 0.4f * drift(&w->breath, &w->k, 1, 4);
    for (int e = 0; e < 2; e++) {
        float lick = clampf(flame + 0.45f * drift(&w->lick[e], &w->k, 0.05f, 0.17f), 0.1f, 1.3f);
        Cut c = cut_at(130 + 150 * lick, 0.7f), h = cut_at(1500 + 900 * breath, 0.7f);
        for (int n = 0; n < BLOCK; n++) {
            float x = noise(&w->k);
            out[e][n] = sift(&w->roar2[e], c, sift(&w->roar[e], c, x).low).low * lick * 1.5f + sift(&w->hiss[e], h, x).band * (0.018f + 0.035f * breath * lick);
        }
    }
    /* Crackles come in handfuls. */
    if (happen(&w->k, 0.9f)) w->burst = between(&w->k, 14, 55);
    w->burst *= 1 - 5.0f * BLOCK / HZ;
    float busy = 6 + 4 * drift(&w->busy, &w->k, 2, 7) + w->burst;
    for (int i = happen(&w->k, busy); i > 0; i--) {
        float u = chance(&w->k), side = noise(&w->k) * 0.7f, loud = 0.05f + 0.5f * u * u * u * u;
        ping(w->bits, 28, 900 * powf(2, between(&w->k, 0, 2.6f)), between(&w->k, 0.0006f, 0.0026f), loud, side);
        ping(w->bits, 28, 2600 * powf(2, between(&w->k, 0, 1.4f)), between(&w->k, 0.0003f, 0.001f), loud * 0.8f, side);
    }
    if (happen(&w->k, 0.45f)) { float side = noise(&w->k) * 0.5f; ping(w->pops, 6, between(&w->k, 240, 520), between(&w->k, 0.007f, 0.014f), between(&w->k, 0.15f, 0.5f), side); ping(w->bits, 28, between(&w->k, 1100, 2100), 0.003f, 0.45f, side); }
    ring(w->bits, 28, l, r); ring(w->pops, 6, l, r);
}

/* Crickets, a breath of air in the leaves, and sometimes an owl. */
typedef struct { float hz, every, side, loud, wait, at; double phase; int pulses; Drift mood; } Cricket;
typedef struct { Luck k; Cricket crickets[4]; double trill, beat; Drift much, air; Bin low[2], leaf[2]; float owl, call; double hoot; Room far; } Night;
static void night_begin(void *me, uint64_t seed) {
    Night *w = me;
    w->k = luck(seed);
    static const float hz[4] = { 4310, 4620, 4080, 4840 }, side[4] = { -0.6f, 0.6f, 0.2f, -0.3f }, loud[4] = { 0.085f, 0.082f, 0.042f, 0.03f };
    for (int i = 0; i < 4; i++) w->crickets[i] = (Cricket){ .hz = hz[i] * between(&w->k, 0.985f, 1.015f), .every = between(&w->k, 0.52f, 0.86f), .side = side[i], .loud = loud[i], .wait = between(&w->k, 0, 0.8f), .at = 9 };
    room_set(&w->far, 1.8f, 0.75f);
    w->owl = between(&w->k, 9, 16);
    w->call = 99;
}
/* When each hoot begins, how long it is, and how high. */
static const float HOOTS[5][3] = { { 0, 0.32f, 1 }, { 0.78f, 0.16f, 1.02f }, { 1.02f, 0.16f, 1.03f }, { 1.32f, 0.52f, 1 }, { 2.1f, 0.4f, 0.97f } };
static void night_next(void *me, float *l, float *r) {
    Night *w = me;
    const float dt = 1.0f / HZ;
    float air = 0.5f + 0.4f * drift(&w->air, &w->k, 3, 9), *out[2] = { l, r };
    Cut low = cut_at(260 + 200 * air, 0.6f), leaf = cut_at(2100, 0.6f);
    for (int e = 0; e < 2; e++) for (int n = 0; n < BLOCK; n++) { float x = noise(&w->k); out[e][n] = sift(&w->low[e], low, x).low * 0.16f * air + sift(&w->leaf[e], leaf, x).band * 0.012f * air * air; }
    for (int i = 0; i < 4; i++) {
        Cricket *c = &w->crickets[i];
        float mood = drift(&c->mood, &w->k, 4, 15), gl = c->loud * cosf((c->side + 1) * TAU / 8), gr = c->loud * sinf((c->side + 1) * TAU / 8);
        for (int n = 0; n < BLOCK; n++) {
            c->wait -= dt;
            if (c->wait <= 0) { c->wait += c->every * between(&w->k, 0.96f, 1.05f) + (mood < -0.45f ? 0.9f : 0); c->at = 0; c->pulses = 3 + (int)(chance(&w->k) * 2.4f); }
            c->at += dt;
            int which = (int)(c->at / 0.031f);
            if (which >= c->pulses) continue;
            float p = (c->at - (float)which * 0.031f) / 0.019f;
            if (p >= 1) continue;
            float e = sinf(3.14159265f * p); e *= e * (which == 0 ? 0.6f : 1);
            c->phase += c->hz * (1.012f - 0.024f * p) * dt; c->phase -= (int)c->phase;
            float x = sinf((float)c->phase * TAU) * e;
            l[n] += x * gl; r[n] += x * gr;
        }
    }
    float much = clampf(0.55f + 0.6f * drift(&w->much, &w->k, 5, 14), 0, 1) * 0.013f;
    w->owl -= BLOCK * dt;
    if (w->owl <= 0) { w->owl = between(&w->k, 19, 44); w->call = 0; }
    for (int n = 0; n < BLOCK; n++) {
        w->trill += 2870 * dt; w->trill -= (int)w->trill; w->beat += 37 * dt; w->beat -= (int)w->beat;
        float b = 0.5f + 0.5f * sinf((float)w->beat * TAU), x = sinf((float)w->trill * TAU) * b * b * much;
        l[n] += x * 0.55f; r[n] += x;
        float hoot = 0, a, b2;
        if (w->call < 4) {
            for (int i = 0; i < 5; i++) {
                float s = w->call - HOOTS[i][0], len = HOOTS[i][1];
                if (s < 0 || s > len) continue;
                float e = soft(s / 0.06f) * soft((len - s) / 0.09f);
                w->hoot += 352 * HOOTS[i][2] * (1 + 0.03f * soft(s / 0.08f) - 0.03f * s / len) * dt; w->hoot -= (int)w->hoot;
                hoot = (sinf((float)w->hoot * TAU) + 0.12f * sinf((float)w->hoot * 2 * TAU)) * e * 0.05f;
            }
            w->call += dt;
        }
        room_step(&w->far, hoot * 0.8f, hoot * 0.5f, &a, &b2);
        l[n] += hoot * 0.3f + a * 0.5f; r[n] += hoot * 0.18f + b2 * 0.5f;
    }
}

/* A machine behind a wall. */
typedef struct { Luck k; double phase[2][10]; Drift sway, ear[2]; Bin fan[2]; } Hum;
static void hum_begin(void *me, uint64_t seed) { Hum *w = me; w->k = luck(seed); for (int e = 0; e < 2; e++) for (int i = 0; i < 10; i++) w->phase[e][i] = chance(&w->k); }
static void hum_next(void *me, float *l, float *r) {
    Hum *w = me;
    static const float times[10] = { 1, 2, 2.004f, 3, 4, 4.006f, 5, 6, 8, 12 }, loud[10] = { 0.42f, 0.4f, 0.3f, 0.16f, 0.17f, 0.12f, 0.05f, 0.06f, 0.028f, 0.014f };
    float *out[2] = { l, r }, sway = 1 + 0.09f * drift(&w->sway, &w->k, 2, 7);
    Cut fan = cut_at(340, 0.8f);
    for (int e = 0; e < 2; e++) {
        float side = 1 + 0.08f * drift(&w->ear[e], &w->k, 1.5f, 5);
        for (int n = 0; n < BLOCK; n++) {
            float x = 0;
            for (int i = 0; i < 10; i++) {
                double *p = &w->phase[e][i];
                *p += 55.0 * times[i] / HZ; *p -= (int)*p;
                x += sinf((float)*p * TAU) * loud[i];
            }
            out[e][n] = (x * sway * side + sift(&w->fan[e], fan, noise(&w->k)).band * 0.22f) * 0.42f;
        }
    }
}

/* A motor with four cylinders at about 2400 turns a minute; the game plays it faster and slower. Each stroke is a little different from the
   others, and always in the same way, which is what makes it a motor and not a tone. Low: the pipe. Above: air, and the ticking of valves. */
typedef struct { Luck k; double at; int stroke; float push[4], late[4], hit, hiss; Drift sway; Bin pipe[2], box[2], body[2], air[2]; } Motor;
static void motor_begin(void *me, uint64_t seed) {
    Motor *w = me; w->k = luck(seed);
    for (int i = 0; i < 4; i++) { w->push[i] = between(&w->k, 0.82f, 1.12f); w->late[i] = between(&w->k, -0.035f, 0.035f); }
}
static void motor_next(void *me, float *l, float *r) {
    Motor *w = me;
    float sway = 1 + 0.012f * drift(&w->sway, &w->k, 0.3f, 1.2f);
    Cut pipe[2] = { cut_at(92, 2.6f), cut_at(97, 2.6f) }, box[2] = { cut_at(212, 2.2f), cut_at(223, 2.2f) }, body[2] = { cut_at(510, 1.6f), cut_at(545, 1.6f) }, air[2] = { cut_at(1700, 0.8f), cut_at(1850, 0.8f) };
    for (int n = 0; n < BLOCK; n++) {
        w->at += 80.0 * sway / HZ;
        if (w->at >= 1 + w->late[w->stroke]) {
            w->at -= 1 + w->late[w->stroke]; w->stroke = (w->stroke + 1) & 3;
            w->hit = w->push[w->stroke] * between(&w->k, 0.93f, 1.07f); w->hiss = 1;
        }
        /* The push of one stroke: up at once, then away, with a little suction after it. */
        float t = (float)w->at, push = w->hit * (expf(-7.5f * t) - 0.42f * expf(-2.2f * t));
        w->hiss *= 0.9982f;
        float rough = noise(&w->k) * (0.10f + 0.5f * w->hiss * w->hit);
        float *out[2] = { l, r };
        for (int e = 0; e < 2; e++) {
            float x = push + rough * 0.16f;
            out[e][n] = sift(&w->pipe[e], pipe[e], x).band * 0.95f + sift(&w->box[e], box[e], x).band * 0.62f + sift(&w->body[e], body[e], x).band * 0.30f + sift(&w->air[e], air[e], rough).band * 0.10f + push * 0.10f;
        }
    }
}

static const Kind KINDS[] = {
    { .name = "jump", .seconds = 0.5f, .forms = 3, .make = make_jump },
    { .name = "step", .seconds = 0.34f, .forms = 8, .make = make_step },
    { .name = "land", .seconds = 0.6f, .forms = 3, .make = make_land },
    { .name = "coin", .seconds = 1.6f, .forms = 5, .make = make_coin },
    { .name = "win", .seconds = 3.9f, .forms = 1, .make = make_win },
    { .name = "lose", .seconds = 3.8f, .forms = 1, .make = make_lose },
    { .name = "hurt", .seconds = 0.5f, .forms = 3, .make = make_hurt },
    { .name = "shoot", .seconds = 0.6f, .forms = 4, .make = make_shoot },
    { .name = "door", .seconds = 1.6f, .forms = 2, .make = make_door },
    { .name = "click", .seconds = 0.14f, .forms = 2, .make = make_click },
    { .name = "explosion", .seconds = 3.6f, .forms = 3, .make = make_explosion },
    { .name = "splash", .seconds = 1.6f, .forms = 3, .make = make_splash },
    { .name = "knock", .seconds = 0.4f, .forms = 6, .make = make_knock },
    { .name = "whoosh", .seconds = 1.2f, .forms = 2, .make = make_whoosh },
    { .name = "chime", .seconds = 3.2f, .forms = 2, .make = make_chime },
    { .name = "horn", .seconds = 0.9f, .forms = 2, .make = make_horn },
    { .name = "wind", .size = sizeof(Wind), .begin = wind_begin, .next = wind_next, .gain = 1.17f, .wide = 0.82f },
    { .name = "rain", .size = sizeof(Rain), .begin = rain_begin, .next = rain_next, .gain = 0.631f, .wide = 0.9f },
    { .name = "sea", .size = sizeof(Sea), .begin = sea_begin, .next = sea_next, .gain = 0.851f, .wide = 0.8f },
    { .name = "fire", .size = sizeof(Fire), .begin = fire_begin, .next = fire_next, .gain = 1.08f, .wide = 0.8f },
    { .name = "night", .size = sizeof(Night), .begin = night_begin, .next = night_next, .gain = 2.6f, .wide = 0.85f },
    { .name = "motor", .size = sizeof(Motor), .begin = motor_begin, .next = motor_next, .gain = 0.52f, .wide = 0.6f },
    { .name = "hum", .size = sizeof(Hum), .begin = hum_begin, .next = hum_next, .gain = 0.292f, .wide = 0.8f },
};
const Kind *kind_at(size_t i) {
    const size_t many = sizeof KINDS / sizeof *KINDS;
    return i < many ? &KINDS[i] : i < many + 2 ? &MUSIC[i - many] : NULL;
}
const Kind *kind_of(const char *name, size_t length) {
    const Kind *k;
    for (size_t i = 0; (k = kind_at(i)); i++) if (strlen(k->name) == length && !memcmp(k->name, name, length)) return k;
    return NULL;
}

/* As ITU-R BS.1770 measures it. */
float loudness(const float *stereo, uint32_t frames, uint32_t window) {
    double most = 0, sum = 0, z[2][4] = {{0}};
    static _Thread_local double ring_[HZ];
    if (window > HZ) window = HZ;
    if (window > frames) window = frames;
    for (uint32_t i = 0; i < frames; i++) {
        double now = 0;
        for (int c = 0; c < 2; c++) {
            double *s = z[c], x = stereo[2 * i + c];
            double y = 1.53512485958697 * x + s[0];
            s[0] = -2.69169618940638 * x + 1.69065929318241 * y + s[1]; s[1] = 1.19839281085285 * x - 0.73248077421585 * y;
            double v = y + s[2];
            s[2] = -2 * y + 1.99004745483398 * v + s[3]; s[3] = y - 0.99007225036621 * v;
            now += v * v;
        }
        sum += now - (i >= window ? ring_[i % window] : 0);
        ring_[i % window] = now;
        if (i + 1 >= window && sum > most) most = sum;
    }
    return (float)(-0.691 + 10 * log10(most / window + 1e-12));
}

/* Straight up to 0.6, and never over 0.89. */
static float round_off(float x) {
    float a = fabsf(x);
    if (a <= 0.6f) return x;
    a = 0.6f + 0.29f * tanhf((a - 0.6f) / 0.29f);
    return x < 0 ? -a : a;
}

void kind_next(const Kind *k, void *me, float *left, float *right) {
    float side = 0.5f * k->wide * k->gain, middle = 0.5f * sqrtf(2 - k->wide * k->wide) * k->gain;
    memset(left, 0, BLOCK * sizeof *left);
    memset(right, 0, BLOCK * sizeof *right);
    k->next(me, left, right);
    for (int n = 0; n < BLOCK; n++) {
        float m = (left[n] + right[n]) * middle, s = (left[n] - right[n]) * side;
        left[n] = round_off(m + s);
        right[n] = round_off(m - s);
    }
}

void kind_make(const Kind *k, uint32_t form, float *out, uint32_t frames) {
    memset(out, 0, (size_t)frames * 2 * sizeof *out);
    k->make(out, frames, form);
    /* Nothing below what can be heard, which would only move the speaker, and quiet at the very end. */
    Bin z[2] = {0};
    Cut c = cut_at(28, 0.7f);
    uint32_t last = HZ / 25;
    for (uint32_t i = 0; i < frames; i++) for (int e = 0; e < 2; e++) {
        float x = sift(&z[e], c, out[2 * i + e]).high;
        out[2 * i + e] = frames - i < last ? x * soft((float)(frames - 1 - i) / (float)last) : x;
    }
    /* As much on the left as on the right, for what moves from one side to the other. */
    double l = 1e-9, r = 1e-9;
    for (uint32_t i = 0; i < frames; i++) { l += out[2 * i] * out[2 * i]; r += out[2 * i + 1] * out[2 * i + 1]; }
    for (uint32_t i = 0; i < frames; i++) { out[2 * i] *= (float)sqrt((l + r) / (2 * l)); out[2 * i + 1] *= (float)sqrt((l + r) / (2 * r)); }
    for (int turn = 0; turn < 4; turn++) {
        float gain = powf(10, (LOUD_ENDS - loudness(out, frames, HZ / 10)) / 20);
        for (uint32_t i = 0; i < 2 * frames; i++) out[i] = round_off(out[i] * gain);
    }
}
