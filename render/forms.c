/* Coarser forms of usual models, for things that are small in a picture: a ball of 7,600 triangles that is 30 pixels wide looks the same with 400.
   They use the corners of the model itself, so they are only more indices behind its own. What makes them is asset/detail.c, which also says
   how far each piece is from the original at most.

   That takes some milliseconds for a model, so it is done beside the picture: `render_forms_begin` copies what it needs and comes back at once. A window
   draws the model whole until its forms are there, a single picture waits for them. */
#include <pthread.h>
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

/* One model whose forms are made, until somebody takes them. */
typedef struct Job {
    struct Job *next;
    uint32_t ticket;
    enum { WAITS, WORKS, DONE } state;
    float *v; uint32_t *ix, *parts; size_t vn, in, pn;
    uint32_t *table, *indices, count, forms;                 /* what came out */
} Job;
enum { HELPERS = 3 };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;     /* of all that follows */
static pthread_cond_t news = PTHREAD_COND_INITIALIZER;
static Job *jobs;                                            /* the oldest first */
static uint32_t last_ticket;
static int helpers;
void render_hurry(bool much);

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

/* Finds up to three forms, each with about a third of the triangles of the one before. The table has for every form how far it is off at most, as the
   bits of a float, then for every part the first index, counted from the first new one, and how many. */
static void work_out(Job *j) {
    const size_t pn = j->pn, each = 1 + pn;
    const uint64_t made = asset_detail_make(j->v, j->vn, j->ix, j->in, j->parts, pn);
    if (!made) return;
    Made m = { 0 };
    uint32_t **list[4] = { &m.vertices, &m.triangles, &m.clusters, &m.groups }, full = 0;
    bool ok = true;
    for (uint32_t k = 0; k < 4; k++) {
        m.size[k] = asset_detail_size(made, k);
        *list[k] = malloc((size_t)m.size[k] * 4 + 4);
        if (*list[k]) asset_detail_take(made, k, *list[k], (size_t)m.size[k]); else ok = false;
    }
    asset_detail_free(made);
    for (size_t p = 0; p < pn / 2; p++) full += j->parts[p * 2 + 1] / 3;
    uint8_t *used = malloc((size_t)(m.size[2] / CLUSTER) + 1);
    j->indices = malloc((size_t)full * 3 * 4 + 4);           /* a third, a ninth and so on together are less than half */
    ok = ok && used && j->indices && fits(&m, j->vn / 12, pn / 2);
    uint32_t before = full;
    for (uint32_t want = full / 3; ok && j->forms < FORMS && want >= 8; want = before / 3) {
        float low = 0, high = 1e-6f, worst;
        while (pick(&m, high, &worst, NULL) > want && high < 1e6f) { low = high; high *= 2; }
        for (int k = 0; k < 20; k++) { float middle = (low + high) / 2; if (pick(&m, middle, &worst, NULL) > want) low = middle; else high = middle; }
        const uint32_t n = pick(&m, high, &worst, used);
        if (n == 0 || n > want || j->count + n * 3 > full * 3) break;         /* it does not get any coarser */
        uint32_t *row = j->table + j->forms * each;
        memcpy(row, &worst, 4);
        for (uint32_t p = 0; p < pn / 2; p++) {
            row[1 + p * 2] = j->count;
            for (uint64_t c = 0; c < m.size[2] / CLUSTER; c++) {
                const uint32_t *a = m.clusters + c * CLUSTER;
                if (!used[c] || a[13] != p) continue;
                for (uint32_t t = a[11]; t < a[11] + a[12] % 65536; t++) for (int k = 0; k < 3; k++) j->indices[j->count++] = m.vertices[a[10] + (m.triangles[t] >> (k * 8) & 255)];
            }
            row[2 + p * 2] = j->count - row[1 + p * 2];
        }
        j->forms++;
        before = n;
    }
    for (int k = 0; k < 4; k++) free(*list[k]);
    free(used);
}

static void job_free(Job *j) { free(j->v); free(j->ix); free(j->parts); free(j->table); free(j->indices); free(j); }

static void *helping(void *unused) {
    (void)unused;
    render_hurry(false);
    pthread_mutex_lock(&lock);
    for (;;) {
        Job *j = jobs;
        while (j && j->state != WAITS) j = j->next;
        if (!j) break;
        j->state = WORKS;
        pthread_mutex_unlock(&lock);
        work_out(j);
        free(j->v); free(j->ix); j->v = NULL; j->ix = NULL;
        pthread_mutex_lock(&lock);
        j->state = DONE;
        pthread_cond_broadcast(&news);
    }
    helpers--;
    pthread_mutex_unlock(&lock);
    return NULL;
}

/* `parts`: first index and number of indices of each part. The answer is a ticket for `render_forms_ended`, or 0 when there will be no forms. */
uint32_t render_forms_begin(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn) {
    if (!vn || !in || pn < 2) return 0;
    Job *j = calloc(1, sizeof *j);
    if (!j) return 0;
    *j = (Job){ .v = malloc(vn * 4), .ix = malloc(in * 4), .parts = malloc(pn * 4), .table = calloc((1 + pn) * FORMS, 4), .vn = vn, .in = in, .pn = pn };
    if (!j->v || !j->ix || !j->parts || !j->table) { job_free(j); return 0; }
    memcpy(j->v, v, vn * 4); memcpy(j->ix, ix, in * 4); memcpy(j->parts, parts, pn * 4);
    pthread_mutex_lock(&lock);
    if (!++last_ticket) ++last_ticket;
    const uint32_t ticket = j->ticket = last_ticket;
    Job **end = &jobs;
    while (*end) end = &(*end)->next;
    *end = j;
    if (helpers < HELPERS) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&a, 8u << 20);
        if (pthread_create(&t, &a, helping, NULL) == 0) helpers++;
        pthread_attr_destroy(&a);
    }
    const bool alone = helpers == 0;                         /* no thread to be had: then it is done here */
    if (alone) helpers++;
    pthread_mutex_unlock(&lock);
    if (alone) helping(NULL);
    return ticket;
}

/* 1 when the forms of `ticket` are there, or never will be. `wait`: it does not answer before. `table`: as above, with room for three forms, `count`: how many
   new indices there are, and how many forms. Then `render_forms_take` gives the indices, once. */
uint32_t render_forms_ended(uint32_t ticket, uint32_t wait, uint32_t *table, size_t tn, uint32_t *count, size_t cn) {
    if (cn != 2) return 1;
    count[0] = count[1] = 0;
    pthread_mutex_lock(&lock);
    Job *j = jobs;
    while (j && j->ticket != ticket) j = j->next;
    while (j && wait && j->state != DONE) pthread_cond_wait(&news, &lock);
    const bool ended = !j || j->state == DONE;
    if (j && ended && tn == (1 + j->pn) * FORMS) { memcpy(table, j->table, tn * 4); count[0] = j->count; count[1] = j->forms; }
    pthread_mutex_unlock(&lock);
    return ended;
}

void render_forms_take(uint32_t ticket, uint32_t *out, size_t n) {
    pthread_mutex_lock(&lock);
    Job **at = &jobs;
    while (*at && (*at)->ticket != ticket) at = &(*at)->next;
    Job *j = *at;
    if (j && j->state == DONE) *at = j->next; else j = NULL;
    pthread_mutex_unlock(&lock);
    if (!j) return;
    if (n == j->count && n) memcpy(out, j->indices, n * 4);
    job_free(j);
}
