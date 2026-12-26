/* The graphics card's own times: for whole pictures, and with RENDER_TIMES for each part of them. Only in this measuring program: it listens to every job that is sent off. */
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <SDL3/SDL.h>
#include <os/lock.h>
#include <stdlib.h>
#include <string.h>

enum { MOST = 40000, NAMES = 64 };
static struct { double from, to; uint32_t picture; } jobs[MOST];
static uint32_t jobs_n, picture;
static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static void (*sent)(id, SEL);
static NSMutableArray<id<MTLCommandBuffer>> *open_jobs;
static struct { char name[40]; float took[2048]; uint32_t n; } parts[NAMES];

static void listen_and_send(id self, SEL name) {
    const uint32_t of = picture;
    [(id<MTLCommandBuffer>)self addCompletedHandler:^(id<MTLCommandBuffer> b) {
        os_unfair_lock_lock(&lock);
        if (jobs_n < MOST) { jobs[jobs_n].from = b.GPUStartTime; jobs[jobs_n].to = b.GPUEndTime; jobs[jobs_n++].picture = of; }
        os_unfair_lock_unlock(&lock);
    }];
    if (open_jobs) [open_jobs addObject:self];
    sent(self, name);
}
/* gpu.c says after each part what it was, once the card is done with it. */
static void SDLCALL said(void *user, int category, SDL_LogPriority p, const char *what) {
    (void)user; (void)category; (void)p;
    double took = 0;
    for (id<MTLCommandBuffer> b in open_jobs) { [b waitUntilCompleted]; took += b.GPUEndTime - b.GPUStartTime; }
    [open_jobs removeAllObjects];
    char name[40] = { 0 };
    size_t n = strcspn(what, "0123456789");
    if (n >= sizeof name || !strstr(what, " ms")) { fprintf(stderr, "%s\n", what); return; }
    memcpy(name, what, n);
    while (n && name[n - 1] == ' ') name[--n] = 0;
    for (int k = 0; k < NAMES; k++) {
        if (!parts[k].n) strcpy(parts[k].name, name);
        if (strcmp(parts[k].name, name)) continue;
        if (parts[k].n < 2048) parts[k].took[parts[k].n++] = (float)(took * 1e3);
        return;
    }
}

void film_clock_listen(void) {
    id<MTLDevice> d = MTLCreateSystemDefaultDevice();
    Class c = object_getClass([[d newCommandQueue] commandBuffer]);
    Method m = class_getInstanceMethod(c, @selector(commit));
    sent = (void (*)(id, SEL))method_getImplementation(m);
    class_replaceMethod(c, @selector(commit), (IMP)listen_and_send, method_getTypeEncoding(m));
    if (getenv("RENDER_TIMES")) { open_jobs = [NSMutableArray array]; SDL_SetLogOutputFunction(said, NULL); }
}
void film_clock_picture(uint32_t k) { picture = k; }

static int up(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static int upf(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }
/* Pictures from `first` on. out: how many, and in microseconds the fastest tenth, the middle and the slowest twentieth that the card worked on one. */
void film_clock_read(uint32_t first, float *out, size_t n) {
    static double of[MOST], some[MOST], until[MOST];
    uint32_t count = 0;
    if (n < 4) return;
    os_unfair_lock_lock(&lock);
    memset(of, 0, sizeof of); memset(until, 0, sizeof until);
    qsort(jobs, jobs_n, sizeof *jobs, up);
    for (uint32_t k = 0; k < jobs_n; k++) {
        const uint32_t p = jobs[k].picture;
        if (p >= MOST) continue;
        const double from = jobs[k].from > until[p] ? jobs[k].from : until[p];
        if (jobs[k].to > from) { of[p] += jobs[k].to - from; until[p] = jobs[k].to; }
    }
    for (uint32_t k = first; k < MOST; k++) if (of[k] > 0) some[count++] = of[k];
    jobs_n = 0;
    os_unfair_lock_unlock(&lock);
    qsort(some, count, sizeof *some, up);
    out[0] = (float)count;
    out[1] = count ? (float)(some[count / 10] * 1e6) : 0; out[2] = count ? (float)(some[count / 2] * 1e6) : 0; out[3] = count ? (float)(some[count * 19 / 20] * 1e6) : 0;
}
/* Every `every`th picture did a part six times. out: microseconds that the part costs once, by the fastest tenth, the fastest third and the middle of both kinds of
   pictures, and the middle of a usual picture. Waiting for others is in both kinds and falls out. */
void film_clock_split(uint32_t first, uint32_t every, float *out, size_t n) {
    static double of[MOST], until[MOST], kind[2][MOST];
    uint32_t count[2] = { 0 };
    if (n < 4) return;
    os_unfair_lock_lock(&lock);
    memset(of, 0, sizeof of); memset(until, 0, sizeof until);
    qsort(jobs, jobs_n, sizeof *jobs, up);
    for (uint32_t k = 0; k < jobs_n; k++) {
        const uint32_t p = jobs[k].picture;
        if (p >= MOST) continue;
        const double from = jobs[k].from > until[p] ? jobs[k].from : until[p];
        if (jobs[k].to > from) { of[p] += jobs[k].to - from; until[p] = jobs[k].to; }
    }
    jobs_n = 0;
    os_unfair_lock_unlock(&lock);
    for (uint32_t k = first; k < MOST; k++) if (of[k] > 0) { const int x = k % every == every - 1; kind[x][count[x]++] = of[k]; }
    if (!count[0] || !count[1]) return;
    for (int x = 0; x < 2; x++) qsort(kind[x], count[x], sizeof(double), up);
    out[0] = (float)((kind[1][count[1] / 10] - kind[0][count[0] / 10]) / 5 * 1e6); out[1] = (float)((kind[1][count[1] / 3] - kind[0][count[0] / 3]) / 5 * 1e6);
    out[2] = (float)((kind[1][count[1] / 2] - kind[0][count[0] / 2]) / 5 * 1e6); out[3] = (float)(kind[0][count[0] / 2] * 1e6);
}
/* With RENDER_TIMES: a line for each part, in the order they come. */
void film_clock_parts(void) {
    float sum = 0;
    for (int k = 0; k < NAMES && parts[k].n; k++) {
        const uint32_t n = parts[k].n;
        qsort(parts[k].took, n, sizeof(float), upf);
        printf("  %-28s fast %.3f  middle %.3f ms  (%u)\n", parts[k].name, (double)parts[k].took[n / 10], (double)parts[k].took[n / 2], n);
        sum += parts[k].took[n / 10];
        parts[k].n = 0;
    }
    if (sum > 0) printf("  all together, fast %.3f ms\n", (double)sum);
    fflush(stdout);
}
