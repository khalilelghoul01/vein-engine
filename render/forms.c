/* Usual models in clusters, as heavy ones are: then a picture has only as many triangles of each as are worth it from where it is seen, and none of what stands
   behind something else, see detail.c. What cuts them is asset/detail.c, which also says how far each piece is from the original at most.

   That takes some milliseconds for a model, and a tenth of a second for the ground of a land, so it is done beside the picture: `render_forms_begin` copies what
   it needs and comes back at once. A window draws the model whole until its clusters are there, a single picture waits for them. */
#include "detail.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

uint64_t asset_detail_make(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn);
uint64_t asset_detail_size(uint64_t made, uint32_t what);
void asset_detail_take(uint64_t made, uint32_t what, uint32_t *out, size_t n);
void asset_detail_free(uint64_t made);

enum { CLUSTER = 16, GROUP = 12, STRIDE = 12 };              /* CLUSTER and GROUP as in asset/detail.blood */
enum { VERTICES, TRIANGLES, CLUSTERS, GROUPS, LISTS };

/* One model that is cut, until somebody takes what came out. */
typedef struct Job {
    struct Job *next;
    uint32_t ticket;
    enum { WAITS, WORKS, DONE } state;
    float *v; uint32_t *ix, *parts; size_t vn, in, pn;
    bool plain;                                              /* it wears no picture */
    uint32_t *lists[LISTS]; size_t size[LISTS];              /* what came out, all empty when it cannot be cut */
    void *packed;                                            /* its corners as the graphics card has them */
    void (*run)(void *), (*end)(void *); void *of;           /* something else to do, see `render_aside` */
} Job;
enum { HELPERS = 3 };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;     /* of all that follows */
static pthread_cond_t news = PTHREAD_COND_INITIALIZER;
static Job *jobs;                                            /* the oldest first */
static uint32_t last_ticket;
static int helpers;
void render_hurry(bool much);

static bool fits(const Job *j) {
    const size_t clusters = j->size[CLUSTERS] / CLUSTER, vertices = j->vn / STRIDE, parts = j->pn / 2;
    if (!clusters) return false;
    for (size_t k = 0; k < j->size[VERTICES]; k++) if (j->lists[VERTICES][k] >= vertices) return false;
    for (size_t c = 0; c < clusters; c++) {
        const uint32_t *a = j->lists[CLUSTERS] + c * CLUSTER, own = a[12] / 65536;
        if ((uint64_t)a[11] + a[12] % 65536 > j->size[TRIANGLES] || (uint64_t)a[10] + own > j->size[VERTICES] || a[13] >= parts) return false;
        for (uint32_t t = a[11]; t < a[11] + a[12] % 65536; t++) for (int k = 0; k < 3; k++) if ((j->lists[TRIANGLES][t] >> (k * 8) & 255) >= own) return false;
    }
    for (size_t g = 0; g + GROUP <= j->size[GROUPS]; g += GROUP) if ((uint64_t)j->lists[GROUPS][g + 9] + j->lists[GROUPS][g + 10] > clusters) return false;
    return true;
}

static void work_out(Job *j) {
    if (j->run) { j->run(j->of); return; }
    /* How far a picture slides over the surface counts as an error too, so without pictures there must be nothing that could slide. */
    float *v = j->v;
    if (j->plain && (v = malloc(j->vn * 4))) {
        memcpy(v, j->v, j->vn * 4);
        for (size_t k = 0; k + STRIDE <= j->vn; k += STRIDE) v[k + 6] = v[k + 7] = 0;
    }
    const uint64_t made = v ? asset_detail_make(v, j->vn, j->ix, j->in, j->parts, j->pn) : 0;
    if (v != j->v) free(v);
    if (!made) return;
    bool ok = true;
    for (uint32_t k = 0; k < LISTS; k++) {
        j->size[k] = (size_t)asset_detail_size(made, k);
        j->lists[k] = malloc(j->size[k] * 4 + 4);
        if (j->lists[k]) asset_detail_take(made, k, j->lists[k], j->size[k]); else ok = false;
    }
    asset_detail_free(made);
    if (ok && fits(j) && (j->packed = malloc(j->size[VERTICES] * DETAIL_CORNER))) { detail_pack(j->v, j->lists[VERTICES], j->size[VERTICES], j->packed); return; }
    for (uint32_t k = 0; k < LISTS; k++) { free(j->lists[k]); j->lists[k] = NULL; j->size[k] = 0; }
}

static void job_free(Job *j) { if (j->end) j->end(j->of); free(j->v); free(j->ix); free(j->parts); free(j->packed); for (int k = 0; k < LISTS; k++) free(j->lists[k]); free(j); }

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
        free(j->v); free(j->ix); j->v = NULL; j->ix = NULL;           /* `packed` has what is needed of them */
        pthread_mutex_lock(&lock);
        j->state = DONE;
        pthread_cond_broadcast(&news);
    }
    helpers--;
    pthread_mutex_unlock(&lock);
    return NULL;
}

/* Puts it behind the others, and answers with its ticket. */
static uint32_t ask(Job *j) {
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

/* Lets a helper call `run(of)`. The answer is a ticket for `render_forms_ended`, `render_aside_done` and `render_forms_drop`, which ends it with `end(of)`. */
uint32_t render_aside(void (*run)(void *), void (*end)(void *), void *of) {
    Job *j = calloc(1, sizeof *j);
    if (!j) { end(of); return 0; }
    j->run = run; j->end = end; j->of = of;
    return ask(j);
}

/* `parts`: first index and number of indices of each part. `plain`: 1 when it wears no picture. The answer is a ticket for `render_forms_ended`, or 0 when it stays whole. */
uint32_t render_forms_begin(const float *v, size_t vn, const uint32_t *ix, size_t in, const uint32_t *parts, size_t pn, uint32_t plain) {
    if (!vn || !in || pn < 2) return 0;
    Job *j = calloc(1, sizeof *j);
    if (!j) return 0;
    *j = (Job){ .v = malloc(vn * 4), .ix = malloc(in * 4), .parts = malloc(pn * 4), .vn = vn, .in = in, .pn = pn, .plain = plain != 0 };
    if (!j->v || !j->ix || !j->parts) { job_free(j); return 0; }
    memcpy(j->v, v, vn * 4); memcpy(j->ix, ix, in * 4); memcpy(j->parts, parts, pn * 4);
    return ask(j);
}

static Job *job_of(uint32_t ticket) { Job *j = jobs; while (j && j->ticket != ticket) j = j->next; return j; }

/* 1 when the clusters of `ticket` are there, or never will be. `wait`: it does not answer before. `count`: how many corners, triangles, and numbers of clusters
   and of groups there are. Then `render_forms_list` and `render_detail_from` may be asked, and `render_forms_drop` ends it. */
uint32_t render_forms_ended(uint32_t ticket, uint32_t wait, uint32_t *count, size_t cn) {
    if (cn != LISTS) return 1;
    pthread_mutex_lock(&lock);
    Job *j = job_of(ticket);
    while (j && wait && j->state != DONE) pthread_cond_wait(&news, &lock);
    const bool ended = !j || j->state == DONE;
    for (int k = 0; k < LISTS; k++) count[k] = j && ended ? (uint32_t)j->size[k] : 0;
    pthread_mutex_unlock(&lock);
    return ended;
}

/* Nobody else touches a job that is done. */
static Job *job_done(uint32_t ticket) {
    pthread_mutex_lock(&lock);
    Job *j = job_of(ticket);
    if (j && j->state != DONE) j = NULL;
    pthread_mutex_unlock(&lock);
    return j;
}

void *render_aside_done(uint32_t ticket) { const Job *j = job_done(ticket); return j ? j->of : NULL; }

/* `what`: 2 for the clusters, 3 for the groups. */
void render_forms_list(uint32_t ticket, uint32_t what, uint32_t *out, size_t n) {
    const Job *j = job_done(ticket);
    if (j && what < LISTS && n && n == j->size[what]) memcpy(out, j->lists[what], n * 4);
}

/* As `render_detail_put`, with what came out. */
uint32_t render_detail_from(uint64_t gpu, uint32_t ticket, const uint32_t *two_sided, size_t sn, uint32_t *first_group, size_t fn) {
    const Job *j = job_done(ticket);
    if (!j || !j->packed || fn != 1) return 0;
    return detail_send(gpu, &(DetailLists){ j->packed, j->lists[TRIANGLES], j->lists[CLUSTERS], j->lists[GROUPS], two_sided, j->size[VERTICES], j->size[TRIANGLES], j->size[CLUSTERS], j->size[GROUPS], sn }, first_group);
}

void render_forms_drop(uint32_t ticket) {
    pthread_mutex_lock(&lock);
    Job **at = &jobs;
    while (*at && (*at)->ticket != ticket) at = &(*at)->next;
    Job *j = *at;
    if (j && j->state == DONE) *at = j->next; else j = NULL;
    pthread_mutex_unlock(&lock);
    if (j) job_free(j);
}
