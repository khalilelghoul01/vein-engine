/* What every part of a picture costs, for `engine speed` and the numbers in the editor. Off, it costs nothing. On, the graphics card notes the time at both ends of every pass, and what
   it was told to draw is counted. gpu.c says after each part what it was, see `part`. Passes that ran at the same time share that time, so that all together are the whole picture. */
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <mach/mach.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "clock.h"

enum { PARTS = 96, PASSES = 256, JOBS = 6, TOLD = 2048, ARGS = 20 };
typedef struct { char name[36]; double card, own; uint64_t draws, triangles; } Part;
/* `of`: the part, or -1 as long as nobody said. `at`: its first sample, `n`: 2, or 4 where corners and pixels are apart. `idle`: it computes, and so far there is nothing to do in it.
   The card writes no time for such a pass that means anything: its beginning may be long before, and then milliseconds are counted that nobody needed. */
typedef struct { int of; uint32_t at, n; bool idle, computes; uint64_t draws, triangles; } Pass;
/* RENDER_DRAWS says what every kind of thing takes, in triangles: gpu.c names what it draws next, see clock_draws. */
typedef struct { uint32_t pass, kind, mesh, told; uint64_t triangles; } Drawn;
typedef struct {
    atomic_int busy;                                         /* 1: something is still added to it, 2: the card has it */
    void *of;                                                /* the command buffer, only to know it again */
    pthread_t by; uint64_t since;
    id<MTLCounterSampleBuffer> times;
    id<MTLBuffer> args;                                      /* what the card wrote for itself to draw, copied to where we can read it */
    __unsafe_unretained id<MTLBuffer> from[TOLD]; uint32_t at[TOLD], pass[TOLD], told_n;
    Pass passes[PASSES]; uint32_t passes_n, times_n;
    Drawn drawn[TOLD]; uint32_t drawn_n;
    bool picture;
} Job;

static Job jobs[JOBS];
static _Thread_local Job *now;                               /* what the newest pass belongs to */
static _Thread_local id<MTLRenderCommandEncoder> drawing;
static _Thread_local id<MTLComputeCommandEncoder> computing;
static _Thread_local uint32_t next_kind, next_mesh;
static Part parts[PARTS];
static uint32_t pictures, parts_n;
static uint64_t since;
static bool begun;
static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
bool clock_on, clock_draws;
void clock_draw(uint32_t kind, uint32_t mesh) { next_kind = kind; next_mesh = mesh; }
static void drawn(Job *j, uint32_t told, uint64_t triangles) {
    if (clock_draws && j->drawn_n < TOLD) j->drawn[j->drawn_n++] = (Drawn){ j->passes_n - 1, next_kind, next_mesh, told, triangles };
}

static uint64_t ticks(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

/* With the lock held. */
static int part_named(const char *name) {
    for (uint32_t k = 0; k < parts_n; k++) if (!strncmp(parts[k].name, name, sizeof parts[k].name - 1)) return (int)k;
    if (parts_n == PARTS) return 0;
    memset(&parts[parts_n], 0, sizeof *parts);
    strlcpy(parts[parts_n].name, name, sizeof parts[parts_n].name);
    return (int)parts_n++;
}

/* ---- once the card is done ---- */

typedef struct { uint64_t at; int of; int by; } Edge;
static int earlier(const void *a, const void *b) { const Edge *x = a, *y = b; return x->at < y->at ? -1 : x->at > y->at ? 1 : x->by - y->by; }

static void done(Job *j) { @autoreleasepool {
    static Edge edges[PASSES * 4];                           /* handlers of one queue come one after the other, and the lock is held */
    double took[PASSES] = { 0 };
    os_unfair_lock_lock(&lock);
    const uint32_t *args = j->told_n ? j->args.contents : NULL;
    for (uint32_t k = 0; k < j->told_n; k++) {
        Pass *p = &j->passes[j->pass[k]];
        const uint32_t *a = (const uint32_t *)((const char *)args + (size_t)k * ARGS);
        if (p->computes) { if (a[0] && a[1] && a[2]) p->idle = false; continue; }
        p->triangles += (uint64_t)a[0] / 3 * a[1];
        p->draws += a[0] && a[1];
    }
    NSData *all = j->times_n ? [j->times resolveCounterRange:NSMakeRange(0, j->times_n)] : nil;
    const MTLCounterResultTimestamp *t = all.bytes;
    uint32_t n = 0;
    for (uint32_t k = 0; t && k < j->passes_n; k++) for (uint32_t s = j->passes[k].idle ? 4 : 0; s < j->passes[k].n; s += 2) {
        const uint64_t from = t[j->passes[k].at + s].timestamp, to = t[j->passes[k].at + s + 1].timestamp;
        if (!from || from == MTLCounterErrorValue || to == MTLCounterErrorValue || to <= from) continue;
        edges[n++] = (Edge){ from, (int)k, 1 }; edges[n++] = (Edge){ to, (int)k, -1 };
    }
    qsort(edges, n, sizeof *edges, earlier);
    int on[PASSES] = { 0 }, active = 0;
    for (uint32_t k = 0; k < n; k++) {
        if (k && active) {
            const double each = (double)(edges[k].at - edges[k - 1].at) / active;
            if (each > 0) for (uint32_t p = 0; p < j->passes_n; p++) if (on[p]) took[p] += each * on[p];
        }
        on[edges[k].of] += edges[k].by; active += edges[k].by;
    }
    for (uint32_t k = 0; k < j->drawn_n; k++) {
        const Drawn *d = &j->drawn[k];
        const uint32_t *a = d->told ? (const uint32_t *)((const char *)args + (size_t)(d->told - 1) * ARGS) : NULL;
        const uint64_t n = a ? (uint64_t)a[0] / 3 * a[1] : d->triangles;
        const int of = j->passes[d->pass].of;
        if (n) fprintf(stderr, "draw\t%u\t%s\t%u\t%u\t%llu\n", pictures, of >= 0 ? parts[of].name : "window", d->kind, d->mesh, n);
    }
    for (uint32_t k = 0; k < j->passes_n; k++) {
        Part *p = &parts[j->passes[k].of >= 0 ? j->passes[k].of : part_named("window")];
        p->card += took[k]; p->draws += j->passes[k].draws; p->triangles += j->passes[k].triangles;
    }
    pictures += j->picture;
    os_unfair_lock_unlock(&lock);
    j->of = NULL;
    atomic_store(&j->busy, 0);
} }

/* ---- listening to what is sent to the card ---- */

/* Several are written at the same time: what is uploaded has one of its own. */
static Job *job_known(void *c) {
    for (int k = 0; k < JOBS; k++) if (atomic_load(&jobs[k].busy) == 1 && jobs[k].of == c) return &jobs[k];
    return NULL;
}
static Job *job_of(id<MTLCommandBuffer> c) {
    Job *known = job_known((__bridge void *)c);
    if (known) return now = known;
    const uint64_t t = ticks();
    for (int k = 0; k < JOBS; k++) {
        Job *j = &jobs[k];
        int no = 0;
        /* One that was thrown away and never sent is free again after a while. */
        if (atomic_load(&j->busy) == 1 && pthread_equal(j->by, pthread_self()) && t - j->since > 2000000000ull) atomic_store(&j->busy, 0);
        if (!atomic_compare_exchange_strong(&j->busy, &no, 3)) continue;
        if (!j->times) {
            MTLCounterSampleBufferDescriptor *d = [MTLCounterSampleBufferDescriptor new];
            for (id<MTLCounterSet> set in c.device.counterSets) if ([set.name isEqualToString:MTLCommonCounterSetTimestamp]) d.counterSet = set;
            d.storageMode = MTLStorageModeShared; d.sampleCount = PASSES * 4;
            if (d.counterSet) j->times = [c.device newCounterSampleBufferWithDescriptor:d error:NULL];
            j->args = [c.device newBufferWithLength:TOLD * ARGS options:MTLResourceStorageModeShared];
            [d release];
            if (!j->times || !j->args) { j->times = nil; atomic_store(&j->busy, 0); return now = NULL; }
        }
        j->of = (__bridge void *)c; j->told_n = j->passes_n = j->times_n = j->drawn_n = 0; j->picture = false; j->by = pthread_self(); j->since = t;
        atomic_store(&j->busy, 1);
        return now = j;
    }
    return now = NULL;                                       /* too many on their way: this one is not measured */
}
static Pass *pass_new(id<MTLCommandBuffer> c, uint32_t n) {
    Job *j = clock_on ? job_of(c) : NULL;
    if (!j || j->passes_n == PASSES) return NULL;
    Pass *p = &j->passes[j->passes_n++];
    *p = (Pass){ .of = -1, .at = j->times_n, .n = n };
    j->times_n += n;
    return p;
}

static id (*render_was)(id, SEL, MTLRenderPassDescriptor *), (*compute_was)(id, SEL), (*compute_typed)(id, SEL, MTLDispatchType), (*copy_was)(id, SEL);
static void (*commit_was)(id, SEL);
static void (*draw_was)(id, SEL, MTLPrimitiveType, NSUInteger, NSUInteger, NSUInteger, NSUInteger);
static void (*index_was)(id, SEL, MTLPrimitiveType, NSUInteger, MTLIndexType, id, NSUInteger, NSUInteger, NSInteger, NSUInteger);
static void (*draw_told)(id, SEL, MTLPrimitiveType, id, NSUInteger);
static void (*index_told)(id, SEL, MTLPrimitiveType, MTLIndexType, id, NSUInteger, id, NSUInteger);

static void (*work_was)(id, SEL, MTLSize, MTLSize), (*work_told)(id, SEL, id, NSUInteger, MTLSize);

static void counted(id encoder, MTLPrimitiveType form, uint64_t corners, uint64_t times) {
    if (!now || drawing != encoder || !now->passes_n) return;
    Pass *p = &now->passes[now->passes_n - 1];
    p->draws++;
    if (form == MTLPrimitiveTypeTriangle) drawn(now, 0, corners / 3 * times);
    if (form == MTLPrimitiveTypeTriangle) p->triangles += corners / 3 * times; else if (form == MTLPrimitiveTypeTriangleStrip && corners > 2) p->triangles += (corners - 2) * times;
}
static void counted_later(id encoder, MTLPrimitiveType form, id<MTLBuffer> from, NSUInteger at) {
    if (!now || drawing != encoder || !now->passes_n || now->told_n == TOLD || form != MTLPrimitiveTypeTriangle) return;
    const uint32_t k = now->told_n++;
    now->from[k] = from; now->at[k] = (uint32_t)at; now->pass[k] = now->passes_n - 1;
    drawn(now, k + 1, 0);
}
static void draw_is(id s, SEL n, MTLPrimitiveType f, NSUInteger from, NSUInteger many, NSUInteger times, NSUInteger first) { counted(s, f, many, times); draw_was(s, n, f, from, many, times, first); }
static void index_is(id s, SEL n, MTLPrimitiveType f, NSUInteger many, MTLIndexType t, id b, NSUInteger at, NSUInteger times, NSInteger base, NSUInteger first) {
    counted(s, f, many, times); index_was(s, n, f, many, t, b, at, times, base, first);
}
static void draw_told_is(id s, SEL n, MTLPrimitiveType f, id b, NSUInteger at) { counted_later(s, f, b, at); draw_told(s, n, f, b, at); }
static void index_told_is(id s, SEL n, MTLPrimitiveType f, MTLIndexType t, id i, NSUInteger iat, id b, NSUInteger at) { counted_later(s, f, b, at); index_told(s, n, f, t, i, iat, b, at); }

/* `from`: where the card writes how much there is to do, or nil when that is known. */
static void worked(id encoder, id<MTLBuffer> from, NSUInteger at) {
    if (!now || computing != encoder || !now->passes_n) return;
    if (!from || now->told_n == TOLD) { now->passes[now->passes_n - 1].idle = false; return; }
    const uint32_t k = now->told_n++;
    now->from[k] = from; now->at[k] = (uint32_t)at; now->pass[k] = now->passes_n - 1;
}
static void work_is(id s, SEL n, MTLSize groups, MTLSize each) { if (groups.width && groups.height && groups.depth) worked(s, nil, 0); work_was(s, n, groups, each); }
static void work_told_is(id s, SEL n, id b, NSUInteger at, MTLSize each) { worked(s, b, at); work_told(s, n, b, at, each); }

static IMP listen(Class c, SEL name, IMP to) { Method m = class_getInstanceMethod(c, name); return m ? method_setImplementation(m, to) : NULL; }

static id render_is(id s, SEL name, MTLRenderPassDescriptor *d) {
    Pass *p = pass_new(s, 4);
    if (p) {
        MTLRenderPassSampleBufferAttachmentDescriptor *a = d.sampleBufferAttachments[0];
        a.sampleBuffer = now->times;
        a.startOfVertexSampleIndex = p->at; a.endOfVertexSampleIndex = p->at + 1; a.startOfFragmentSampleIndex = p->at + 2; a.endOfFragmentSampleIndex = p->at + 3;
    }
    id<MTLRenderCommandEncoder> e = render_was(s, name, d);
    drawing = p ? e : nil;
    static dispatch_once_t once;
    if (e) dispatch_once(&once, ^{
        Class c = object_getClass(e);
        draw_was = (void *)listen(c, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:), (IMP)draw_is);
        index_was = (void *)listen(c, @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:), (IMP)index_is);
        draw_told = (void *)listen(c, @selector(drawPrimitives:indirectBuffer:indirectBufferOffset:), (IMP)draw_told_is);
        index_told = (void *)listen(c, @selector(drawIndexedPrimitives:indexType:indexBuffer:indexBufferOffset:indirectBuffer:indirectBufferOffset:), (IMP)index_told_is);
    });
    return e;
}
static id compute_with(id s, MTLDispatchType type) {
    Pass *p = pass_new(s, 2);
    if (!p) return nil;
    MTLComputePassDescriptor *d = [MTLComputePassDescriptor computePassDescriptor];
    d.dispatchType = type;
    d.sampleBufferAttachments[0].sampleBuffer = now->times;
    d.sampleBufferAttachments[0].startOfEncoderSampleIndex = p->at; d.sampleBufferAttachments[0].endOfEncoderSampleIndex = p->at + 1;
    p->computes = p->idle = true;
    id<MTLComputeCommandEncoder> e = computing = [(id<MTLCommandBuffer>)s computeCommandEncoderWithDescriptor:d];
    static dispatch_once_t once;
    if (e) dispatch_once(&once, ^{
        Class c = object_getClass(e);
        work_was = (void *)listen(c, @selector(dispatchThreadgroups:threadsPerThreadgroup:), (IMP)work_is);
        work_told = (void *)listen(c, @selector(dispatchThreadgroupsWithIndirectBuffer:indirectBufferOffset:threadsPerThreadgroup:), (IMP)work_told_is);
    });
    return e;
}
static id compute_is(id s, SEL name) { return compute_with(s, MTLDispatchTypeSerial) ?: compute_was(s, name); }
static id compute_typed_is(id s, SEL name, MTLDispatchType t) { return compute_with(s, t) ?: compute_typed(s, name, t); }
static id copy_is(id s, SEL name) {
    Pass *p = pass_new(s, 2);
    if (!p) return copy_was(s, name);
    MTLBlitPassDescriptor *d = [MTLBlitPassDescriptor blitPassDescriptor];
    d.sampleBufferAttachments[0].sampleBuffer = now->times;
    d.sampleBufferAttachments[0].startOfEncoderSampleIndex = p->at; d.sampleBufferAttachments[0].endOfEncoderSampleIndex = p->at + 1;
    return [(id<MTLCommandBuffer>)s blitCommandEncoderWithDescriptor:d];
}
static void commit_is(id s, SEL name) {
    Job *j = job_known((__bridge void *)s);
    if (j) {
        if (now == j) { now = NULL; drawing = nil; computing = nil; }
        if (j->told_n) {
            const uint64_t t = ticks();
            id<MTLBlitCommandEncoder> b = copy_was(s, @selector(blitCommandEncoder));
            for (uint32_t k = 0; k < j->told_n; k++) [b copyFromBuffer:j->from[k] sourceOffset:j->at[k] toBuffer:j->args destinationOffset:(NSUInteger)k * ARGS size:j->passes[j->pass[k]].computes ? 12 : 16];
            [b endEncoding];
            since += ticks() - t;                            /* the measuring itself does not count */
        }
        atomic_store(&j->busy, 2);
        [(id<MTLCommandBuffer>)s addCompletedHandler:^(id<MTLCommandBuffer> b) { (void)b; done(j); }];
    }
    commit_was(s, name);
}

/* ---- for gpu.c and for the engine ---- */

void clock_begin(void) { since = ticks(); begun = true; }
/* The job that ends a picture: that is how pictures are counted. */
void clock_ends(void) { if (now) now->picture = true; }
void clock_part(const char *name) {
    const uint64_t t = ticks();
    os_unfair_lock_lock(&lock);
    const int of = part_named(name);
    if (begun) parts[of].own += (double)(t - since);
    for (int j = 0; j < JOBS; j++) {
        Job *q = &jobs[j];
        if (atomic_load(&q->busy) != 1 || !pthread_equal(q->by, pthread_self())) continue;
        for (uint32_t k = q->passes_n; k-- > 0 && q->passes[k].of < 0;) q->passes[k].of = of;
    }
    os_unfair_lock_unlock(&lock);
    since = t;
}

/* Turns it on or off. 0 when this graphics card cannot tell. */
uint32_t render_clock(uint32_t on) { @autoreleasepool {
    static dispatch_once_t once;
    static bool can;
    if (on) dispatch_once(&once, ^{
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        can = [d supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary];
        if (!can) return;
        Class c = object_getClass([[d newCommandQueue] commandBuffer]);
        render_was = (void *)listen(c, @selector(renderCommandEncoderWithDescriptor:), (IMP)render_is);
        compute_was = (void *)listen(c, @selector(computeCommandEncoder), (IMP)compute_is);
        compute_typed = (void *)listen(c, @selector(computeCommandEncoderWithDispatchType:), (IMP)compute_typed_is);
        copy_was = (void *)listen(c, @selector(blitCommandEncoder), (IMP)copy_is);
        commit_was = (void *)listen(c, @selector(commit), (IMP)commit_is);
    });
    begun = false;
    return clock_on = on && can;
} }

/* For what the processor does outside of gpu.c: all since the last mark was `name`. Without a name it only begins to count here. */
void render_clock_mark(const uint8_t *name, size_t n) {
    char text[36] = { 0 };
    if (!clock_on) return;
    memcpy(text, name, n < sizeof text ? n : sizeof text - 1);
    const uint64_t t = ticks();
    os_unfair_lock_lock(&lock);
    if (begun && n) parts[part_named(text)].own += (double)(t - since);
    os_unfair_lock_unlock(&lock);
    since = t; begun = true;
}

/* What was counted since the last time, for one picture: a line for each part with its name, the card's and the processor's microseconds, draws and triangles. Before them a line
   with how many pictures that were, and the memory of the program and of the graphics card in bytes. Returns how many letters there are; those that do not fit are left out.
   Nothing is taken away as long as `enough` pictures are not there. */
uint32_t render_clock_told(uint32_t enough, uint8_t *out, size_t outn) { @autoreleasepool {
    static id<MTLDevice> d;
    if (!d) d = MTLCreateSystemDefaultDevice();
    task_vm_info_data_t info = { 0 };
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n);
    os_unfair_lock_lock(&lock);
    if (pictures < (enough ? enough : 1)) { os_unfair_lock_unlock(&lock); return 0; }
    size_t at = 0;
    char line[128];
    for (int k = -1; k < (int)parts_n; k++) {
        const double by = 1.0 / pictures;
        const Part *p = k < 0 ? NULL : &parts[k];
        const int long_ = k < 0 ? snprintf(line, sizeof line, "pictures\t%u\t%llu\t%llu\n", pictures, (unsigned long long)info.phys_footprint, (unsigned long long)d.currentAllocatedSize)
            : snprintf(line, sizeof line, "%s\t%.1f\t%.1f\t%.0f\t%.0f\n", p->name, p->card * by / 1e3, p->own * by / 1e3, (double)p->draws * by, (double)p->triangles * by);
        if (p && p->card + p->own <= 0) continue;
        if (long_ > 0 && at + (size_t)long_ <= outn) { memcpy(out + at, line, (size_t)long_); at += (size_t)long_; }
    }
    /* The names stay: jobs that are still on their way know their parts by number. */
    for (uint32_t k = 0; k < parts_n; k++) { parts[k].card = parts[k].own = 0; parts[k].draws = parts[k].triangles = 0; }
    pictures = 0;
    os_unfair_lock_unlock(&lock);
    return (uint32_t)at;
} }
