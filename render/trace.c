#include "trace.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { BINS = 12 };

typedef struct { float low[3], high[3]; } Box;
static const Box EMPTY = { { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX } };

static void grow(Box *b, const float *low, const float *high) {
    for (int k = 0; k < 3; k++) { if (low[k] < b->low[k]) b->low[k] = low[k]; if (high[k] > b->high[k]) b->high[k] = high[k]; }
}
static float skin(const Box *b) {
    float x = b->high[0] - b->low[0], y = b->high[1] - b->low[1], z = b->high[2] - b->low[2];
    return x < 0 ? 0 : x * y + y * z + z * x;
}

/* Splits order[from .. to) where rays are expected to cost least (binned surface area). Returns the first of the second half. */
static uint32_t split(const float *boxes, uint32_t *order, uint32_t from, uint32_t to) {
    Box mid = EMPTY;
    for (uint32_t i = from; i < to; i++) {
        const float *b = boxes + order[i] * 6;
        float c[3] = { b[0] + b[3], b[1] + b[4], b[2] + b[5] };
        grow(&mid, c, c);
    }
    float best = FLT_MAX;
    int axis = -1, cut = 0;
    for (int k = 0; k < 3; k++) {
        float wide = mid.high[k] - mid.low[k];
        if (!(wide > 0)) continue;
        Box bin[BINS]; uint32_t count[BINS] = { 0 };
        for (int j = 0; j < BINS; j++) bin[j] = EMPTY;
        float scale = BINS * 0.9999f / wide;
        for (uint32_t i = from; i < to; i++) {
            const float *b = boxes + order[i] * 6;
            int j = (int)((b[k] + b[k + 3] - mid.low[k]) * scale);
            grow(&bin[j], b, b + 3); count[j]++;
        }
        float right[BINS]; Box sum = EMPTY; uint32_t n = 0;
        for (int j = BINS - 1; j > 0; j--) { grow(&sum, bin[j].low, bin[j].high); n += count[j]; right[j] = skin(&sum) * (float)n; }
        sum = EMPTY; n = 0;
        for (int j = 0; j + 1 < BINS; j++) {
            grow(&sum, bin[j].low, bin[j].high); n += count[j];
            float cost = skin(&sum) * (float)n + right[j + 1];
            if (n > 0 && n < to - from && cost < best) { best = cost; axis = k; cut = j; }
        }
    }
    if (axis < 0) return from + (to - from) / 2;
    float scale = BINS * 0.9999f / (mid.high[axis] - mid.low[axis]);
    uint32_t i = from, j = to;
    while (i < j) {
        const float *b = boxes + order[i] * 6;
        if ((int)((b[axis] + b[axis + 3] - mid.low[axis]) * scale) <= cut) i++;
        else { uint32_t t = order[i]; order[i] = order[--j]; order[j] = t; }
    }
    return i == from || i == to ? from + (to - from) / 2 : i;
}

uint32_t tree_build(const float *boxes, uint32_t n, uint32_t leaf, uint32_t *order, TreeNode *nodes) {
    typedef struct { uint32_t from, to, node, deep; int side; } Job;
    Job fixed[128], *jobs = fixed;
    uint32_t made = 1, waiting = 0;
    memset(nodes, 0, sizeof *nodes);
    /* Turned inside out, an empty box would be hit by every ray: so a point nobody gets to. */
    for (int k = 0; k < 3; k++) { nodes->low0[k] = nodes->low1[k] = nodes->high0[k] = nodes->high1[k] = 1e30f; }
    for (uint32_t i = 0; i < n; i++) order[i] = i;
    if (n == 0) return 1;
    uint32_t half = n <= leaf ? n : split(boxes, order, 0, n);
    if (half < n) jobs[waiting++] = (Job){ half, n, 0, 1, 1 };
    jobs[waiting++] = (Job){ 0, half, 0, 1, 0 };
    while (waiting) {
        Job j = jobs[--waiting];
        Box b = EMPTY;
        for (uint32_t i = j.from; i < j.to; i++) grow(&b, boxes + order[i] * 6, boxes + order[i] * 6 + 3);
        TreeNode *in = &nodes[j.node];
        memcpy(j.side ? in->low1 : in->low0, b.low, 12);
        memcpy(j.side ? in->high1 : in->high0, b.high, 12);
        uint32_t count = j.to - j.from;
        /* The waiting list holds one entry per level. It is only full for a tree gone wrong: then the rest becomes one leaf. */
        if (count <= leaf || waiting + 2 > 128) {
            if (j.side) { in->at1 = j.from; in->n1 = count; } else { in->at0 = j.from; in->n0 = count; }
            continue;
        }
        uint32_t next = made++, middle = j.deep > 24 ? j.from + count / 2 : split(boxes, order, j.from, j.to);   /* never deeper than a shader can follow */
        if (j.side) { in->at1 = next; in->n1 = 0; } else { in->at0 = next; in->n0 = 0; }
        memset(&nodes[next], 0, sizeof *nodes);
        jobs[waiting++] = (Job){ middle, j.to, next, j.deep + 1, 1 };
        jobs[waiting++] = (Job){ j.from, middle, next, j.deep + 1, 0 };
    }
    return made;
}

void tree_refit(const float *boxes, const uint32_t *order, TreeNode *nodes, uint32_t nodes_n) {
    for (uint32_t k = nodes_n; k-- > 0; ) {                  /* what is inside of a node was made after it */
        TreeNode *in = &nodes[k];
        for (int side = 0; side < 2; side++) {
            const uint32_t at = side ? in->at1 : in->at0, n = side ? in->n1 : in->n0;
            if (n == 0 && at <= k) continue;                 /* an unused half */
            Box b = EMPTY;
            for (uint32_t i = at; i < at + n; i++) grow(&b, boxes + order[i] * 6, boxes + order[i] * 6 + 3);
            if (n == 0) { grow(&b, nodes[at].low0, nodes[at].high0); grow(&b, nodes[at].low1, nodes[at].high1); }
            memcpy(side ? in->low1 : in->low0, b.low, 12);
            memcpy(side ? in->high1 : in->high0, b.high, 12);
        }
    }
}

float tree_worth(const TreeNode *nodes, uint32_t nodes_n) {
    double sum = 0;
    Box all = EMPTY;
    for (uint32_t k = 0; k < nodes_n; k++) {
        const TreeNode *in = &nodes[k];
        Box a = EMPTY, b = EMPTY;
        if (in->n0 || in->at0 > k) grow(&a, in->low0, in->high0);
        if (in->n1 || in->at1 > k) grow(&b, in->low1, in->high1);
        sum += skin(&a) + skin(&b);
        if (k == 0) { all = a; if (b.low[0] <= b.high[0]) grow(&all, b.low, b.high); }
    }
    const float most = skin(&all);
    return most > 0 ? (float)(sum / most) : 0;
}

uint32_t tree_glow(float r, float g, float b) {
    float most = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (!(most > 1e-5f)) return 0;
    if (most > 60000) { r *= 60000 / most; g *= 60000 / most; b *= 60000 / most; most = 60000; }
    int e; frexpf(most, &e);
    if (e < -15) e = -15;
    float scale = ldexpf(1.0f, 9 - e);
    uint32_t x = (uint32_t)(r * scale + 0.5f), y = (uint32_t)(g * scale + 0.5f), z = (uint32_t)(b * scale + 0.5f);
    if (x > 511) x = 511; if (y > 511) y = 511; if (z > 511) z = 511;
    return x | y << 9 | z << 18 | (uint32_t)(e + 15) << 27;
}

/* Moves every vertex to the first one in its cell of a grid, and leaves out triangles that shrink to nothing. Returns the triangles left. */
static uint32_t coarser(const float *v, uint32_t vn, const uint32_t *ix, uint32_t tn, const Box *b, uint32_t cells, uint32_t *stand, uint32_t *kept) {
    float wide = 1e-9f;
    for (int k = 0; k < 3; k++) if (b->high[k] - b->low[k] > wide) wide = b->high[k] - b->low[k];
    float scale = (float)cells / wide;
    uint32_t room = 1; while (room < vn * 2) room *= 2;
    uint32_t *table = malloc((size_t)room * 4);
    if (!table) return 0;
    memset(table, 0xff, (size_t)room * 4);
    for (uint32_t i = 0; i < vn; i++) {
        uint64_t key = 0;
        uint32_t at[3];
        for (int k = 0; k < 3; k++) { at[k] = (uint32_t)((v[i * 12 + (uint32_t)k] - b->low[k]) * scale); key = key * 73856093u + at[k]; }
        uint32_t slot = (uint32_t)(key * 0x9E3779B97F4A7C15ull >> 32) & (room - 1);
        for (;; slot = (slot + 1) & (room - 1)) {
            uint32_t j = table[slot];
            if (j == 0xffffffffu) { table[slot] = i; stand[i] = i; break; }
            bool same = true;
            for (int k = 0; k < 3; k++) same = same && (uint32_t)((v[j * 12 + (uint32_t)k] - b->low[k]) * scale) == at[k];
            if (same) { stand[i] = j; break; }
        }
    }
    free(table);
    uint32_t left = 0;
    for (uint32_t t = 0; t < tn; t++) {
        uint32_t x = stand[ix[t * 3]], y = stand[ix[t * 3 + 1]], z = stand[ix[t * 3 + 2]];
        if (x != y && y != z && x != z) kept[left++] = t;
    }
    return left;
}

bool tree_of_mesh(Tree *t, const float *v, uint32_t vn, const uint32_t *ix, uint32_t in, const uint32_t *looks, uint32_t most) {
    memset(t, 0, sizeof *t);
    uint32_t tn = in / 3, n = 0;
    uint32_t *stand = malloc((size_t)vn * 4), *kept = malloc((size_t)tn * 4 + 4);
    if (!stand || !kept) { free(stand); free(kept); return false; }
    Box all = EMPTY;
    for (uint32_t i = 0; i < vn; i++) { stand[i] = i; if (isfinite(v[i * 12]) && isfinite(v[i * 12 + 1]) && isfinite(v[i * 12 + 2])) grow(&all, v + i * 12, v + i * 12); }
    for (uint32_t i = 0; i < tn; i++) kept[i] = i;
    n = tn;
    for (uint32_t cells = 160; n > most && cells >= 16; cells = cells * 3 / 4) n = coarser(v, vn, ix, tn, &all, cells, stand, kept);
    uint32_t m = 0;
    float *boxes = malloc((size_t)n * 24 + 24);
    uint32_t *order = malloc((size_t)n * 4 + 4);
    TreeNode *nodes = malloc(((size_t)n + 1) * sizeof *nodes);
    if (!boxes || !order || !nodes) { free(boxes); free(order); free(nodes); free(stand); free(kept); return false; }
    for (uint32_t i = 0; i < n; i++) {
        if (looks[kept[i] * 2] == TREE_SKIP) continue;
        Box b = EMPTY; bool good = true;
        const bool cloud = looks[kept[i] * 2] & TREE_CLOUD;
        for (int k = 0; k < 3; k++) { const float *p = v + stand[ix[kept[i] * 3 + (uint32_t)k]] * 12; good = good && isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2]); if (!cloud) grow(&b, p, p); }
        if (!good) continue;
        if (cloud) {                                         /* around its middle, as far as the second corner is away */
            const float *p = v + ix[kept[i] * 3] * 12, *q = v + ix[kept[i] * 3 + 1] * 12;
            for (int k = 0; k < 3; k++) { b.low[k] = 2 * p[k] - q[k]; b.high[k] = q[k]; }
            t->clouds = true;
        }
        memcpy(boxes + m * 6, b.low, 12); memcpy(boxes + m * 6 + 3, b.high, 12);
        kept[m++] = kept[i];
    }
    if (t->clouds) { all = EMPTY; for (uint32_t i = 0; i < m; i++) grow(&all, boxes + i * 6, boxes + i * 6 + 3); }   /* not all of its corners are places */
    t->nodes_n = tree_build(boxes, m, 3, order, nodes);
    TreeNode *fit = realloc(nodes, t->nodes_n * sizeof *nodes);
    t->nodes = fit ? fit : nodes;
    t->triangles = malloc(((size_t)m + 1) * sizeof *t->triangles);
    t->triangles_n = m;
    memcpy(t->low, m ? all.low : (float[3]){ 0, 0, 0 }, 12); memcpy(t->high, m ? all.high : (float[3]){ 0, 0, 0 }, 12);
    if (t->triangles) for (uint32_t i = 0; i < m; i++) {
        uint32_t from = kept[order[i]];
        const float *a = v + stand[ix[from * 3]] * 12, *b = v + stand[ix[from * 3 + 1]] * 12, *c = v + stand[ix[from * 3 + 2]] * 12;
        TreeTriangle *o = &t->triangles[i];
        for (int k = 0; k < 3; k++) { o->a[k] = a[k]; o->u[k] = b[k] - a[k]; o->v[k] = c[k] - a[k]; }
        o->color = looks[from * 2]; o->glow = looks[from * 2 + 1]; o->unused = 0;
    }
    free(boxes); free(order); free(stand); free(kept);
    if (!t->triangles) { tree_free(t); return false; }
    return true;
}

void tree_free(Tree *t) { free(t->nodes); free(t->triangles); memset(t, 0, sizeof *t); }
