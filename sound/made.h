/* Sounds that are calculated. Everything here is stereo, 48000 frames per second. */
#ifndef SOUND_MADE_H
#define SOUND_MADE_H
#include <stddef.h>
#include <stdint.h>

#define HZ 48000
#define BLOCK 64                                    /* an endless sound comes in pieces of so many frames */

typedef struct {
    const char *name;
    float seconds;                                  /* 0 has no end */
    uint32_t forms;                                 /* so many slightly different ones, so that no two steps are the same */
    void (*make)(float *out, uint32_t frames, uint32_t form);       /* left and right in turn */
    size_t size;                                    /* of what an endless one remembers, all zero in the beginning */
    void (*begin)(void *me, uint64_t seed);
    void (*next)(void *me, float *left, float *right);
    float gain, wide;                               /* of an endless one: to LOUD_LASTS, and how different the two ears are, 1 as it was made */
} Kind;

const Kind *kind_of(const char *name, size_t length);
const Kind *kind_at(size_t i);                      /* NULL after the last */
/* One that ends, ready to be heard: as loud as all others, and silent at both ends. */
void kind_make(const Kind *k, uint32_t form, float *out, uint32_t frames);
/* The next BLOCK frames of an endless one. */
void kind_next(const Kind *k, void *me, float *left, float *right);

/* What every built-in sound is brought to: loudness as people hear it, in LUFS. For one that ends, of its loudest tenth of a second. */
#define LOUD_ENDS (-15.0f)
#define LOUD_LASTS (-23.0f)
float loudness(const float *stereo, uint32_t frames, uint32_t window);     /* of the loudest window */

/* Tools. */
typedef struct { uint64_t s; } Luck;                /* chance that is the same every time */
static inline Luck luck(uint64_t seed) { Luck k = { (seed + 1) * 0x9E3779B97F4A7C15ull }; return k; }
static inline uint32_t roll(Luck *k) { k->s ^= k->s >> 12; k->s ^= k->s << 25; k->s ^= k->s >> 27; return (uint32_t)((k->s * 2685821657736338717ull) >> 32); }
static inline float chance(Luck *k) { return (float)(roll(k) >> 8) * 0x1p-24f; }                       /* 0 to 1 */
static inline float noise(Luck *k) { return (float)(int32_t)roll(k) * 0x1p-31f; }                      /* -1 to 1 */
static inline float between(Luck *k, float a, float b) { return a + (b - a) * chance(k); }

/* A filter that may change while it runs. low, band and high come out together. */
typedef struct { float a, b; } Bin;
typedef struct { float k, a1, a2, a3; } Cut;
typedef struct { float low, band, high; } Parts;
Cut cut_at(float hz, float q);
static inline Parts sift(Bin *z, Cut c, float x) {
    float v3 = x - z->b, v1 = c.a1 * z->a + c.a2 * v3, v2 = z->b + c.a2 * z->a + c.a3 * v3;
    z->a = 2.0f * v1 - z->a; z->b = 2.0f * v2 - z->b;
    return (Parts){ v2, v1 * c.k, x - c.k * v1 - v2 };
}

/* An echo without a shape, as of a room. */
typedef struct {
    float line[8][4096];
    float dull[8];
    float off[8], slide[8];                         /* the echoes wander a little, or held tones would ring like metal, and on one side */
    uint32_t at;
    float keep, dark;                               /* what is left after one round, and how quickly the high tones go */
} Room;
void room_set(Room *r, float seconds, float dark);  /* seconds until nothing is heard, dark from 0 to 1 */
void room_step(Room *r, float l, float r_in, float *wet_l, float *wet_r);

/* The two pieces of music, in music.c. */
extern const Kind MUSIC[2];
#endif
