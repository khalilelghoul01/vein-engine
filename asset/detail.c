/* Cuts a heavy model into clusters of up to 128 triangles and builds coarser and coarser forms of them, so that the
   renderer can choose for every piece how much detail it is worth. detail.blood says what the numbers mean.

   One round: clusters that lie next to each other are put into groups, each group loses half of its triangles while
   the points it shares with other groups stay where they are, and what is left is cut into clusters again. Because
   the shared points never move within a round, a fine group and a coarse one next to it always meet without a gap,
   and because the next round groups differently, no edge stays fine for ever. */
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { TRIANGLES = 128, CORNERS = 255, GROUP = 16, MOST = 32, STRIDE = 12, CLUSTER_WORDS = 16, GROUP_WORDS = 12, ROUNDS = 40 };
#define NONE UINT32_MAX
#define SHARED (UINT32_MAX - 1)
#define ENDLESS 1.0e30f

typedef struct { uint32_t v[3]; } Tri;
typedef struct { float x, y, z; } V3;
/* A vertex of the original, and a point of the present form that it is near. Tells how far the form has moved away. */
typedef struct { uint32_t vertex, host; } Sample;

/* A cluster that has no coarser form yet. */
typedef struct {
    Tri *tris; uint32_t count, part;
    Sample *samples; uint32_t sample_count;
    float ball[4];                                          /* around its triangles */
    float sphere[4], error;                                 /* where and how much it differs from the original */
} Lump;

typedef struct { uint32_t *at; size_t count, room; } Words;

typedef struct {
    const float *vertices; uint32_t vertex_count;
    uint32_t *weld;                                         /* the first vertex at the same place */
    uint32_t *stamp;                                        /* by place: the group that uses it, or SHARED */
    Lump *lumps; uint32_t lump_count;
    Words refs, corners, clusters, groups;
    atomic_bool full;                                       /* out of memory */
} Cook;

static V3 at(const Cook *c, uint32_t v) { const float *p = c->vertices + (size_t)v * STRIDE; return (V3){ p[0], p[1], p[2] }; }
static V3 sub(V3 a, V3 b) { return (V3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static V3 add(V3 a, V3 b) { return (V3){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static V3 mul(V3 a, float s) { return (V3){ a.x * s, a.y * s, a.z * s }; }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return (V3){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static float len(V3 a) { return sqrtf(dot(a, a)); }
static V3 unit(V3 a) { float l = len(a); return l > 0 ? mul(a, 1 / l) : (V3){ 0, 0, 0 }; }

static uint64_t mix(uint64_t k) { k ^= k >> 33; k *= 0xff51afd7ed558ccdull; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull; return k ^ k >> 33; }
static uint32_t power(size_t n) { uint32_t p = 16; while (p < n) p *= 2; return p; }

static bool push(Words *w, const void *from, size_t n) {
    if (w->count + n > w->room) {
        size_t room = (w->count + n) * 2 + 1024;
        uint32_t *more = realloc(w->at, room * 4);
        if (!more) return false;
        w->at = more; w->room = room;
    }
    memcpy(w->at + w->count, from, n * 4);
    w->count += n;
    return true;
}

/* ---- work shared by all processors ---- */

typedef struct { void (*run)(void *all, uint32_t i); void *all; uint32_t count; atomic_uint next; } Work;

static void *worker(void *p) {
    Work *w = p;
    for (uint32_t i; (i = atomic_fetch_add(&w->next, 1)) < w->count;) w->run(w->all, i);
    return NULL;
}

static void in_parallel(void (*run)(void *, uint32_t), void *all, uint32_t count) {
    Work w = { run, all, count, 0 };
    pthread_t t[15];
    long n = sysconf(_SC_NPROCESSORS_ONLN) - 1;
    if (n > 15) n = 15;
    if (n >= (long)count) n = (long)count - 1;
    int made = 0;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 4u << 20);
    while (made < n && pthread_create(&t[made], &a, worker, &w) == 0) made++;
    pthread_attr_destroy(&a);
    worker(&w);
    for (int i = 0; i < made; i++) pthread_join(t[i], NULL);
}

/* ---- numbers to small numbers ---- */

typedef struct { uint64_t *keys; uint32_t *values; uint32_t mask; } Table;

static bool table(Table *t, size_t most) {
    uint32_t size = power(most * 2);
    t->keys = malloc(size * 8ull); t->values = malloc(size * 4ull);
    t->mask = size - 1;
    if (!t->keys || !t->values) return false;
    memset(t->keys, 0xff, size * 8ull);
    return true;
}
static void table_free(Table *t) { free(t->keys); free(t->values); }
/* The slot of `key`; its value is NONE when it was not there. */
static uint32_t *slot(Table *t, uint64_t key) {
    uint32_t i = (uint32_t)mix(key) & t->mask;
    while (t->keys[i] != key) {
        if (t->keys[i] == UINT64_MAX) { t->keys[i] = key; t->values[i] = NONE; break; }
        i = (i + 1) & t->mask;
    }
    return &t->values[i];
}
static uint64_t pair(uint32_t a, uint32_t b) { return a < b ? (uint64_t)a << 32 | b : (uint64_t)b << 32 | a; }

/* ---- cutting triangles into compact clusters ---- */

typedef struct { float c[3]; uint32_t i; } Middle;

static bool before(const Middle *a, const Middle *b, int k) { return a->c[k] < b->c[k] || (a->c[k] == b->c[k] && a->i < b->i); }

/* Moves the `n` smallest along axis `k` to the front. */
static void select_first(Middle *m, uint32_t count, uint32_t n, int k) {
    uint32_t lo = 0, hi = count;
    while (hi - lo > 1) {
        Middle a = m[lo], b = m[lo + (hi - lo) / 2], c = m[hi - 1], p;
        p = before(&a, &b, k) ? (before(&b, &c, k) ? b : before(&a, &c, k) ? c : a) : (before(&a, &c, k) ? a : before(&b, &c, k) ? c : b);
        uint32_t i = lo, j = hi - 1;
        for (;;) {
            while (before(&m[i], &p, k)) i++;
            while (before(&p, &m[j], k)) j--;
            if (i >= j) break;
            Middle t = m[i]; m[i] = m[j]; m[j] = t;
            i++; j--;
        }
        uint32_t end = j + 1 == hi ? hi - 1 : j + 1;        /* nothing before `end` is larger than what follows */
        if (n == end) return;
        if (n < end) hi = end; else lo = end;
    }
}

static uint32_t distinct(const Tri *tris, const Middle *m, uint32_t n) {
    uint32_t seen[1024], count = 0;
    memset(seen, 0xff, sizeof seen);
    for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) {
        uint32_t v = tris[m[i].i].v[k], h = (uint32_t)mix(v) & 1023;
        while (seen[h] != NONE && seen[h] != v) h = (h + 1) & 1023;
        if (seen[h] == NONE) { seen[h] = v; count++; }
    }
    return count;
}

/* Writes the cluster of every triangle, and answers the number after the last one used. */
static uint32_t cut(const Tri *tris, Middle *m, uint32_t n, uint32_t *owner, uint32_t next) {
    if (n <= TRIANGLES && distinct(tris, m, n) <= CORNERS) {
        for (uint32_t i = 0; i < n; i++) owner[m[i].i] = next;
        return next + 1;
    }
    float lo[3] = { INFINITY, INFINITY, INFINITY }, hi[3] = { -INFINITY, -INFINITY, -INFINITY };
    for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) { lo[k] = fminf(lo[k], m[i].c[k]); hi[k] = fmaxf(hi[k], m[i].c[k]); }
    int k = hi[1] - lo[1] > hi[0] - lo[0] ? 1 : 0;
    if (hi[2] - lo[2] > hi[k] - lo[k]) k = 2;
    uint32_t left = n <= TRIANGLES ? n / 2 : (n + TRIANGLES - 1) / TRIANGLES / 2 * TRIANGLES;
    select_first(m, n, left, k);
    next = cut(tris, m, left, owner, next);
    return cut(tris, m + left, n - left, owner, next);
}

static void sphere_around(const Cook *c, const Tri *t, uint32_t n, float out[4]) {
    V3 lo = at(c, t[0].v[0]), hi = lo;
    for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) {
        V3 p = at(c, t[i].v[k]);
        lo = (V3){ fminf(lo.x, p.x), fminf(lo.y, p.y), fminf(lo.z, p.z) };
        hi = (V3){ fmaxf(hi.x, p.x), fmaxf(hi.y, p.y), fmaxf(hi.z, p.z) };
    }
    V3 m = mul(add(lo, hi), 0.5f);
    float r = 0;
    for (uint32_t i = 0; i < n; i++) for (int k = 0; k < 3; k++) r = fmaxf(r, len(sub(at(c, t[i].v[k]), m)));
    out[0] = m.x; out[1] = m.y; out[2] = m.z; out[3] = r * 1.0001f;
}

/* Cuts triangles of one part into lumps, appended to `out`. `near` is the triangle that each sample is nearest to. */
static bool make_lumps(const Cook *c, const Tri *tris, uint32_t n, uint32_t part, const Sample *samples, const uint32_t *near, uint32_t sample_count,
                       const float *sphere, float error, Lump **out, uint32_t *out_count) {
    if (n == 0) return true;
    Middle *m = malloc(n * sizeof *m);
    uint32_t *owner = malloc(n * 4ull);
    if (!m || !owner) { free(m); free(owner); return false; }
    for (uint32_t i = 0; i < n; i++) {
        V3 s = add(add(at(c, tris[i].v[0]), at(c, tris[i].v[1])), at(c, tris[i].v[2]));
        m[i] = (Middle){ { s.x, s.y, s.z }, i };
    }
    uint32_t made = cut(tris, m, n, owner, 0), first = *out_count;
    free(m);
    Lump *all = realloc(*out, (first + made) * sizeof **out);
    if (!all) { free(owner); return false; }
    *out = all;
    memset(all + first, 0, made * sizeof *all);
    *out_count = first + made;
    for (uint32_t i = 0; i < n; i++) all[first + owner[i]].count++;
    for (uint32_t i = 0; i < sample_count; i++) all[first + owner[near[i]]].sample_count++;
    bool ok = true;
    for (uint32_t k = first; k < first + made; k++) {
        Lump *l = &all[k];
        l->tris = malloc(l->count * sizeof(Tri));
        l->samples = malloc((l->sample_count + 1) * sizeof(Sample));
        if (!l->tris || !l->samples) ok = false;
        l->count = l->sample_count = 0;
        l->part = part;
    }
    if (ok) {
        for (uint32_t i = 0; i < n; i++) { Lump *l = &all[first + owner[i]]; l->tris[l->count++] = tris[i]; }
        for (uint32_t i = 0; i < sample_count; i++) { Lump *l = &all[first + owner[near[i]]]; l->samples[l->sample_count++] = samples[i]; }
        for (uint32_t k = first; k < first + made; k++) {
            Lump *l = &all[k];
            sphere_around(c, l->tris, l->count, l->ball);
            memcpy(l->sphere, sphere ? sphere : l->ball, 16);
            l->error = error;
        }
    }
    free(owner);
    return ok;
}

/* ---- losing triangles ---- */

typedef struct { double xx, yy, zz, xy, xz, yz, x, y, z, c, w; } Quadric;
typedef struct { double x, y, z, c; } Slope;
enum { LOOKS = 5 };                                         /* normal 3, picture 2, all measured in metres */

static void quadric_add(Quadric *a, const Quadric *b) {
    a->xx += b->xx; a->yy += b->yy; a->zz += b->zz; a->xy += b->xy; a->xz += b->xz; a->yz += b->yz;
    a->x += b->x; a->y += b->y; a->z += b->z; a->c += b->c; a->w += b->w;
}
static void plane(Quadric *q, double a, double b, double c, double d, double w) {
    q->xx += w * a * a; q->yy += w * b * b; q->zz += w * c * c; q->xy += w * a * b; q->xz += w * a * c; q->yz += w * b * c;
    q->x += w * a * d; q->y += w * b * d; q->z += w * c * d; q->c += w * d * d;
}
static double measure(const Quadric *q, V3 p) {
    double x = p.x, y = p.y, z = p.z;
    return x * x * q->xx + y * y * q->yy + z * z * q->zz + 2 * (x * y * q->xy + x * z * q->xz + y * z * q->yz + x * q->x + y * q->y + z * q->z) + q->c;
}

typedef struct {
    const Cook *cook;
    V3 middle;
    float scale[LOOKS];
    uint32_t tri_count, alive, corner_count, place_count;
    Tri *tris;                                              /* corners, numbered within the group */
    uint32_t *part;                                         /* of a triangle; NONE when it is gone */
    uint32_t *vertex, *place, *stuff;                       /* of a corner; `stuff` is its part */
    float (*look)[LOOKS];
    V3 *at;                                                 /* of a place, from the middle */
    bool *still;                                            /* places that may not move */
    uint32_t *moved;                                        /* where a place went, or itself */
    Quadric *shape, *looks;                                 /* by place, by corner */
    Slope (*slopes)[LOOKS];                                 /* by corner */
    uint32_t *first, *around;                               /* the triangles around a place */
    Table places;
} Patch;

static void patch_free(Patch *p) {
    void *all[] = { p->tris, p->part, p->vertex, p->place, p->stuff, p->look, p->at, p->still, p->moved, p->shape, p->looks, p->slopes, p->first, p->around };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) free(all[i]);
    table_free(&p->places);
}

static void find_around(Patch *p) {
    memset(p->first, 0, (p->place_count + 2) * 4ull);
    for (uint32_t t = 0; t < p->tri_count; t++) if (p->part[t] != NONE) for (int k = 0; k < 3; k++) p->first[p->place[p->tris[t].v[k]] + 2]++;
    for (uint32_t i = 2; i < p->place_count + 2; i++) p->first[i] += p->first[i - 1];
    for (uint32_t t = 0; t < p->tri_count; t++) if (p->part[t] != NONE) for (int k = 0; k < 3; k++) p->around[p->first[p->place[p->tris[t].v[k]] + 1]++] = t;
}

static bool patch_open(Patch *p, const Cook *c, uint32_t group, const Lump *lumps, const uint32_t *members, uint32_t n) {
    memset(p, 0, sizeof *p);
    p->cook = c;
    uint32_t total = 0;
    for (uint32_t i = 0; i < n; i++) total += lumps[members[i]].count;
    size_t most = total * 3ull;
    p->tris = malloc(total * sizeof(Tri)); p->part = malloc(total * 4ull);
    p->vertex = malloc(most * 4); p->place = malloc(most * 4); p->stuff = malloc(most * 4); p->look = malloc(most * sizeof *p->look);
    p->at = malloc(most * sizeof(V3)); p->still = calloc(most, 1); p->moved = malloc(most * 4);
    p->first = malloc((most + 2) * 4); p->around = malloc(most * 4);
    Table corners = { 0 };
    bool ok = table(&corners, most) && table(&p->places, most) && p->tris && p->part && p->vertex && p->place && p->stuff && p->look && p->at && p->still && p->moved && p->first && p->around;
    if (!ok) { table_free(&corners); return false; }
    p->middle = at(c, lumps[members[0]].tris[0].v[0]);
    double area = 0, picture = 0;
    for (uint32_t i = 0; i < n; i++) {
        const Lump *l = &lumps[members[i]];
        for (uint32_t t = 0; t < l->count; t++) {
            const uint32_t *from = l->tris[t].v;
            uint32_t to = p->tri_count++;
            p->part[to] = l->part;
            for (int k = 0; k < 3; k++) {
                uint32_t *s = slot(&corners, (uint64_t)l->part << 32 | from[k]);
                if (*s == NONE) {
                    *s = p->corner_count++;
                    p->vertex[*s] = from[k];
                    p->stuff[*s] = l->part;
                    uint32_t w = c->weld[from[k]], *q = slot(&p->places, w);
                    if (*q == NONE) {
                        *q = p->place_count++;
                        p->at[*q] = sub(at(c, w), p->middle);
                        p->still[*q] = c->stamp[w] != group;
                        p->moved[*q] = *q;
                    }
                    p->place[*s] = *q;
                }
                p->tris[to].v[k] = *s;
            }
            const float *a = c->vertices + (size_t)from[0] * STRIDE, *b = c->vertices + (size_t)from[1] * STRIDE, *d = c->vertices + (size_t)from[2] * STRIDE;
            area += len(cross(sub(at(c, from[1]), at(c, from[0])), sub(at(c, from[2]), at(c, from[0]))));
            picture += fabs((double)(b[6] - a[6]) * (d[7] - a[7]) - (double)(b[7] - a[7]) * (d[6] - a[6]));
        }
    }
    table_free(&corners);
    p->alive = p->tri_count;
    /* A normal that is off by one counts like being off by a good part of a triangle's side. */
    float side = (float)sqrt(area / p->tri_count), per_picture = picture > 0 ? (float)sqrt(area / picture) : 0;
    for (int k = 0; k < LOOKS; k++) p->scale[k] = k < 3 ? side * 0.5f : per_picture * 0.25f;
    for (uint32_t i = 0; i < p->corner_count; i++) {
        const float *v = c->vertices + (size_t)p->vertex[i] * STRIDE;
        for (int k = 0; k < LOOKS; k++) p->look[i][k] = v[3 + k] * p->scale[k];
    }
    return true;
}

static bool patch_measure(Patch *p) {
    p->shape = calloc(p->place_count, sizeof *p->shape);
    p->looks = calloc(p->corner_count, sizeof *p->looks);
    p->slopes = calloc(p->corner_count, sizeof *p->slopes);
    Table edges;
    if (!table(&edges, p->tri_count * 3ull) || !p->shape || !p->looks || !p->slopes) { table_free(&edges); return false; }
    /* SHARED where two triangles of one part meet, else one of the triangles. */
    for (uint32_t t = 0; t < p->tri_count; t++) for (int k = 0; k < 3; k++) {
        uint32_t *s = slot(&edges, pair(p->place[p->tris[t].v[k]], p->place[p->tris[t].v[(k + 1) % 3]]));
        if (*s == NONE) *s = t; else if (*s != SHARED && p->part[*s] == p->part[t]) *s = SHARED;
    }
    for (uint32_t t = 0; t < p->tri_count; t++) {
        const uint32_t *c = p->tris[t].v;
        V3 a = p->at[p->place[c[0]]], u = sub(p->at[p->place[c[1]]], a), v = sub(p->at[p->place[c[2]]], a), n = cross(u, v);
        double area = len(n);
        n = unit(n);
        Quadric q = { 0 };
        plane(&q, n.x, n.y, n.z, -dot(n, a), area);
        q.w = area;
        for (int k = 0; k < 3; k++) quadric_add(&p->shape[p->place[c[k]]], &q);
        double uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), under = uu * vv - uv * uv;
        under = under > 0 ? 1 / under : 0;
        double gx = (vv * u.x - uv * v.x) * under, gy = (vv * u.y - uv * v.y) * under, gz = (vv * u.z - uv * v.z) * under;
        double hx = (uu * v.x - uv * u.x) * under, hy = (uu * v.y - uv * u.y) * under, hz = (uu * v.z - uv * u.z) * under;
        q = (Quadric){ .w = area };
        Slope s[LOOKS];
        for (int k = 0; k < LOOKS; k++) {
            double l0 = p->look[c[0]][k], l1 = p->look[c[1]][k] - l0, l2 = p->look[c[2]][k] - l0;
            double x = gx * l1 + hx * l2, y = gy * l1 + hy * l2, z = gz * l1 + hz * l2, d = l0 - (a.x * x + a.y * y + a.z * z);
            plane(&q, x, y, z, d, area);
            s[k] = (Slope){ x * area, y * area, z * area, d * area };
        }
        for (int k = 0; k < 3; k++) {
            quadric_add(&p->looks[c[k]], &q);
            for (int i = 0; i < LOOKS; i++) { Slope *to = &p->slopes[c[k]][i]; to->x += s[i].x; to->y += s[i].y; to->z += s[i].z; to->c += s[i].c; }
        }
        /* Open edges, and those between two materials, keep their course. */
        for (int k = 0; k < 3; k++) {
            uint32_t from = p->place[c[k]], to = p->place[c[(k + 1) % 3]];
            if (*slot(&edges, pair(from, to)) == SHARED) continue;
            V3 e = sub(p->at[to], p->at[from]), side = unit(cross(e, n));
            q = (Quadric){ 0 };
            plane(&q, side.x, side.y, side.z, -dot(side, p->at[from]), dot(e, e) * 4);
            quadric_add(&p->shape[from], &q);
            quadric_add(&p->shape[to], &q);
        }
    }
    table_free(&edges);
    return true;
}

enum { NEIGHBOURS = 64, WAYS = 24 };
typedef struct { uint32_t place, shared; } Near;

/* The places around `u`, each with the number of triangles they share. 0 when there are too many. */
static uint32_t neighbours(const Patch *p, uint32_t u, Near out[NEIGHBOURS]) {
    uint32_t n = 0;
    for (uint32_t i = p->first[u]; i < p->first[u + 1]; i++) for (int k = 0; k < 3; k++) {
        uint32_t v = p->place[p->tris[p->around[i]].v[k]], j = 0;
        if (v == u) continue;
        while (j < n && out[j].place != v) j++;
        if (j == n) { if (n == NEIGHBOURS) return 0; out[n++] = (Near){ v, 0 }; }
        out[j].shared++;
    }
    return n;
}

typedef struct { uint32_t from[WAYS], to[WAYS], count; } Way;

static int corner_at(const Patch *p, uint32_t t, uint32_t place) {
    for (int k = 0; k < 3; k++) if (p->place[p->tris[t].v[k]] == place) return k;
    return -1;
}

/* Which corner at `v` every corner at `u` becomes: the one at the other end of a triangle that has both, else the
   one that looks most alike. So a seam in a picture is followed where it goes on. */
static bool find_way(const Patch *p, uint32_t u, uint32_t v, Way *w) {
    w->count = 0;
    for (uint32_t i = p->first[u]; i < p->first[u + 1]; i++) {
        uint32_t t = p->around[i], a = p->tris[t].v[corner_at(p, t, u)], j = 0;
        int k = corner_at(p, t, v);
        while (j < w->count && w->from[j] != a) j++;
        if (j == w->count) { if (j == WAYS) return false; w->from[j] = a; w->to[j] = NONE; w->count++; }
        if (k >= 0) {
            uint32_t b = p->tris[t].v[k];
            if (w->to[j] != NONE && w->to[j] != b) return false;
            w->to[j] = b;
        }
    }
    for (uint32_t j = 0; j < w->count; j++) {
        if (w->to[j] != NONE) continue;
        float best = INFINITY;
        for (uint32_t i = p->first[v]; i < p->first[v + 1]; i++) {
            uint32_t t = p->around[i], b = p->tris[t].v[corner_at(p, t, v)];
            if (p->stuff[b] != p->stuff[w->from[j]]) continue;
            float d = 0;
            for (int k = 0; k < LOOKS; k++) { float x = p->look[w->from[j]][k] - p->look[b][k]; d += x * x; }
            if (d < best) { best = d; w->to[j] = b; }
        }
        if (w->to[j] == NONE) return false;
    }
    return true;
}

/* What it costs to move `u` onto `v`, in square metres. Negative when it cannot be done. */
static double cost(const Patch *p, uint32_t u, uint32_t v, const Near *near, uint32_t n, Way *w) {
    V3 to = p->at[v];
    for (uint32_t i = p->first[u]; i < p->first[u + 1]; i++) {
        uint32_t t = p->around[i];
        if (corner_at(p, t, v) >= 0) continue;
        int k = corner_at(p, t, u);
        V3 a = p->at[p->place[p->tris[t].v[(k + 1) % 3]]], b = p->at[p->place[p->tris[t].v[(k + 2) % 3]]];
        V3 e = sub(b, a), old = cross(e, sub(p->at[u], a)), new = cross(e, sub(to, a));
        if (dot(old, new) <= 0.25f * len(old) * len(new)) return -1;
    }
    /* Both ends may only share the neighbours that their triangles share, or the surface would fold onto itself. */
    Near other[NEIGHBOURS];
    uint32_t m = neighbours(p, v, other), common = 0, shared = 0;
    if (m == 0) return -1;
    for (uint32_t i = 0; i < n; i++) {
        if (near[i].place == v) shared = near[i].shared;
        for (uint32_t j = 0; j < m; j++) common += near[i].place == other[j].place;
    }
    if (common != shared || !find_way(p, u, v, w)) return -1;
    double sum = fabs(measure(&p->shape[u], to));
    for (uint32_t j = 0; j < w->count; j++) {
        uint32_t a = w->from[j], b = w->to[j];
        double r = measure(&p->looks[a], to);
        for (int k = 0; k < LOOKS; k++) {
            double l = p->look[b][k];
            const Slope *s = &p->slopes[a][k];
            r += l * l * p->looks[a].w - 2 * l * (s->x * to.x + s->y * to.y + s->z * to.z + s->c);
        }
        sum += fabs(r);
    }
    V3 d = sub(to, p->at[u]);
    return sum / (p->shape[u].w + 1e-30) + 1e-4 * dot(d, d);
}

typedef struct { double cost; uint32_t from, to; } Move;

static int by_cost(const void *a, const void *b) {
    const Move *x = a, *y = b;
    return x->cost < y->cost ? -1 : x->cost > y->cost ? 1 : x->from < y->from ? -1 : x->from > y->from;
}

/* Moves places onto neighbours, the cheapest first, until `target` triangles are left. A place that moved keeps
   those around it still until the next pass, so that what was worked out for them stays true. */
static bool lose(Patch *p, uint32_t target) {
    Move *moves = malloc(p->place_count * sizeof *moves);
    bool *busy = malloc(p->place_count);
    if (!moves || !busy) { free(moves); free(busy); return false; }
    Near near[NEIGHBOURS];
    Way w;
    for (int pass = 0; pass < 100 && p->alive > target; pass++) {
        find_around(p);
        uint32_t count = 0;
        for (uint32_t u = 0; u < p->place_count; u++) {
            if (p->still[u] || p->moved[u] != u || p->first[u] == p->first[u + 1]) continue;
            uint32_t n = neighbours(p, u, near), open = 0, crowded = 0;
            for (uint32_t i = 0; i < n; i++) { open += near[i].shared == 1; crowded += near[i].shared > 2; }
            if (n == 0 || crowded || (open != 0 && open != 2)) continue;
            Move best = { INFINITY, u, NONE };
            for (uint32_t i = 0; i < n; i++) {
                if (open && near[i].shared != 1) continue;
                double c = cost(p, u, near[i].place, near, n, &w);
                if (c >= 0 && c < best.cost) { best.cost = c; best.to = near[i].place; }
            }
            if (best.to != NONE) moves[count++] = best;
        }
        if (count == 0) break;
        qsort(moves, count, sizeof *moves, by_cost);
        uint32_t need = (p->alive - target + 1) / 2;
        double most = moves[need < count ? need : count - 1].cost * 1.2;
        memset(busy, 0, p->place_count);
        for (uint32_t i = 0; i < count && p->alive > target && moves[i].cost <= most; i++) {
            uint32_t u = moves[i].from, v = moves[i].to;
            if (busy[u] || busy[v] || !find_way(p, u, v, &w)) continue;
            uint32_t n = neighbours(p, u, near);
            for (uint32_t j = 0; j < n; j++) busy[near[j].place] = true;
            busy[u] = true;
            quadric_add(&p->shape[v], &p->shape[u]);
            for (uint32_t j = 0; j < w.count; j++) {
                quadric_add(&p->looks[w.to[j]], &p->looks[w.from[j]]);
                for (int k = 0; k < LOOKS; k++) {
                    Slope *a = &p->slopes[w.to[j]][k]; const Slope *b = &p->slopes[w.from[j]][k];
                    a->x += b->x; a->y += b->y; a->z += b->z; a->c += b->c;
                }
            }
            for (uint32_t j = p->first[u]; j < p->first[u + 1]; j++) {
                uint32_t t = p->around[j];
                if (corner_at(p, t, v) >= 0) { p->part[t] = NONE; p->alive--; continue; }
                uint32_t *k = &p->tris[t].v[corner_at(p, t, u)];
                for (uint32_t q = 0; q < w.count; q++) if (w.from[q] == *k) { *k = w.to[q]; break; }
            }
            p->moved[u] = v;
        }
    }
    free(moves); free(busy);
    return true;
}
static bool simplify(Patch *p, uint32_t target) { return patch_measure(p) && lose(p, target); }

/* ---- how far the result is from the original ---- */

/* The point of a triangle nearest to `p`, as shares of its corners. Answers the square of the distance. */
static float nearest(V3 p, V3 a, V3 b, V3 c, float s[3]) {
    V3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a), bp = sub(p, b), cp = sub(p, c);
    float d1 = dot(ab, ap), d2 = dot(ac, ap), d3 = dot(ab, bp), d4 = dot(ac, bp), d5 = dot(ab, cp), d6 = dot(ac, cp);
    float va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2, v, w;
    if (d1 <= 0 && d2 <= 0) v = w = 0;
    else if (d3 >= 0 && d4 <= d3) { v = 1; w = 0; }
    else if (vc <= 0 && d1 >= 0 && d3 <= 0) { v = d1 / (d1 - d3); w = 0; }
    else if (d6 >= 0 && d5 <= d6) { v = 0; w = 1; }
    else if (vb <= 0 && d2 >= 0 && d6 <= 0) { v = 0; w = d2 / (d2 - d6); }
    else if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); v = 1 - w; }
    else { float under = va + vb + vc; under = under != 0 ? 1 / under : 0; v = vb * under; w = vc * under; }
    s[0] = 1 - v - w; s[1] = v; s[2] = w;
    V3 d = sub(p, add(a, add(mul(ab, v), mul(ac, w))));
    return dot(d, d);
}

static int by_size(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return x < y ? -1 : x > y; }

/* Finds the triangle nearest to every sample by walking over the surface, and answers the error in metres: no sample is
   farther away. A normal that turned or a picture that slid is an error too, as much as nine in ten samples stay under. */
static bool compare(Patch *p, Sample *samples, uint32_t *near, uint32_t n, float *error) {
    float *slide = malloc((n + 1) * 4ull), *bend = malloc((n + 1) * 4ull), most = 0;
    if (!slide || !bend) { free(slide); free(bend); return false; }
    for (uint32_t i = 0; i < n; i++) {
        V3 q = sub(at(p->cook, samples[i].vertex), p->middle);
        uint32_t *found = slot(&p->places, samples[i].host), host = *found == NONE ? 0 : *found, best = NONE;
        while (p->moved[host] != host) host = p->moved[host];
        float d = INFINITY, s[3] = { 1, 0, 0 };
        for (int step = 0; step < 32; step++) {
            uint32_t was = best;
            for (int k = 0; k < (was == NONE ? 1 : 3); k++) {
                uint32_t h = was == NONE ? host : p->place[p->tris[was].v[k]];
                for (uint32_t j = p->first[h]; j < p->first[h + 1]; j++) {
                    uint32_t t = p->around[j];
                    float r[3], e = nearest(q, p->at[p->place[p->tris[t].v[0]]], p->at[p->place[p->tris[t].v[1]]], p->at[p->place[p->tris[t].v[2]]], r);
                    if (e < d) { d = e; best = t; memcpy(s, r, sizeof s); }
                }
            }
            if (best == was) break;
        }
        near[i] = best;
        slide[i] = bend[i] = 0;
        if (best == NONE) continue;
        const uint32_t *c = p->tris[best].v;
        const float *own = p->cook->vertices + (size_t)samples[i].vertex * STRIDE;
        float x[LOOKS];
        for (int k = 0; k < LOOKS; k++) x[k] = p->look[c[0]][k] * s[0] + p->look[c[1]][k] * s[1] + p->look[c[2]][k] * s[2];
        V3 a = p->at[p->place[c[0]]], normal = unit((V3){ x[0], x[1], x[2] });
        float side = sqrtf(len(cross(sub(p->at[p->place[c[1]]], a), sub(p->at[p->place[c[2]]], a))));
        bend[i] = len(sub(normal, (V3){ own[3], own[4], own[5] })) * side;
        slide[i] = hypotf(x[3] - own[6] * p->scale[3], x[4] - own[7] * p->scale[4]) * 4;
        most = fmaxf(most, d);
        int k = s[1] > s[0] ? 1 : 0;
        if (s[2] > s[k]) k = 2;
        samples[i].host = p->cook->weld[p->vertex[c[k]]];
    }
    *error = sqrtf(most);
    if (n) {
        qsort(slide, n, 4, by_size); qsort(bend, n, 4, by_size);
        *error = fmaxf(*error, fmaxf(slide[n * 9ull / 10] * 0.5f, bend[n * 9ull / 10] * 0.2f));
    }
    free(slide); free(bend);
    return true;
}

/* ---- one group ---- */

typedef struct {
    uint32_t *members, count;
    bool stuck;
    float sphere[4], error;
    Lump *made; uint32_t made_count;
    Words refs, corners, clusters;                          /* its members in their final form */
} Pack;

typedef struct { Cook *c; Pack *packs; } Round;

static void around_all(float out[4], const Lump *lumps, const uint32_t *members, uint32_t n) {
    V3 m = { 0, 0, 0 };
    float r = 0;
    for (uint32_t i = 0; i < n; i++) { const float *b = lumps[members[i]].ball; m = add(m, (V3){ b[0], b[1], b[2] }); }
    m = mul(m, 1.0f / (float)n);
    for (uint32_t i = 0; i < n; i++) {
        const Lump *l = &lumps[members[i]];
        r = fmaxf(r, len(sub((V3){ l->ball[0], l->ball[1], l->ball[2] }, m)) + l->ball[3]);
        r = fmaxf(r, len(sub((V3){ l->sphere[0], l->sphere[1], l->sphere[2] }, m)) + l->sphere[3]);
    }
    out[0] = m.x; out[1] = m.y; out[2] = m.z; out[3] = r * 1.0001f;
}

/* Triangles that follow each other share corners, which the graphics card then works out once. */
static void order(Tri *t, uint32_t n) {
    enum { KEPT = 16 };
    uint32_t recent[KEPT], next = 0;
    memset(recent, 0xff, sizeof recent);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t best = i;
        int most = -1;
        for (uint32_t j = i; j < n && most < 3; j++) {
            int score = 0;
            for (int k = 0; k < 3; k++) for (int r = 0; r < KEPT; r++) if (recent[r] == t[j].v[k]) { score++; break; }
            if (score > most) { most = score; best = j; }
        }
        Tri x = t[best];
        memmove(t + i + 1, t + i, (best - i) * sizeof *t);
        t[i] = x;
        for (int k = 0; k < 3; k++) {
            bool there = false;
            for (int r = 0; r < KEPT; r++) there |= recent[r] == x.v[k];
            if (!there) recent[next++ % KEPT] = x.v[k];
        }
    }
}

static uint32_t signed_byte(float x) { return (uint32_t)(uint8_t)(int8_t)lrintf(fmaxf(-1, fminf(1, x)) * 127); }

/* The directions its triangles face: an axis, and from which view on none of them can be seen. 127 is never. */
static uint32_t cone(const Cook *c, const Lump *l) {
    V3 sum = { 0, 0, 0 }, axis = sum;
    float least = 1;
    for (int pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i < l->count; i++) {
            V3 a = at(c, l->tris[i].v[0]), n = unit(cross(sub(at(c, l->tris[i].v[1]), a), sub(at(c, l->tris[i].v[2]), a)));
            if (pass == 0) sum = add(sum, n); else least = fminf(least, dot(axis, n));
        }
        axis = unit(sum);
    }
    if (least <= 0.1f) return 127u << 24;
    float wide = sqrtf(1 - least * least) + 0.03f;           /* more than rounding the axis can be off */
    return wide < 1 ? signed_byte(axis.x) | signed_byte(axis.y) << 8 | signed_byte(axis.z) << 16 | (uint32_t)ceilf(wide * 126) << 24 : 127u << 24;
}

/* Writes a cluster in its final form. The places in `refs` and `corners` count from the start of its group. */
static bool finish(const Cook *c, Lump *l, Pack *to) {
    order(l->tris, l->count);
    uint32_t own[CORNERS + 1], n = 0, corners[TRIANGLES], words[CLUSTER_WORDS] = { 0 };
    uint16_t seen[1024];
    memset(seen, 0xff, sizeof seen);
    for (uint32_t i = 0; i < l->count; i++) {
        corners[i] = 0;
        for (int k = 0; k < 3; k++) {
            uint32_t v = l->tris[i].v[k], h = (uint32_t)mix(v) & 1023;
            while (seen[h] != 0xffff && own[seen[h]] != v) h = (h + 1) & 1023;
            if (seen[h] == 0xffff) { seen[h] = (uint16_t)n; own[n++] = v; }
            corners[i] |= (uint32_t)seen[h] << (8 * k);
        }
    }
    memcpy(words, l->ball, 16); memcpy(words + 4, l->sphere, 16); memcpy(words + 8, &l->error, 4);
    words[9] = cone(c, l);
    words[10] = (uint32_t)to->refs.count; words[11] = (uint32_t)to->corners.count;
    words[12] = l->count | n << 16; words[13] = l->part;
    return push(&to->refs, own, n) && push(&to->corners, corners, l->count) && push(&to->clusters, words, CLUSTER_WORDS);
}

static bool make_coarser(const Cook *c, Pack *g, uint32_t id) {
    uint32_t total = 0, sample_count = 0;
    for (uint32_t i = 0; i < g->count; i++) { total += c->lumps[g->members[i]].count; sample_count += c->lumps[g->members[i]].sample_count; }
    Patch p;
    bool ok = patch_open(&p, c, id, c->lumps, g->members, g->count) && simplify(&p, total / 2);
    if (ok && p.alive > total * 17ull / 20) { g->stuck = true; patch_free(&p); return true; }
    Tri *left = malloc((total + 1) * sizeof *left);
    Sample *samples = malloc((sample_count + 1) * sizeof *samples), *mine = malloc((sample_count + 1) * sizeof *mine);
    uint32_t *near = malloc((sample_count + 1) * 4ull), *mine_near = malloc((sample_count + 1) * 4ull), *index = malloc((total + 1) * 4ull);
    ok = ok && left && samples && mine && near && mine_near && index;
    if (ok) {
        uint32_t n = 0;
        float finer = 0, e = 0;
        for (uint32_t i = 0; i < g->count; i++) {
            const Lump *l = &c->lumps[g->members[i]];
            memcpy(samples + n, l->samples, l->sample_count * sizeof *samples);
            n += l->sample_count;
            finer = fmaxf(finer, l->error);
        }
        find_around(&p);
        ok = compare(&p, samples, near, n, &e);
        around_all(g->sphere, c->lumps, g->members, g->count);
        /* Always more than the finer form, so that only one of the two is ever chosen. */
        g->error = fmaxf(fmaxf(finer * 1.0001f, e), g->sphere[3] * 1e-7f);
    }
    /* One material after the other. Groups have few. */
    for (uint32_t part = 0; ok;) {
        uint32_t next = NONE, n = 0, s = 0;
        for (uint32_t t = 0; t < p.tri_count; t++) if (p.part[t] != NONE && p.part[t] >= part && p.part[t] < next) next = p.part[t];
        if (next == NONE) break;
        for (uint32_t t = 0; t < p.tri_count; t++) {
            index[t] = NONE;
            if (p.part[t] != next) continue;
            for (int k = 0; k < 3; k++) left[n].v[k] = p.vertex[p.tris[t].v[k]];
            index[t] = n++;
        }
        for (uint32_t i = 0; i < sample_count; i++) if (near[i] != NONE && index[near[i]] != NONE) { mine[s] = samples[i]; mine_near[s++] = index[near[i]]; }
        ok = make_lumps(c, left, n, next, mine, mine_near, s, g->sphere, g->error, &g->made, &g->made_count);
        part = next + 1;
    }
    patch_free(&p);
    free(left); free(samples); free(mine); free(near); free(mine_near); free(index);
    return ok;
}

static void one_pack(void *all, uint32_t i) {
    Round *r = all;
    Pack *g = &r->packs[i];
    bool ok = make_coarser(r->c, g, i);
    if (ok && !g->stuck) for (uint32_t k = 0; k < g->count && ok; k++) ok = finish(r->c, &r->c->lumps[g->members[k]], g);
    if (!ok) atomic_store(&r->c->full, true);
}

/* ---- who belongs together ---- */

typedef struct { uint32_t to, weight; } Link;
typedef struct { Cook *c; uint64_t (*keys)[TRIANGLES * 3]; uint32_t *counts, from; } Sides;

/* The edges of a cluster that only one of its triangles has. */
static void one_side(void *all, uint32_t i) {
    Sides *s = all;
    const Lump *l = &s->c->lumps[s->from + i];
    uint64_t keys[1024];
    uint8_t times[1024];
    memset(keys, 0xff, sizeof keys);
    uint32_t n = 0;
    for (int pass = 0; pass < 2; pass++) for (uint32_t t = 0; t < l->count; t++) for (int k = 0; k < 3; k++) {
        uint64_t key = pair(s->c->weld[l->tris[t].v[k]], s->c->weld[l->tris[t].v[(k + 1) % 3]]);
        uint32_t h = (uint32_t)mix(key) & 1023;
        while (keys[h] != UINT64_MAX && keys[h] != key) h = (h + 1) & 1023;
        if (pass) { if (times[h] == 1) s->keys[i][n++] = key; continue; }
        if (keys[h] != key) { keys[h] = key; times[h] = 0; }
        if (times[h] < 3) times[h]++;
    }
    s->counts[i] = n;
}

static int by_number(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }

typedef struct { uint64_t code; uint32_t i; } Spot;
static int by_code(const void *a, const void *b) { const Spot *x = a, *y = b; return x->code < y->code ? -1 : x->code > y->code ? 1 : x->i < y->i ? -1 : x->i > y->i; }
static uint64_t spread(uint64_t x) {
    x = (x | x << 32) & 0x1f00000000ffffull; x = (x | x << 16) & 0x1f0000ff0000ffull; x = (x | x << 8) & 0x100f00f00f00f00full;
    x = (x | x << 4) & 0x10c30c30c30c30c3ull; return (x | x << 2) & 0x1249249249249249ull;
}

typedef struct { Link *links; uint32_t *first, *length; Spot *spots; } Map;

/* Which clusters touch, along how many edges, and all of them in an order where near ones follow each other. */
static bool find_links(Cook *c, Map *m) {
    enum { AT_ONCE = 2048 };
    uint32_t n = c->lump_count, counts[AT_ONCE];
    uint64_t *pairs = NULL, (*keys)[TRIANGLES * 3] = malloc(AT_ONCE * sizeof *keys);
    size_t pair_count = 0, pair_room = 0, used = 0;
    Table edges;
    m->links = NULL;
    m->first = calloc(n + 2ull, 4); m->length = calloc(n, 4); m->spots = malloc(n * sizeof *m->spots);
    bool ok = table(&edges, n * 64ull) && keys && m->first && m->length && m->spots;
    for (uint32_t from = 0; ok && from < n; from += AT_ONCE) {
        uint32_t some = n - from < AT_ONCE ? n - from : AT_ONCE;
        Sides s = { c, keys, counts, from };
        in_parallel(one_side, &s, some);
        for (uint32_t i = 0; ok && i < some; i++) {
            m->length[from + i] = counts[i];
            if (used + counts[i] > edges.mask / 4 * 3) {     /* longer borders than expected: a bigger table */
                Table more;
                ok = table(&more, edges.mask + 1ull);
                for (uint32_t k = 0; ok && k <= edges.mask; k++) if (edges.keys[k] != UINT64_MAX) *slot(&more, edges.keys[k]) = edges.values[k];
                table_free(&edges);
                edges = more;
            }
            for (uint32_t k = 0; ok && k < counts[i]; k++) {
                uint32_t *there = slot(&edges, keys[i][k]);
                if (*there == NONE) { *there = from + i; used++; continue; }
                if (pair_count + 2 > pair_room) {
                    uint64_t *more = realloc(pairs, (pair_room * 2 + 65536) * 8);
                    if (!more) { ok = false; break; }
                    pairs = more; pair_room = pair_room * 2 + 65536;
                }
                pairs[pair_count++] = (uint64_t)*there << 32 | (from + i);
                pairs[pair_count++] = (uint64_t)(from + i) << 32 | *there;
            }
        }
    }
    table_free(&edges);
    free(keys);
    if (ok && pair_count) qsort(pairs, pair_count, 8, by_number);
    ok = ok && (m->links = malloc((pair_count + 1) * sizeof *m->links));
    if (ok) {
        uint32_t made = 0;
        for (size_t k = 0; k < pair_count; k++) {
            if (k && pairs[k] == pairs[k - 1]) { m->links[made - 1].weight++; continue; }
            m->links[made++] = (Link){ (uint32_t)pairs[k], 1 };
            m->first[(pairs[k] >> 32) + 1]++;
        }
        for (uint32_t i = 0; i < n; i++) m->first[i + 1] += m->first[i];
        V3 lo = { INFINITY, INFINITY, INFINITY }, hi = { -INFINITY, -INFINITY, -INFINITY };
        for (uint32_t i = 0; i < n; i++) {
            const float *b = c->lumps[i].ball;
            lo = (V3){ fminf(lo.x, b[0]), fminf(lo.y, b[1]), fminf(lo.z, b[2]) }; hi = (V3){ fmaxf(hi.x, b[0]), fmaxf(hi.y, b[1]), fmaxf(hi.z, b[2]) };
        }
        float wide = fmaxf(hi.x - lo.x, fmaxf(hi.y - lo.y, hi.z - lo.z)), scale = wide > 0 ? 1048575 / wide : 0;
        for (uint32_t i = 0; i < n; i++) {
            const float *b = c->lumps[i].ball;
            m->spots[i] = (Spot){ spread((uint64_t)((b[0] - lo.x) * scale)) | spread((uint64_t)((b[1] - lo.y) * scale)) << 1 | spread((uint64_t)((b[2] - lo.z) * scale)) << 2, i };
        }
        qsort(m->spots, n, sizeof *m->spots, by_code);
    }
    free(pairs);
    return ok;
}

/* Fills `group` with the group of every cluster and answers how many there are, or 0 without memory. */
static uint32_t find_groups(Cook *c, uint32_t *group) {
    uint32_t n = c->lump_count, groups = 0, near[4096];
    Map m;
    uint32_t *gain = calloc(n, 4), *size = calloc(n, 4), *target = malloc(n * 4ull);
    if (!find_links(c, &m) || !gain || !size || !target) goto out;
    memset(group, 0xff, n * 4ull);
    for (uint32_t s = 0; s < n; s++) {
        uint32_t me = m.spots[s].i, near_count = 0, have = 0;
        if (group[me] != NONE) continue;
        V3 middle = { 0, 0, 0 };
        while (me != NONE) {
            group[me] = groups;
            const float *b = c->lumps[me].ball;
            have++;
            middle = add(mul(middle, (float)(have - 1) / (float)have), mul((V3){ b[0], b[1], b[2] }, 1.0f / (float)have));
            for (uint32_t k = m.first[me]; k < m.first[me + 1]; k++) {
                uint32_t o = m.links[k].to;
                if (group[o] != NONE) continue;
                if (gain[o] == 0) { if (near_count == 4096) continue; near[near_count++] = o; }
                gain[o] += m.links[k].weight;
            }
            me = NONE;
            if (have == GROUP) break;
            /* The one with the largest share of its border inside, and of these the nearest. */
            float best = -INFINITY;
            for (uint32_t k = 0; k < near_count; k++) {
                uint32_t o = near[k];
                if (group[o] != NONE) continue;
                const float *q = c->lumps[o].ball;
                float score = (float)gain[o] / (float)m.length[o] - 0.15f * len(sub((V3){ q[0], q[1], q[2] }, middle)) / (q[3] + 1e-20f);
                if (score > best) { best = score; me = o; }
            }
        }
        for (uint32_t k = 0; k < near_count; k++) gain[near[k]] = 0;
        size[groups++] = have;
    }
    /* Small rests go to the neighbour they share most with. What has no neighbour is put together by place. */
    for (uint32_t s = 0; s < n; s++) {
        uint32_t me = m.spots[s].i, mine = group[me], best = NONE, most = 0;
        if (size[mine] >= GROUP / 2) continue;
        for (uint32_t k = m.first[me]; k < m.first[me + 1]; k++) {
            uint32_t o = group[m.links[k].to], sum = 0;
            if (o == mine || size[o] >= MOST - 4) continue;
            for (uint32_t j = m.first[me]; j < m.first[me + 1]; j++) if (group[m.links[j].to] == o) sum += m.links[j].weight;
            if (sum > most) { most = sum; best = o; }
        }
        if (best != NONE) { group[me] = best; size[mine]--; size[best]++; }
    }
    memset(target, 0xff, n * 4ull);
    uint32_t into = NONE;
    for (uint32_t s = 0; s < n; s++) {
        uint32_t g = group[m.spots[s].i];
        if (target[g] != NONE) continue;
        target[g] = g;
        if (size[g] >= GROUP / 2) continue;
        if (into != NONE && size[into] + size[g] <= GROUP) { target[g] = into; size[into] += size[g]; } else into = g;
    }
    uint32_t *name = gain;                                   /* numbers without gaps, in the order of place */
    memset(name, 0xff, n * 4ull);
    groups = 0;
    for (uint32_t s = 0; s < n; s++) {
        uint32_t g = target[group[m.spots[s].i]];
        if (name[g] == NONE) name[g] = groups++;
        group[m.spots[s].i] = name[g];
    }
out:
    free(m.links); free(m.first); free(m.length); free(m.spots); free(gain); free(size); free(target);
    return groups;
}

/* ---- the whole ---- */

static void lump_free(Lump *l) { free(l->tris); free(l->samples); *l = (Lump){ 0 }; }

static bool add_pack(Cook *c, const Pack *g, uint32_t level, float error) {
    uint32_t words[GROUP_WORDS], refs = (uint32_t)c->refs.count, corners = (uint32_t)c->corners.count, n = (uint32_t)(g->clusters.count / CLUSTER_WORDS);
    if (c->refs.count + g->refs.count >= NONE || c->corners.count + g->corners.count >= NONE) return false;
    V3 m = { 0, 0, 0 };
    float r = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t *w = g->clusters.at + i * CLUSTER_WORDS;
        const float *b = (const float *)w;
        w[10] += refs; w[11] += corners;
        m = add(m, mul((V3){ b[0], b[1], b[2] }, 1.0f / (float)n));
    }
    for (uint32_t i = 0; i < n; i++) {
        const float *b = (const float *)(g->clusters.at + i * CLUSTER_WORDS);
        r = fmaxf(r, len(sub((V3){ b[0], b[1], b[2] }, m)) + b[3]);
    }
    memcpy(words, &(float[4]){ m.x, m.y, m.z, r * 1.0001f }, 16); memcpy(words + 4, g->sphere, 16); memcpy(words + 8, &error, 4);
    words[9] = (uint32_t)(c->clusters.count / CLUSTER_WORDS); words[10] = n; words[11] = level;
    return push(&c->refs, g->refs.at, g->refs.count) && push(&c->corners, g->corners.at, g->corners.count)
        && push(&c->clusters, g->clusters.at, g->clusters.count) && push(&c->groups, words, GROUP_WORDS);
}

/* One round. Answers false when nothing can be made coarser any more. */
static bool coarser(Cook *c, uint32_t level) {
    uint32_t n = c->lump_count, *group = malloc(n * 4ull), *members = malloc(n * 4ull);
    uint32_t groups = group && members ? find_groups(c, group) : 0;
    Pack *packs = calloc(groups + 1ull, sizeof *packs);
    if (groups == 0 || !packs) { free(group); free(packs); free(members); atomic_store(&c->full, true); return false; }
    for (uint32_t i = 0; i < n; i++) packs[group[i]].count++;
    uint32_t from = 0;
    for (uint32_t g = 0; g < groups; g++) { packs[g].members = members + from; from += packs[g].count; packs[g].count = 0; }
    for (uint32_t i = 0; i < n; i++) { Pack *g = &packs[group[i]]; g->members[g->count++] = i; }
    memset(c->stamp, 0xff, c->vertex_count * 4ull);
    for (uint32_t i = 0; i < n; i++) for (uint32_t t = 0; t < c->lumps[i].count; t++) for (int k = 0; k < 3; k++) {
        uint32_t *s = &c->stamp[c->weld[c->lumps[i].tris[t].v[k]]];
        *s = *s == NONE || *s == group[i] ? group[i] : SHARED;
    }
    Round r = { c, packs };
    in_parallel(one_pack, &r, groups);
    uint32_t total = 0, kept = 0;
    for (uint32_t g = 0; g < groups; g++) total += packs[g].stuck ? packs[g].count : packs[g].made_count;
    Lump *next = atomic_load(&c->full) ? NULL : malloc((total + 1ull) * sizeof *next);
    if (!next) atomic_store(&c->full, true);
    bool any = false;
    for (uint32_t g = 0; g < groups; g++) {
        Pack *p = &packs[g];
        if (next && p->stuck) {
            for (uint32_t i = 0; i < p->count; i++) { next[kept++] = c->lumps[p->members[i]]; c->lumps[p->members[i]] = (Lump){ 0 }; }
        } else if (next) {
            any = true;
            if (!add_pack(c, p, level, p->error)) atomic_store(&c->full, true);
            for (uint32_t i = 0; i < p->made_count; i++) { next[kept++] = p->made[i]; p->made[i] = (Lump){ 0 }; }
        }
        for (uint32_t i = 0; i < p->made_count; i++) lump_free(&p->made[i]);
        free(p->made); free(p->refs.at); free(p->corners.at); free(p->clusters.at);
    }
    for (uint32_t i = 0; i < n; i++) lump_free(&c->lumps[i]);
    free(c->lumps);
    c->lumps = next; c->lump_count = kept;
    free(group); free(packs); free(members);
    return any && !atomic_load(&c->full);
}

static bool weld(Cook *c) {
    uint32_t size = power(c->vertex_count * 2ull), mask = size - 1, *seen = malloc(size * 4ull);
    c->weld = malloc(c->vertex_count * 4ull); c->stamp = malloc(c->vertex_count * 4ull);
    if (!seen || !c->weld || !c->stamp) { free(seen); return false; }
    memset(seen, 0xff, size * 4ull);
    for (uint32_t v = 0; v < c->vertex_count; v++) {
        V3 p = add(at(c, v), (V3){ 0, 0, 0 });               /* -0 becomes 0 */
        uint32_t b[3];
        memcpy(b, &p, 12);
        uint32_t h = (uint32_t)mix(mix((uint64_t)b[0] << 32 | b[1]) ^ b[2]) & mask;
        for (;; h = (h + 1) & mask) {
            if (seen[h] == NONE) { seen[h] = v; c->weld[v] = v; break; }
            V3 q = at(c, seen[h]);
            if (q.x == p.x && q.y == p.y && q.z == p.z) { c->weld[v] = seen[h]; break; }
        }
    }
    free(seen);
    return true;
}

void asset_detail_free(uint64_t handle) {
    Cook *c = (Cook *)(uintptr_t)handle;
    if (!c) return;
    for (uint32_t i = 0; i < c->lump_count; i++) lump_free(&c->lumps[i]);
    free(c->lumps); free(c->weld); free(c->stamp);
    free(c->refs.at); free(c->corners.at); free(c->clusters.at); free(c->groups.at);
    free(c);
}

static bool leaves(Cook *c, const uint32_t *indices, const uint32_t *parts, size_t part_words) {
    bool *taken = calloc(c->vertex_count, 1);
    bool ok = taken != NULL;
    for (size_t p = 0; ok && p < part_words / 2; p++) {
        uint32_t first = parts[p * 2], count = parts[p * 2 + 1] / 3, n = 0, s = 0;
        Tri *tris = malloc((count + 1ull) * sizeof *tris);
        Sample *samples = malloc((count * 3ull + 1) * sizeof *samples);
        uint32_t *near = malloc((count * 3ull + 1) * 4);
        ok = tris && samples && near;
        for (uint32_t t = 0; ok && t < count; t++) {
            const uint32_t *v = indices + first + t * 3ull;
            uint32_t a = c->weld[v[0]], b = c->weld[v[1]], d = c->weld[v[2]];
            if (a == b || b == d || a == d) continue;       /* a triangle without area shows nothing */
            for (int k = 0; k < 3; k++) if (!taken[v[k]]) { taken[v[k]] = true; samples[s] = (Sample){ v[k], c->weld[v[k]] }; near[s++] = n; }
            tris[n++] = (Tri){ { v[0], v[1], v[2] } };
        }
        ok = ok && make_lumps(c, tris, n, (uint32_t)p, samples, near, s, NULL, 0, &c->lumps, &c->lump_count);
        free(tris); free(samples); free(near);
    }
    free(taken);
    return ok;
}

/* `parts`: first index and number of indices of every part. Answers a handle, or 0 when it cannot be done. */
uint64_t asset_detail_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn) {
    if (vn == 0 || vn % STRIDE || vn / STRIDE >= 1u << 30 || in % 3 || pn % 2) return 0;
    for (size_t i = 0; i < vn / STRIDE; i++) for (int k = 0; k < 8; k++) if (!isfinite(v[i * STRIDE + k])) return 0;
    for (size_t i = 0; i < in; i++) if (ix[i] >= vn / STRIDE) return 0;
    for (size_t p = 0; p < pn / 2; p++) if ((uint64_t)parts[p * 2] + parts[p * 2 + 1] > in) return 0;
    Cook *c = calloc(1, sizeof *c);
    if (!c) return 0;
    c->vertices = v; c->vertex_count = (uint32_t)(vn / STRIDE);
    bool ok = weld(c) && leaves(c, ix, parts, pn) && c->lump_count > 0;
    uint32_t level = 0;
    while (ok && c->lump_count > 1 && level < ROUNDS && coarser(c, level)) level++;
    ok = ok && !atomic_load(&c->full);
    /* What is left has no coarser form. */
    for (uint32_t from = 0; ok && from < c->lump_count; from += MOST) {
        Pack last = { 0 };
        uint32_t members[MOST], n = 0;
        for (uint32_t i = from; i < c->lump_count && n < MOST; i++) members[n++] = i;
        around_all(last.sphere, c->lumps, members, n);
        for (uint32_t i = 0; i < n && ok; i++) ok = finish(c, &c->lumps[members[i]], &last);
        ok = ok && add_pack(c, &last, level, ENDLESS);
        free(last.refs.at); free(last.corners.at); free(last.clusters.at);
    }
    if (!ok) { asset_detail_free((uint64_t)(uintptr_t)c); return 0; }
    return (uint64_t)(uintptr_t)c;
}

static Words *which(Cook *c, uint32_t what) { return what == 0 ? &c->refs : what == 1 ? &c->corners : what == 2 ? &c->clusters : &c->groups; }

/* what: 0 vertices of clusters, 1 triangles, 2 clusters, 3 groups. In numbers of 32 bits. */
uint64_t asset_detail_size(uint64_t handle, uint32_t what) { return handle ? which((Cook *)(uintptr_t)handle, what)->count : 0; }

void asset_detail_take(uint64_t handle, uint32_t what, uint32_t *out, size_t n) {
    Words *w = which((Cook *)(uintptr_t)handle, what);
    if (n == w->count && n) memcpy(out, w->at, n * 4);
}

/* ---- the check: knows nothing about how the forms were made ---- */

typedef struct { uint64_t *keys; int32_t *sums; uint32_t mask; } Seams;

static bool seams(Seams *s, size_t most) {
    uint32_t size = power(most * 3 / 2);
    *s = (Seams){ malloc(size * 8ull), calloc(size, 4), size - 1 };
    if (!s->keys || !s->sums) return false;
    memset(s->keys, 0xff, size * 8ull);
    return true;
}
static void seams_add(Seams *s, uint32_t a, uint32_t b) {
    uint64_t key = pair(a, b);
    uint32_t h = (uint32_t)mix(key) & s->mask;
    while (s->keys[h] != UINT64_MAX && s->keys[h] != key) h = (h + 1) & s->mask;
    s->keys[h] = key;
    s->sums[h] += a < b ? 1 : -1;
}
static uint64_t whole_triangle(uint32_t a, uint32_t b, uint32_t c, uint32_t part) {
    while (a > b || a > c) { uint32_t t = a; a = b; b = c; c = t; }           /* the smallest first, the same way round */
    return mix(mix((uint64_t)a << 32 | b) ^ ((uint64_t)part << 32 | c));
}
static float seen_error(const float *sphere, float error, V3 eye, float least) {
    return error / fmaxf(len(sub((V3){ sphere[0], sphere[1], sphere[2] }, eye)) - sphere[3], least);
}

/* 0 when all is well: the finest form is the original, errors only grow, and no choice of forms leaves a gap.
   Else the number of the test that failed. The lists must have been checked to point inside each other before. */
uint32_t asset_detail_check(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, const uint32_t *refs, size_t rn,
                            const uint32_t *corners, size_t cn, const uint32_t *clusters, size_t kn, const uint32_t *groups, size_t gn) {
    (void)rn;
    Cook c = { .vertices = v, .vertex_count = (uint32_t)(vn / STRIDE) };
    Seams s = { 0 };
    bool *open = calloc(c.vertex_count + 1ull, 1);
    size_t group_count = gn / GROUP_WORDS, cluster_count = kn / CLUSTER_WORDS;
    uint32_t wrong = 1;
    if (!open || !weld(&c) || !seams(&s, in > cn * 3 ? in : cn * 3)) goto out;

    /* The finest form has every triangle of the original once. */
    wrong = 2;
    uint64_t have = 0, want = 0, have_n = 0, want_n = 0;
    for (size_t p = 0; p < pn / 2; p++) for (uint32_t i = 0; i + 2 < parts[p * 2 + 1]; i += 3) {
        const uint32_t *t = ix + parts[p * 2] + i;
        uint32_t a = c.weld[t[0]], b = c.weld[t[1]], d = c.weld[t[2]];
        if (a == b || b == d || a == d) continue;
        want += whole_triangle(t[0], t[1], t[2], (uint32_t)p); want_n++;
        seams_add(&s, a, b); seams_add(&s, b, d); seams_add(&s, d, a);
    }
    for (uint32_t h = 0; h <= s.mask; h++) if (s.keys[h] != UINT64_MAX && s.sums[h]) open[s.keys[h] >> 32] = open[(uint32_t)s.keys[h]] = true;
    for (size_t k = 0; k < cluster_count; k++) {
        const uint32_t *w = clusters + k * CLUSTER_WORDS;
        if (((const float *)w)[8] != 0) continue;
        for (uint32_t i = 0; i < (w[12] & 0xffff); i++) {
            uint32_t t = corners[w[11] + i];
            have += whole_triangle(refs[w[10] + (t & 255)], refs[w[10] + (t >> 8 & 255)], refs[w[10] + (t >> 16 & 255)], w[13]); have_n++;
        }
    }
    if (have != want || have_n != want_n) goto out;

    /* A coarser form never claims to be better than a finer one, from wherever it is seen. */
    wrong = 3;
    float most = 0, far = 0;
    for (size_t g = 0; g < group_count; g++) {
        const float *q = (const float *)groups + g * GROUP_WORDS;
        if (q[8] < ENDLESS) most = fmaxf(most, q[8]);
        far = fmaxf(far, q[7]);
        for (uint32_t k = 0; k < groups[g * GROUP_WORDS + 10]; k++) {
            const float *w = (const float *)clusters + (groups[g * GROUP_WORDS + 9] + k) * (size_t)CLUSTER_WORDS;
            if (!(w[8] < q[8]) || !(len(sub((V3){ w[4], w[5], w[6] }, (V3){ q[4], q[5], q[6] })) + w[7] <= q[7] * 1.0001f)) goto out;
        }
    }

    /* Eight choices of forms, from the coarsest on, four of them for a view from close by: every edge has to meet its other side. */
    wrong = 4;
    for (int view = 0; view < 8 && most > 0; view++) {
        V3 eye = view & 1 ? at(&c, refs[0]) : (V3){ 0, 0, 0 };
        float limit = most * 1.001f * powf(0.2f, (float)(view / 2)) / (view & 1 ? far : 1);
        memset(s.keys, 0xff, (s.mask + 1ull) * 8);
        memset(s.sums, 0, (s.mask + 1ull) * 4);
        for (size_t g = 0; g < group_count; g++) {
            const float *q = (const float *)groups + g * GROUP_WORDS;
            if ((view & 1 ? seen_error(q + 4, q[8], eye, far * 0.01f) : q[8]) <= limit) continue;
            for (uint32_t k = 0; k < groups[g * GROUP_WORDS + 10]; k++) {
                const uint32_t *w = clusters + (groups[g * GROUP_WORDS + 9] + k) * (size_t)CLUSTER_WORDS;
                const float *f = (const float *)w;
                if ((view & 1 ? seen_error(f + 4, f[8], eye, far * 0.01f) : f[8]) > limit) continue;
                for (uint32_t i = 0; i < (w[12] & 0xffff); i++) {
                    uint32_t t = corners[w[11] + i], a = c.weld[refs[w[10] + (t & 255)]], b = c.weld[refs[w[10] + (t >> 8 & 255)]], d = c.weld[refs[w[10] + (t >> 16 & 255)]];
                    seams_add(&s, a, b); seams_add(&s, b, d); seams_add(&s, d, a);
                }
            }
        }
        for (uint32_t h = 0; h <= s.mask; h++) if (s.keys[h] != UINT64_MAX && s.sums[h] && !(open[s.keys[h] >> 32] && open[(uint32_t)s.keys[h]])) goto out;
    }
    wrong = 0;
out:
    free(open); free(c.weld); free(c.stamp); free(s.keys); free(s.sums);
    return wrong;
}

/* ---- a few whole forms of a model, for things of which a great many are seen at once ---- */

static uint32_t root(uint32_t *up, uint32_t i) { while (up[i] != i) i = up[i] = up[up[i]]; return i; }

/* Leaves, needles, petals: a cloud of small pieces that hang together with nothing. Taking corners away from such a piece leaves nothing of
   it, so of these some go and the others grow, and from afar the crown of a tree is as dense as from near. */
typedef struct { uint32_t *up, *count; V3 *middle; uint32_t first, left; float reach, grown, most; } Pieces;

static void find_pieces(Patch *p, Pieces *q) {
    const uint32_t n = p->place_count;
    float wide = 0;
    double reach = 0;
    for (uint32_t i = 0; i < n; i++) { q->up[i] = i; q->count[i] = 0; q->middle[i] = (V3){ 0, 0, 0 }; }
    for (uint32_t t = 0; t < p->tri_count; t++) for (int k = 0; k < 2; k++) {
        uint32_t a = root(q->up, p->place[p->tris[t].v[k]]), b = root(q->up, p->place[p->tris[t].v[k + 1]]);
        if (a != b) q->up[a > b ? a : b] = a > b ? b : a;
    }
    for (uint32_t t = 0; t < p->tri_count; t++) {
        const uint32_t r = root(q->up, p->place[p->tris[t].v[0]]);
        q->count[r]++;
        for (int k = 0; k < 3; k++) q->middle[r] = add(q->middle[r], p->at[p->place[p->tris[t].v[k]]]);
    }
    uint32_t pieces = 0;
    q->left = 0;
    for (uint32_t i = 0; i < n; i++) if (q->up[i] == i && q->count[i]) {
        q->middle[i] = mul(q->middle[i], 1.0f / (3 * q->count[i]));
        if (q->count[i] <= 16) { pieces++; q->left += q->count[i]; } else q->count[i] = 0;
    }
    q->grown = 1;
    if (pieces < 24) { q->left = q->first = 0; return; }
    q->first = q->left;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t r = root(q->up, i);
        wide = fmaxf(wide, len(p->at[i]));
        if (q->count[r]) { p->still[i] = true; reach += len(sub(p->at[i], q->middle[r])); }
    }
    q->reach = (float)(reach / (3.0 * pieces));
    q->most = fmaxf(1, wide * 0.2f / fmaxf(q->reach, 1e-9f));
}

/* A third of them stay, by chance but always the same ones. */
static void thin(Patch *p, Pieces *q) {
    const float grown = fminf(q->grown * sqrtf(3), q->most), more = grown / q->grown;
    if (q->left <= 24 || more < 1.2f) return;
    const double keep = (double)q->left / (more * more) / q->first;
    for (uint32_t t = 0; t < p->tri_count; t++) if (p->part[t] != NONE) {
        const uint32_t r = root(q->up, p->place[p->tris[t].v[0]]);
        if (q->count[r] && (double)(mix(r + 1ull) >> 40) / (1 << 24) > keep) { p->part[t] = NONE; p->alive--; q->left--; }
    }
    for (uint32_t i = 0; i < p->place_count; i++) {
        const uint32_t r = root(q->up, i);
        if (q->count[r]) p->at[i] = add(q->middle[r], mul(sub(p->at[i], q->middle[r]), more));
    }
    q->grown = grown;
}

/* Forms with a third of the triangles each time, down to a few. Lists: 0 the vertices of all forms, 1 the indices, 2 for every form and
   part the first index and how many, 3 how far each form is from the model at most, in metres. The first form is the model. */
uint64_t asset_forms_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn) {
    if (vn == 0 || vn % STRIDE || vn / STRIDE >= 1u << 28 || in == 0 || in % 3 || in >= 1u << 28 || pn == 0 || pn % 2) return 0;
    for (size_t i = 0; i < vn / STRIDE; i++) for (int k = 0; k < 8; k++) if (!isfinite(v[i * STRIDE + k])) return 0;
    for (size_t i = 0; i < in; i++) if (ix[i] >= vn / STRIDE) return 0;
    for (size_t p = 0; p < pn / 2; p++) if ((uint64_t)parts[p * 2] + parts[p * 2 + 1] > in) return 0;
    Cook *c = calloc(1, sizeof *c);
    if (!c) return 0;
    c->vertices = v; c->vertex_count = (uint32_t)(vn / STRIDE);
    uint32_t most = (uint32_t)(pn / 2), n = 0, samples_n = 0;
    c->lumps = calloc(most, sizeof *c->lumps);
    uint32_t *members = malloc(most * 4ull), *near = NULL, *name = malloc(c->vertex_count * 4ull);
    bool *taken = calloc(c->vertex_count, 1);
    Sample *samples = malloc(c->vertex_count * sizeof *samples);
    bool ok = c->lumps && members && name && taken && samples && weld(c);
    if (ok) memset(c->stamp, 0, c->vertex_count * 4ull);
    for (uint32_t p = 0; ok && p < most; p++) {
        Lump *l = &c->lumps[c->lump_count++];
        l->part = p;
        l->tris = malloc((parts[p * 2 + 1] / 3 + 1ull) * sizeof *l->tris);
        if (!l->tris) { ok = false; break; }
        for (uint32_t i = 0; i + 2 < parts[p * 2 + 1]; i += 3) {
            const uint32_t *t = ix + parts[p * 2] + i;
            uint32_t a = c->weld[t[0]], b = c->weld[t[1]], d = c->weld[t[2]];
            if (a == b || b == d || a == d) continue;
            l->tris[l->count++] = (Tri){ { t[0], t[1], t[2] } };
            for (int k = 0; k < 3; k++) if (!taken[t[k]]) { taken[t[k]] = true; samples[samples_n++] = (Sample){ t[k], c->weld[t[k]] }; }
        }
        if (l->count) members[n++] = p;
    }
    Patch p = { 0 };
    Pieces q = { 0 };
    near = malloc((samples_n + 1) * 4ull);
    ok = ok && near && n && patch_open(&p, c, 0, c->lumps, members, n) && patch_measure(&p);
    if (ok) {
        q = (Pieces){ .up = malloc(p.place_count * 4ull), .count = malloc(p.place_count * 4ull), .middle = malloc(p.place_count * sizeof(V3)) };
        ok = q.up && q.count && q.middle;
        if (ok) find_pieces(&p, &q);
    }
    float error = 0, bigger = 0;
    for (uint32_t form = 0; ok; form++) {
        /* What is left of the model, with only the vertices it needs. */
        memset(name, 0xff, c->vertex_count * 4ull);
        for (uint32_t k = 0; k < most && ok; k++) {
            uint32_t row[2] = { (uint32_t)c->corners.count, 0 };
            for (uint32_t t = 0; t < p.tri_count && ok; t++) {
                if (p.part[t] != k) continue;
                uint32_t out[3];
                for (int i = 0; i < 3 && ok; i++) {
                    uint32_t corner = p.tris[t].v[i], from = p.vertex[corner];
                    if (name[from] == NONE) {
                        uint32_t words[STRIDE];
                        memcpy(words, v + (size_t)from * STRIDE, sizeof words);
                        V3 place = add(p.at[p.place[corner]], p.middle);
                        if (form) memcpy(words, &place, 12);
                        name[from] = (uint32_t)(c->refs.count / STRIDE);
                        ok = push(&c->refs, words, STRIDE);
                    }
                    out[i] = name[from];
                }
                ok = ok && push(&c->corners, out, 3);
            }
            row[1] = (uint32_t)c->corners.count - row[0];
            ok = ok && push(&c->clusters, row, 2);
        }
        ok = ok && push(&c->groups, &error, 1);
        uint32_t before = p.alive;
        if (!ok || form == 7 || before <= 12) break;
        const uint32_t solid = p.alive - q.left;
        if (q.left) thin(&p, &q);
        ok = lose(&p, q.left + (solid / 3 < 8 ? 8 : solid / 3));
        if (p.alive > before * 3ull / 4 || p.alive == 0) break;
        find_around(&p);
        float e = 0;
        ok = ok && compare(&p, samples, near, samples_n, &e);
        /* Leaves may be twice as large as an error before one sees that they are fewer. */
        bigger = fmaxf(bigger * 1.2f, q.left ? fmaxf(e, q.reach * q.grown * 0.5f) : e);
        error = bigger;
    }
    patch_free(&p);
    free(q.up); free(q.count); free(q.middle);
    free(members); free(near); free(name); free(taken); free(samples);
    if (!ok) { asset_detail_free((uint64_t)(uintptr_t)c); return 0; }
    return (uint64_t)(uintptr_t)c;
}

/* ---- what is left of a model that is a dot ---- */

enum { CELLS = 64 };

/* Looks at a model from six sides, with CELLS cells each way. `looks`: for every part its colour, how much of it is not a hole, and 1 when
   it is seen from both sides. `out`: how much of the view it covers along x, y and z, in square metres; the colour of what one sees; and
   how much of the light from around reaches that, 1 for a ball and much less for the crown of a tree, whose leaves shade each other. */
uint32_t asset_afar(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, const float *looks, size_t ln, float *out, size_t on) {
    typedef struct { float deep; V3 normal; uint32_t part; } Cell;
    if (vn == 0 || vn % STRIDE || in == 0 || pn == 0 || pn % 2 || ln < pn / 2 * 5 || on < 7) return 0;
    V3 low = { INFINITY, INFINITY, INFINITY }, high = { -INFINITY, -INFINITY, -INFINITY };
    for (size_t i = 0; i < vn; i += STRIDE) {
        for (int k = 0; k < 6; k++) if (!isfinite(v[i + k])) return 0;
        low = (V3){ fminf(low.x, v[i]), fminf(low.y, v[i + 1]), fminf(low.z, v[i + 2]) };
        high = (V3){ fmaxf(high.x, v[i]), fmaxf(high.y, v[i + 1]), fmaxf(high.z, v[i + 2]) };
    }
    const float lo[3] = { low.x, low.y, low.z }, cell[3] = { fmaxf((high.x - low.x) / CELLS, 1e-9f), fmaxf((high.y - low.y) / CELLS, 1e-9f), fmaxf((high.z - low.z) / CELLS, 1e-9f) };
    Cell *cells = malloc(6 * CELLS * CELLS * sizeof *cells);
    if (!cells) return 0;
    for (int i = 0; i < 6 * CELLS * CELLS; i++) cells[i] = (Cell){ -INFINITY, { 0, 0, 0 }, NONE };
    for (size_t p = 0; p < pn / 2; p++) for (uint64_t t = parts[p * 2]; t + 2 < (uint64_t)parts[p * 2] + parts[p * 2 + 1]; t += 3) {
        if (t + 2 >= in || ix[t] >= vn / STRIDE || ix[t + 1] >= vn / STRIDE || ix[t + 2] >= vn / STRIDE) { free(cells); return 0; }
        const float *c[3] = { v + (size_t)ix[t] * STRIDE, v + (size_t)ix[t + 1] * STRIDE, v + (size_t)ix[t + 2] * STRIDE };
        for (int axis = 0; axis < 3; axis++) {
            const int a = (axis + 1) % 3, b = (axis + 2) % 3;
            float x[3], y[3];
            for (int k = 0; k < 3; k++) { x[k] = (c[k][a] - lo[a]) / cell[a]; y[k] = (c[k][b] - lo[b]) / cell[b]; }
            const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (area == 0) continue;
            const int x0 = (int)fmaxf(0, ceilf(fminf(x[0], fminf(x[1], x[2])) - 0.5f)), x1 = (int)fminf(CELLS - 1, floorf(fmaxf(x[0], fmaxf(x[1], x[2])) - 0.5f));
            const int y0 = (int)fmaxf(0, ceilf(fminf(y[0], fminf(y[1], y[2])) - 0.5f)), y1 = (int)fminf(CELLS - 1, floorf(fmaxf(y[0], fmaxf(y[1], y[2])) - 0.5f));
            for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
                const float u = i + 0.5f, w = j + 0.5f;
                const float s1 = ((u - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (w - y[0])) / area, s2 = ((x[1] - x[0]) * (w - y[0]) - (u - x[0]) * (y[1] - y[0])) / area, s0 = 1 - s1 - s2;
                if (s0 < 0 || s1 < 0 || s2 < 0) continue;
                if ((float)(mix(t * 4096 + (uint64_t)(j * CELLS + i)) >> 40) / (1 << 24) >= looks[p * 5 + 3]) continue;
                const float deep = c[0][axis] * s0 + c[1][axis] * s1 + c[2][axis] * s2;
                const V3 n = unit((V3){ c[0][3] * s0 + c[1][3] * s1 + c[2][3] * s2, c[0][4] * s0 + c[1][4] * s1 + c[2][4] * s2, c[0][5] * s0 + c[1][5] * s1 + c[2][5] * s2 });
                for (int back = 0; back < 2; back++) {       /* from the far end of the axis, and from its start */
                    Cell *q = &cells[((axis * 2 + back) * CELLS + j) * CELLS + i];
                    const float d = back ? -deep : deep;
                    if (d > q->deep) *q = (Cell){ d, n, (uint32_t)p };
                }
            }
        }
    }
    double covered[3] = { 0 }, color[3] = { 0 }, all = 0, open = 0, light = 0;
    for (int side = 0; side < 6; side++) {
        const int axis = side / 2, a = (axis + 1) % 3, b = (axis + 2) % 3;
        const double share = (double)cell[a] * cell[b];
        for (int j = 0; j < CELLS; j++) for (int i = 0; i < CELLS; i++) {
            const Cell *q = &cells[(side * CELLS + j) * CELLS + i];
            if (q->part == NONE) continue;
            covered[axis] += share / 2;
            all += share;
            for (int k = 0; k < 3; k++) color[k] += share * looks[q->part * 5 + k];
            float at[3], n[3] = { q->normal.x, q->normal.y, q->normal.z };
            at[axis] = side % 2 ? -q->deep : q->deep; at[a] = lo[a] + (i + 0.5f) * cell[a]; at[b] = lo[b] + (j + 0.5f) * cell[b];
            if ((side % 2 ? -n[axis] : n[axis]) < 0) for (int k = 0; k < 3; k++) n[k] = -n[k];
            for (int from = 0; from < 6; from++) {
                const int up = from / 2, e = (up + 1) % 3, f = (up + 2) % 3;
                const float much = from % 2 ? -n[up] : n[up];
                if (much <= 0.05f) continue;
                const int x = (int)((at[e] - lo[e]) / cell[e]), y = (int)((at[f] - lo[f]) / cell[f]);
                const Cell *first = &cells[(from * CELLS + (y < 0 ? 0 : y > CELLS - 1 ? CELLS - 1 : y)) * CELLS + (x < 0 ? 0 : x > CELLS - 1 ? CELLS - 1 : x)];
                light += share * much;
                /* Slanted surfaces reach some cells deep within one. */
                if (first->part == NONE || (from % 2 ? -at[up] : at[up]) >= first->deep - 1.5f * cell[up] - fmaxf(cell[e], cell[f]) * fminf(sqrtf(fmaxf(1 - much * much, 0)) / much, 3)) open += share * much;
            }
        }
    }
    free(cells);
    for (int k = 0; k < 3; k++) { out[k] = (float)covered[k]; out[3 + k] = all > 0 ? (float)(color[k] / all) : 0; }
    out[6] = light > 0 ? (float)(open / light) : 1;
    return 1;
}
