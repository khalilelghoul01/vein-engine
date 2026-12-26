/* Coarser forms of usual models, for things that are small in a picture: a ball of 7,600 triangles that is 30 pixels wide looks the same with 400.
   They use the corners of the model itself, so they are only more indices behind its own. What makes them is asset/detail.c, which also says
   how far each piece is from the original at most. */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

uint64_t asset_detail_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn);
uint64_t asset_detail_size(uint64_t made, uint32_t what);
void asset_detail_take(uint64_t made, uint32_t what, uint32_t *out, size_t n);
void asset_detail_free(uint64_t made);

enum { CLUSTER = 16, GROUP = 12, FORMS = 3 };                /* CLUSTER and GROUP as in asset/detail.blood */

typedef struct { uint32_t *vertices, *triangles, *clusters, *groups; uint64_t size[4]; } Made;
static uint32_t *made_indices;                               /* of the last model, until they are taken */
static uint32_t made_count;

static float number(uint32_t bits) { float f; memcpy(&f, &bits, 4); return f; }

/* The clusters that are drawn when an error of `most` is allowed: calls their triangles together, and says how far off the worst is. */
static uint32_t pick(const Made *m, float most, float *worst, uint8_t *used) {
    uint32_t n = 0;
    *worst = 0;
    if (used) memset(used, 0, m->size[2] / CLUSTER);
    for (uint64_t g = 0; g + GROUP <= m->size[3]; g += GROUP) {
        if (number(m->groups[g + 8]) <= most) continue;
        for (uint32_t k = 0; k < m->groups[g + 10]; k++) {
            const uint32_t c = m->groups[g + 9] + k, *at = m->clusters + (size_t)c * CLUSTER;
            const float e = number(at[8]);
            if (e > most) continue;
            if (e > *worst) *worst = e;
            n += at[12] % 65536;
            if (used) used[c] = 1;
        }
    }
    return n;
}

static bool fits(const Made *m, size_t vertices, size_t parts) {
    const uint64_t clusters = m->size[2] / CLUSTER;
    for (uint64_t k = 0; k < m->size[0]; k++) if (m->vertices[k] >= vertices) return false;
    for (uint64_t c = 0; c < clusters; c++) {
        const uint32_t *a = m->clusters + c * CLUSTER, own = a[12] / 65536;
        if ((uint64_t)a[11] + a[12] % 65536 > m->size[1] || (uint64_t)a[10] + own > m->size[0] || a[13] >= parts) return false;
        for (uint32_t t = a[11]; t < a[11] + a[12] % 65536; t++) for (int k = 0; k < 3; k++) if ((m->triangles[t] >> (k * 8) & 255) >= own) return false;
    }
    for (uint64_t g = 0; g + GROUP <= m->size[3]; g += GROUP) if ((uint64_t)m->groups[g + 9] + m->groups[g + 10] > clusters) return false;
    return true;
}

/* Finds up to three forms, each with about a third of the triangles of the one before. `parts`: first index and number of indices of each part.
   `table`, for every form: how far it is off at most, as the bits of a float, then for every part the first index, counted from the first new one,
   and how many. Answers how many forms there are; `render_forms_take` then gives the new indices. */
uint32_t render_forms_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, uint32_t *table, size_t tn, uint32_t *count, size_t cn) {
    const size_t each = 1 + pn;
    if (cn != 1) return 0;
    *count = 0;
    free(made_indices); made_indices = NULL; made_count = 0;
    if (tn != each * FORMS) return 0;
    const uint64_t made = asset_detail_make(v, vn, ix, in, parts, pn);
    if (!made) return 0;
    Made m = { 0 };
    uint32_t **list[4] = { &m.vertices, &m.triangles, &m.clusters, &m.groups }, forms = 0, full = 0;
    bool ok = true;
    for (uint32_t k = 0; k < 4; k++) {
        m.size[k] = asset_detail_size(made, k);
        *list[k] = malloc((size_t)m.size[k] * 4 + 4);
        if (*list[k]) asset_detail_take(made, k, *list[k], (size_t)m.size[k]); else ok = false;
    }
    asset_detail_free(made);
    for (size_t p = 0; p < pn / 2; p++) full += parts[p * 2 + 1] / 3;
    uint8_t *used = malloc((size_t)(m.size[2] / CLUSTER) + 1);
    made_indices = malloc((size_t)full * 3 * 4 + 4);         /* a third, a ninth and so on together are less than half */
    ok = ok && used && made_indices && fits(&m, vn / 12, pn / 2);
    uint32_t before = full;
    for (uint32_t want = full / 3; ok && forms < FORMS && want >= 8; want = before / 3) {
        float low = 0, high = 1e-6f, worst;
        while (pick(&m, high, &worst, NULL) > want && high < 1e6f) { low = high; high *= 2; }
        for (int k = 0; k < 20; k++) { float middle = (low + high) / 2; if (pick(&m, middle, &worst, NULL) > want) low = middle; else high = middle; }
        const uint32_t n = pick(&m, high, &worst, used);
        if (n == 0 || n > want || made_count + n * 3 > full * 3) break;       /* it does not get any coarser */
        uint32_t *row = table + forms * each;
        memcpy(row, &worst, 4);
        for (uint32_t p = 0; p < pn / 2; p++) {
            row[1 + p * 2] = made_count;
            for (uint64_t c = 0; c < m.size[2] / CLUSTER; c++) {
                const uint32_t *a = m.clusters + c * CLUSTER;
                if (!used[c] || a[13] != p) continue;
                for (uint32_t t = a[11]; t < a[11] + a[12] % 65536; t++) for (int k = 0; k < 3; k++) made_indices[made_count++] = m.vertices[a[10] + (m.triangles[t] >> (k * 8) & 255)];
            }
            row[2 + p * 2] = made_count - row[1 + p * 2];
        }
        forms++;
        before = n;
    }
    for (int k = 0; k < 4; k++) free(*list[k]);
    free(used);
    *count = made_count;
    return forms;
}

void render_forms_take(uint32_t *out, size_t n) {
    if (n == made_count && n) memcpy(out, made_indices, n * 4);
    free(made_indices); made_indices = NULL; made_count = 0;
}
