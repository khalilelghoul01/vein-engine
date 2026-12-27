/* Coarser forms of a figure with bones, for when it is small in the picture: people of a crowd, animals, the player. asset/detail.c cuts the figure and says how far each piece
   is from the original at most, as for anything else, and a form is a choice of those pieces. Corners stay corners of the original, so they hang on their bones as before.

   A straight arm needs no corners between the shoulder and the hand, and an arm that bends does. So the figure is cut in a pose in which every joint is bent.

   The corners are put in another order: first those of the coarsest form, then what each finer one needs more. So whoever draws a form has to move only the first corners.

   What the clothes cover is left out of the coarser forms: two layers that lie closer to each other than a form is exact would show through each other. */
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

uint64_t asset_detail_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn);
uint64_t asset_detail_size(uint64_t made, uint32_t what);
void asset_detail_take(uint64_t made, uint32_t what, uint32_t *out, size_t n);
void asset_detail_free(uint64_t made);
/* Lets a helper do something beside the picture, see forms.c. */
uint32_t render_aside(void (*run)(void *), void (*end)(void *), void *of);
void *render_aside_done(uint32_t ticket);

enum { CLUSTER = 16, GROUP = 12, STRIDE = 12, FORMS = 7, LEAST = 120 };
enum { VERTICES, TRIANGLES, CLUSTERS, GROUPS, LISTS };
enum { OUT_VERTICES, OUT_ON, OUT_BY, OUT_CORNERS, OUT_FORMS, OUTS };

typedef struct { uint32_t *at; size_t n, room; } Words;
/* A figure that is cut, and what came out: nothing when it has no coarser form. */
typedef struct {
    float *v, *rows; uint32_t *ix, *parts, *hair, *on, *by; size_t vn, in, pn, rn; bool plain;
    Words out[OUTS];
} Thin;

static bool push(Words *w, const void *from, size_t n) {
    if (w->n + n > w->room) {
        uint32_t *more = realloc(w->at, (w->n + n) * 8 + 1024);
        if (!more) return false;
        w->at = more; w->room = (w->n + n) * 2 + 256;
    }
    memcpy(w->at + w->n, from, n * 4);
    w->n += n;
    return true;
}
static float number(uint32_t bits) { float f; memcpy(&f, &bits, 4); return f; }

/* ---- what is covered ---- */

typedef struct { const float *v; const uint32_t *ix; uint32_t *cells, *list, *part; float low[3], cell; int32_t wide[3]; uint32_t n; uint8_t *hidden; const uint8_t *asked; atomic_uint_least32_t *next; uint32_t corners; } Cover;

static const float *spot(const Cover *c, uint32_t t, int k) { return c->v + (size_t)c->ix[t * 3 + (uint32_t)k] * STRIDE; }
static int32_t in_cell(const Cover *c, float x, int k) { const int32_t i = (int32_t)floorf((x - c->low[k]) / c->cell); return i < 0 ? 0 : i >= c->wide[k] ? c->wide[k] - 1 : i; }

/* Whether a ray meets the inside of another part before `far`. */
static bool meets(const Cover *c, const float *p, const float *way, float far, uint32_t own) {
    int32_t a[3], b[3];
    for (int k = 0; k < 3; k++) { const float q = p[k] + way[k] * far; a[k] = in_cell(c, fminf(p[k], q), k); b[k] = in_cell(c, fmaxf(p[k], q), k); }
    for (int32_t z = a[2]; z <= b[2]; z++) for (int32_t y = a[1]; y <= b[1]; y++) for (int32_t x = a[0]; x <= b[0]; x++) {
        const size_t at = ((size_t)z * (size_t)c->wide[1] + (size_t)y) * (size_t)c->wide[0] + (size_t)x;
        for (uint32_t i = c->cells[at]; i < c->cells[at + 1]; i++) {
            const uint32_t t = c->list[i];
            if (c->part[t] == own) continue;
            const float *q = spot(c, t, 0), *r = spot(c, t, 1), *s = spot(c, t, 2);
            const float e[3] = { r[0] - q[0], r[1] - q[1], r[2] - q[2] }, f[3] = { s[0] - q[0], s[1] - q[1], s[2] - q[2] };
            const float n[3] = { e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0] };
            const float d = n[0] * way[0] + n[1] * way[1] + n[2] * way[2];
            if (!(d > 0)) continue;
            const float o[3] = { q[0] - p[0], q[1] - p[1], q[2] - p[2] };
            const float u = (o[0] * n[0] + o[1] * n[1] + o[2] * n[2]) / d;
            if (u < 0 || u > far) continue;
            const float h[3] = { way[0] * u - o[0], way[1] * u - o[1], way[2] * u - o[2] };
            const float m[3] = { h[1] * f[2] - h[2] * f[1], h[2] * f[0] - h[0] * f[2], h[0] * f[1] - h[1] * f[0] };
            const float l[3] = { e[1] * h[2] - e[2] * h[1], e[2] * h[0] - e[0] * h[2], e[0] * h[1] - e[1] * h[0] };
            const float nn = n[0] * n[0] + n[1] * n[1] + n[2] * n[2], g = (m[0] * n[0] + m[1] * n[1] + m[2] * n[2]) / nn, w = (l[0] * n[0] + l[1] * n[1] + l[2] * n[2]) / nn;
            if (g >= 0 && w >= 0 && g + w <= 1) return true;
        }
    }
    return false;
}

/* A corner is covered when cloth is close above it, straight and to four sides. */
static void *covering(void *user) {
    Cover *c = user;
    for (uint32_t at; (at = atomic_fetch_add(c->next, 256)) < c->corners;) for (uint32_t i = at; i < at + 256 && i < c->corners; i++) {
        if (!c->asked[i]) continue;
        const uint32_t own = c->asked[i] - 1u;
        const float *v = c->v + (size_t)i * STRIDE, *n = v + 3;
        const float up[3] = { fabsf(n[0]) < 0.6f, fabsf(n[0]) >= 0.6f, 0 };
        float x[3] = { n[1] * up[2] - n[2] * up[1], n[2] * up[0] - n[0] * up[2], n[0] * up[1] - n[1] * up[0] };
        const float l = sqrtf(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
        if (!(l > 0)) continue;
        for (int k = 0; k < 3; k++) x[k] /= l;
        const float y[3] = { n[1] * x[2] - n[2] * x[1], n[2] * x[0] - n[0] * x[2], n[0] * x[1] - n[1] * x[0] };
        const float from[3] = { v[0] - n[0] * 0.002f, v[1] - n[1] * 0.002f, v[2] - n[2] * 0.002f };
        bool all = meets(c, from, n, 0.05f, own);
        for (int k = 0; k < 4 && all; k++) {
            const float a = k & 1 ? 0 : k & 2 ? -0.707f : 0.707f, b = k & 1 ? (k & 2 ? -0.707f : 0.707f) : 0;
            all = meets(c, from, (float[3]){ n[0] * 0.707f + x[0] * a + y[0] * b, n[1] * 0.707f + x[1] * a + y[1] * b, n[2] * 0.707f + x[2] * a + y[2] * b }, 0.08f, own);
        }
        c->hidden[i] = all;
    }
    return NULL;
}

/* `hidden`: for every corner whether it is under another part. False when there is no memory for it. */
static bool cover(const float *v, uint32_t corners, const uint32_t *ix, const uint32_t *parts, size_t parts_n, uint8_t *hidden) {
    uint32_t all = 0;
    for (size_t p = 0; p < parts_n; p++) all += parts[p * 2 + 1] / 3;
    Cover c = { .v = v, .cell = 0.03f, .hidden = hidden, .corners = corners, .low = { INFINITY, INFINITY, INFINITY } };
    float high[3] = { -INFINITY, -INFINITY, -INFINITY };
    uint32_t *own = malloc((size_t)all * 12 + 4);
    uint8_t *asked = calloc(corners, 1);
    c.part = malloc((size_t)all * 4 + 4);
    bool ok = own && asked && c.part;
    for (size_t p = 0; ok && p < parts_n; p++) for (uint32_t k = 0; k + 2 < parts[p * 2 + 1]; k += 3) {
        const uint32_t *t = ix + parts[p * 2] + k;
        memcpy(own + (size_t)c.n * 3, t, 12);
        c.part[c.n++] = (uint32_t)p;
        for (int i = 0; i < 3; i++) { asked[t[i]] = (uint8_t)(p < 254 ? p + 1 : 0); for (int j = 0; j < 3; j++) { c.low[j] = fminf(c.low[j], v[(size_t)t[i] * STRIDE + (size_t)j]); high[j] = fmaxf(high[j], v[(size_t)t[i] * STRIDE + (size_t)j]); } }
    }
    c.ix = own; c.asked = asked;
    size_t cells = 1;
    if (ok && c.n) {
        for (int k = 0; k < 3; k++) c.cell = fmaxf(c.cell, (high[k] - c.low[k]) / 100);
        for (int k = 0; k < 3; k++) { c.wide[k] = (int32_t)((high[k] - c.low[k]) / c.cell) + 1; cells *= (size_t)c.wide[k]; }
    }
    c.cells = ok ? calloc(cells + 2, 4) : NULL;
    ok = ok && c.cells;
    /* Counted first, then filled. */
    for (int turn = 0; ok && turn < 2; turn++) {
        for (uint32_t t = 0; t < c.n; t++) {
            int32_t a[3], b[3];
            for (int k = 0; k < 3; k++) {
                const float p = spot(&c, t, 0)[k], q = spot(&c, t, 1)[k], r = spot(&c, t, 2)[k];
                a[k] = in_cell(&c, fminf(p, fminf(q, r)), k); b[k] = in_cell(&c, fmaxf(p, fmaxf(q, r)), k);
            }
            for (int32_t z = a[2]; z <= b[2]; z++) for (int32_t y = a[1]; y <= b[1]; y++) for (int32_t x = a[0]; x <= b[0]; x++) {
                const size_t at = ((size_t)z * (size_t)c.wide[1] + (size_t)y) * (size_t)c.wide[0] + (size_t)x;
                if (!turn) c.cells[at + 2]++; else c.list[c.cells[at + 1]++] = t;
            }
        }
        if (turn) break;
        for (size_t k = 2; k < cells + 2; k++) c.cells[k] += c.cells[k - 1];
        ok = (c.list = malloc((size_t)c.cells[cells + 1] * 4 + 4)) != NULL;
    }
    if (ok && c.n) {
        atomic_uint_least32_t next = 0;
        c.next = &next;
        pthread_t helpers[7];
        int made = 0;
        const long cores = sysconf(_SC_NPROCESSORS_ONLN) - 1;
        while (made < 7 && made < cores && pthread_create(&helpers[made], NULL, covering, &c) == 0) made++;
        covering(&c);
        for (int k = 0; k < made; k++) pthread_join(helpers[k], NULL);
    }
    free(own); free(asked); free(c.part); free(c.cells); free(c.list);
    return ok;
}

/* ---- the forms ---- */

typedef struct { uint32_t *list[LISTS]; size_t size[LISTS]; } Cut;

/* How many triangles are drawn when an error of `most` is allowed. `worst`: how far off the worst of them is. `used`: which clusters they are. */
static uint32_t pick(const Cut *m, float most, float *worst, uint8_t *used) {
    uint32_t n = 0;
    *worst = 0;
    if (used) memset(used, 0, m->size[CLUSTERS] / CLUSTER);
    for (size_t g = 0; g + GROUP <= m->size[GROUPS]; g += GROUP) {
        if (number(m->list[GROUPS][g + 8]) <= most) continue;
        for (uint32_t k = 0; k < m->list[GROUPS][g + 10]; k++) {
            const uint32_t c = m->list[GROUPS][g + 9] + k, *at = m->list[CLUSTERS] + (size_t)c * CLUSTER;
            const float e = number(at[8]);
            if (e > most) continue;
            *worst = fmaxf(*worst, e);
            n += at[12] % 65536;
            if (used) used[c] = 1;
        }
    }
    return n;
}

/* Corner `c` of the original as the forms call it. */
static bool corner(Thin *t, uint32_t *name, uint32_t c) {
    if (name[c] == UINT32_MAX) {
        name[c] = (uint32_t)t->out[OUT_ON].n;
        if (!push(&t->out[OUT_VERTICES], t->v + (size_t)c * STRIDE, STRIDE) || !push(&t->out[OUT_ON], &t->on[c], 1) || !push(&t->out[OUT_BY], &t->by[c], 1)) return false;
    }
    return push(&t->out[OUT_CORNERS], &name[c], 1);
}

/* Of `every` strands of hair one stays, and it is wider, around the middle of its roots and of its tips. Four corners and two triangles each, see bone/fur.blood. */
static bool comb(Thin *t, uint32_t from, uint32_t n, uint32_t every) {
    const float wider = powf((float)every, 0.62f);
    for (uint32_t s = 0; s < n / 6; s += every) {
        const uint32_t root = t->ix[from + s * 6], new = (uint32_t)t->out[OUT_ON].n;
        float four[4 * STRIDE];
        memcpy(four, t->v + (size_t)root * STRIDE, sizeof four);
        static const int ends[2][2] = { { 0, 1 }, { 3, 2 } };
        for (int e = 0; e < 2; e++) for (int k = 0; k < 3; k++) {
            float *a = &four[ends[e][0] * STRIDE + k], *b = &four[ends[e][1] * STRIDE + k];
            const float middle = (*a + *b) / 2, half = (*b - *a) / 2 * wider;
            *a = middle - half; *b = middle + half;
        }
        if (!push(&t->out[OUT_VERTICES], four, 4 * STRIDE) || !push(&t->out[OUT_ON], t->on + root, 4) || !push(&t->out[OUT_BY], t->by + root, 4)
            || !push(&t->out[OUT_CORNERS], (uint32_t[6]){ new, new + 1, new + 2, new, new + 2, new + 3 }, 6)) return false;
    }
    return true;
}

/* The figure as its bones bring it to where `rows` say. */
static void pose(const Thin *t, float *out) {
    for (size_t c = 0; c < t->vn / STRIDE; c++) {
        const float *v = t->v + c * STRIDE;
        float m[12] = { 0 }, *o = out + c * STRIDE;
        for (int k = 0; k < 4; k++) {
            const float much = (float)(t->by[c] >> (k * 8) & 255) / 255;
            const size_t hold = t->on[c] >> (k * 8) & 255;
            if (much > 0 && (hold + 1) * 12 <= t->rn) for (int i = 0; i < 12; i++) m[i] += t->rows[hold * 12 + (size_t)i] * much;
        }
        memcpy(o, v, STRIDE * 4);
        for (int i = 0; i < 3; i++) {
            o[i] = m[i * 4] * v[0] + m[i * 4 + 1] * v[1] + m[i * 4 + 2] * v[2] + m[i * 4 + 3];
            o[3 + i] = m[i * 4] * v[3] + m[i * 4 + 1] * v[4] + m[i * 4 + 2] * v[5];
        }
        const float l = hypotf(o[3], hypotf(o[4], o[5]));
        for (int i = 3; i < 6; i++) o[i] = l > 0 ? o[i] / l : v[i];
    }
}

/* One form: which clusters it has, how many triangles, and its error. */
typedef struct { uint8_t *used; float error; } Form;

static void thin_out(void *of) {
    Thin *t = of;
    const uint32_t corners = (uint32_t)(t->vn / STRIDE);
    const size_t parts_n = t->pn / 2, row_n = 2 + t->pn;
    uint32_t *solid = malloc(t->pn * 4), *seen = malloc(t->in * 4 + 4), *name = malloc((size_t)corners * 4), *rows = calloc((FORMS + 1) * row_n, 4), all = 0, left = 0, forms = 0;
    float *shape = malloc(t->vn * 4);
    uint8_t *hidden = calloc(corners, 1);
    Cut m = { 0 };
    Form form[FORMS] = { { 0 } };
    bool ok = solid && seen && name && rows && shape && hidden;
    if (ok) {
        memcpy(solid, t->parts, t->pn * 4);
        for (size_t p = 0; p < parts_n; p++) { if (t->hair[p]) solid[p * 2 + 1] = 0; all += solid[p * 2 + 1] / 3; }
        ok = all >= LEAST * 4 && cover(t->v, corners, t->ix, solid, parts_n, hidden);
    }
    if (ok) {
        pose(t, shape);
        /* How far a picture slides over the surface counts as an error too, so without pictures there must be nothing that could slide. */
        if (t->plain) for (size_t k = 0; k + STRIDE <= t->vn; k += STRIDE) shape[k + 6] = shape[k + 7] = 0;
        for (size_t p = 0; p < parts_n; p++) {
            const uint32_t from = left;
            for (uint32_t k = 0; k + 2 < solid[p * 2 + 1]; k += 3) {
                const uint32_t *c = t->ix + t->parts[p * 2] + k;
                if (hidden[c[0]] && hidden[c[1]] && hidden[c[2]]) continue;
                memcpy(seen + left, c, 12);
                left += 3;
            }
            solid[p * 2] = from; solid[p * 2 + 1] = left - from;
        }
        const uint64_t made = asset_detail_make(shape, t->vn, seen, left, solid, t->pn);
        ok = made != 0;
        for (uint32_t k = 0; k < LISTS && ok; k++) {
            m.size[k] = (size_t)asset_detail_size(made, k);
            ok = (m.list[k] = malloc(m.size[k] * 4 + 4)) != NULL;
            if (ok) asset_detail_take(made, k, m.list[k], m.size[k]);
        }
        asset_detail_free(made);
    }
    const size_t clusters = m.size[CLUSTERS] / CLUSTER;
    /* The first has almost everything that shows, and each one after it a third of the triangles. */
    uint32_t before = left / 3;
    for (uint32_t want = before / 2; ok && forms < FORMS && want >= LEAST; want = before / 3) {
        float low = 0, high = 1e-6f, worst;
        while (pick(&m, high, &worst, NULL) > want && high < 1e6f) { low = high; high *= 2; }
        for (int k = 0; k < 24; k++) { const float middle = (low + high) / 2; if (pick(&m, middle, &worst, NULL) > want) low = middle; else high = middle; }
        if (!(form[forms].used = malloc(clusters + 1))) { ok = false; break; }
        const uint32_t n = pick(&m, high, &form[forms].error, form[forms].used);
        if (n == 0 || n > want) break;                       /* it does not get any coarser */
        forms++;
        before = n;
    }
    /* The coarsest first, for the order of the corners. */
    if (ok && forms) memset(name, 0xff, (size_t)corners * 4);
    for (uint32_t f = forms + 1; ok && forms && f-- > 0;) {
        uint32_t *row = rows + f * row_n;
        for (uint32_t p = 0; p < parts_n && ok; p++) {
            const uint32_t from = (uint32_t)t->out[OUT_CORNERS].n;
            if (!f) for (uint32_t k = t->parts[p * 2]; k < t->parts[p * 2] + t->parts[p * 2 + 1] && ok; k++) ok = corner(t, name, t->ix[k]);
            else if (t->hair[p]) ok = comb(t, t->parts[p * 2], t->parts[p * 2 + 1], 1u << f);
            else for (size_t c = 0; c < clusters && ok; c++) {
                const uint32_t *a = m.list[CLUSTERS] + c * CLUSTER;
                if (!form[f - 1].used[c] || a[13] != p) continue;
                for (uint32_t q = a[11]; q < a[11] + a[12] % 65536 && ok; q++) for (int k = 0; k < 3 && ok; k++) ok = corner(t, name, m.list[VERTICES][a[10] + (m.list[TRIANGLES][q] >> (k * 8) & 255)]);
            }
            row[2 + p * 2] = from; row[3 + p * 2] = (uint32_t)t->out[OUT_CORNERS].n - from;
        }
        if (f) memcpy(row, &form[f - 1].error, 4);
        row[1] = (uint32_t)t->out[OUT_ON].n;
    }
    ok = ok && forms && push(&t->out[OUT_FORMS], rows, (forms + 1) * row_n);
    if (getenv("RENDER_DRAWS")) {
        uint32_t covered = 0;
        for (uint32_t k = 0; k < corners; k++) covered += hidden[k];
        fprintf(stderr, "figure of %u corners, %u covered, %u of %u triangles left:\n", corners, covered, left / 3, all);
        for (uint32_t f = 0; ok && f <= forms; f++) {
            fprintf(stderr, "   error %.4f m, %u corners, triangles", (double)(f ? form[f - 1].error : 0), rows[f * row_n + 1]);
            for (size_t p = 0; p < parts_n; p++) fprintf(stderr, " %u", rows[f * row_n + 3 + p * 2] / 3);
            fprintf(stderr, "\n");
        }
    }
    if (!ok) for (int k = 0; k < OUTS; k++) t->out[k].n = 0;
    for (int k = 0; k < LISTS; k++) free(m.list[k]);
    for (int k = 0; k < FORMS; k++) free(form[k].used);
    free(solid); free(seen); free(name); free(rows); free(shape); free(hidden);
}

static void thin_free(void *of) {
    Thin *t = of;
    for (int k = 0; k < OUTS; k++) free(t->out[k].at);
    free(t->v); free(t->rows); free(t->ix); free(t->parts); free(t->hair); free(t->on); free(t->by); free(t);
}

static void *copied(const void *from, size_t n) { void *p = malloc(n * 4 + 4); if (p) memcpy(p, from, n * 4); return p; }

/* `v`, `on`, `by`: the figure as in `bone.Figure`. `rows`: a pose in which every joint is bent. `parts`: first index and how many of each. `hair`: 1 for a part that is strands.
   `plain`: it wears no picture. The answer is a ticket for `render_forms_ended`, or 0 when it stays as it is. The lists are its corners, what they hang on, how much, the indices, and for each form, the finest first: its error in metres, how many of the corners it needs, and the first
   index and how many of each part. */
uint32_t render_thin_begin(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, const uint32_t *hair, size_t hn,
                           const uint32_t *on, size_t on_n, const uint32_t *by, size_t by_n, const float *rows, size_t rn, uint32_t plain) {
    const size_t corners = vn / STRIDE;
    if (!vn || vn % STRIDE || on_n != corners || by_n != corners || !pn || pn % 2 || hn != pn / 2 || !rn || rn % 12) return 0;
    for (size_t k = 0; k < in; k++) if (ix[k] >= corners) return 0;
    for (size_t p = 0; p < pn; p += 2) {
        if ((uint64_t)parts[p] + parts[p + 1] > in || parts[p + 1] % 3) return 0;
        /* Strands are four corners behind each other. */
        if (hair[p / 2]) for (uint32_t k = parts[p]; k + 5 < parts[p] + parts[p + 1]; k += 6) if (ix[k] + 4ull > corners) return 0;
    }
    Thin *t = calloc(1, sizeof *t);
    if (!t) return 0;
    *t = (Thin){ copied(v, vn), copied(rows, rn), copied(ix, in), copied(parts, pn), copied(hair, hn), copied(on, on_n), copied(by, by_n), vn, in, pn, rn, plain != 0, { { 0 } } };
    if (!t->v || !t->rows || !t->ix || !t->parts || !t->hair || !t->on || !t->by) { thin_free(t); return 0; }
    return render_aside(thin_out, thin_free, t);
}

/* How long a list is, and what is in it, once `render_forms_ended`. */
uint32_t render_thin_size(uint32_t ticket, uint32_t what) { const Thin *t = render_aside_done(ticket); return t && what < OUTS ? (uint32_t)t->out[what].n : 0; }
void render_thin_take(uint32_t ticket, uint32_t what, uint32_t *out, size_t n) { const Thin *t = render_aside_done(ticket); if (t && what < OUTS && n && n == t->out[what].n) memcpy(out, t->out[what].at, n * 4); }
