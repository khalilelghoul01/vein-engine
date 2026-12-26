// Makes the pictures of smoke and fire for the particles with a small fluid simulation: bake puff|flame SEED FRAMES PIXELS OUT [name=value ...]
// clang -O2 -fobjc-arc -framework Metal -framework Foundation bake.m -o bake
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <math.h>
typedef struct { uint32_t size[4]; float step[4], force[4], burn[4], source[4], view[4], look[4], grown[4]; } Sim;
typedef struct { float a[4], b[4], c[4]; } Texel;

static id<MTLDevice> dev; static id<MTLCommandQueue> queue; static NSMutableDictionary<NSString *, id<MTLComputePipelineState>> *kernels;
static id<MTLTexture> tex(uint32_t x, uint32_t y, uint32_t z, MTLPixelFormat f) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor new];
    d.textureType = MTLTextureType3D; d.width = x; d.height = y; d.depth = z; d.pixelFormat = f; d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite; d.storageMode = MTLStorageModePrivate;
    return [dev newTextureWithDescriptor:d];
}
static void run(id<MTLCommandBuffer> c, NSString *name, const Sim *s, NSArray<id<MTLTexture>> *t, const uint32_t *axis, id<MTLBuffer> out, MTLSize n) {
    id<MTLComputeCommandEncoder> e = [c computeCommandEncoder];
    [e setComputePipelineState:kernels[name]];
    [e setBytes:s length:sizeof *s atIndex:0];
    if (axis) [e setBytes:axis length:4 atIndex:1];
    if (out) [e setBuffer:out offset:0 atIndex:1];
    for (NSUInteger k = 0; k < t.count; k++) [e setTexture:t[k] atIndex:k];
    [e dispatchThreads:n threadsPerThreadgroup:n.depth > 1 ? MTLSizeMake(8, 8, 4) : MTLSizeMake(8, 8, 1)];
    [e endEncoding];
}

int main(int argc, char **argv) { @autoreleasepool {
    if (argc < 6) { fprintf(stderr, "bake puff|flame SEED FRAMES PIXELS OUT [name=value ...]\n"); return 1; }
    const bool flame = !strcmp(argv[1], "flame");
    const uint32_t seed = (uint32_t)atoi(argv[2]), frames = (uint32_t)atoi(argv[3]), pixels = (uint32_t)atoi(argv[4]);
    NSMutableDictionary<NSString *, NSNumber *> *v = [(flame
        ? @{ @"n": @112, @"tall": @2, @"steps": @4, @"dt": @0.00833, @"spin": @7.0, @"stir": @2.0, @"lift": @6.0, @"weight": @0.0, @"cool": @2.0, @"thin": @1.5, @"burns": @3.0, @"heat": @2.2, @"soot": @0.15, @"swell": @1.0,
             @"at": @0.06, @"wide": @0.17, @"until": @1000, @"up": @0.5, @"dense": @0.05, @"glow": @0.05, @"first": @140 }
        : @{ @"n": @128, @"tall": @1, @"steps": @5, @"dt": @0.012, @"spin": @3.2, @"stir": @0.30, @"lift": @0.55, @"weight": @0.05, @"cool": @0.5, @"thin": @0.12, @"burns": @0.0, @"heat": @0.0, @"soot": @0.0, @"swell": @0.0,
             @"at": @0.33, @"wide": @0.11, @"until": @0.0, @"up": @0.85, @"dense": @0.22, @"glow": @0.0, @"first": @6 }) mutableCopy];
    for (int k = 6; k < argc; k++) { char *q = strchr(argv[k], '='); if (q) { *q = 0; NSString *key = @(argv[k]); if (!v[key]) { fprintf(stderr, "no %s\n", argv[k]); return 1; } v[key] = @(atof(q + 1)); } }
#define V(name) [v[@#name] floatValue]
    dev = MTLCreateSystemDefaultDevice(); queue = [dev newCommandQueue]; kernels = [NSMutableDictionary new];
    NSString *src = [NSString stringWithContentsOfFile:[[@(argv[0]) stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"bake.metal"] encoding:NSUTF8StringEncoding error:nil];
    NSError *err = nil; id<MTLLibrary> lib = [dev newLibraryWithSource:src options:nil error:&err];
    if (!lib) { fprintf(stderr, "%s\n", err.localizedDescription.UTF8String); return 1; }
    for (NSString *f in lib.functionNames) kernels[f] = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:f] error:&err];
    const uint32_t n = (uint32_t)V(n), nx = n, ny = n * (uint32_t)V(tall), nz = n;
    const MTLSize cells = MTLSizeMake(nx, ny, nz);
    const MTLPixelFormat H = MTLPixelFormatRGBA16Float, R = MTLPixelFormatR32Float;
    id<MTLTexture> vel = tex(nx, ny, nz, H), vel2 = tex(nx, ny, nz, H), all = tex(nx, ny, nz, H), all2 = tex(nx, ny, nz, H), spins = tex(nx, ny, nz, H), up = tex(nx, ny, nz, H), down = tex(nx, ny, nz, H),
        p = tex(nx, ny, nz, R), p2 = tex(nx, ny, nz, R), div = tex(nx, ny, nz, R);
    const uint32_t high = flame ? 2 * pixels : pixels;
    id<MTLBuffer> out = [dev newBufferWithLength:pixels * high * sizeof(Texel) options:MTLResourceStorageModeShared];
    const uint32_t steps = (uint32_t)V(steps), first = (uint32_t)V(first);
    float (*frame)[4] = calloc(frames + 2, sizeof *frame);                          /* middle x, y, half the width */
    FILE *file = fopen(argv[5], "wb");
    double t0 = [NSDate date].timeIntervalSince1970;
    // A flame burns on and on in front of a frame that stands still; that of a puff goes and grows with it.
    if (flame) for (uint32_t f = 0; f <= frames; f++) { frame[f][0] = nx / 2.f; frame[f][1] = 0.8f * n; frame[f][2] = 0.4f * n; }
    for (int pass = flame; pass < 2; pass++) {
        Sim s = { { nx, ny, nz, seed }, { V(dt), 0, V(spin), V(stir) }, { V(lift), V(weight), V(cool), V(thin) }, { V(burns), V(heat), V(soot), V(swell) }, { V(at), V(wide), V(until), V(up) },
            { nx / 2.f, ny / 2.f, (float)high / pixels, fmaxf(nx, ny) / 2.f }, { V(dense) * 128 / n, V(glow) * 128 / n, pixels, V(dt) * steps }, { 0, 0, 0, 0 } };
        id<MTLCommandBuffer> c = [queue commandBuffer];
        run(c, @"begin", &s, @[ vel, all ], NULL, nil, cells);
        [c commit];
        const uint32_t whole = first + frames * steps;
        for (uint32_t k = 1; k <= whole; k++) { @autoreleasepool {
            s.step[1] = k * V(dt);
            c = [queue commandBuffer];
            id<MTLTexture> h;
            run(c, @"advect", &s, @[ vel, all, vel2, all2 ], NULL, nil, cells); h = vel; vel = vel2; vel2 = h; h = all; all = all2; all2 = h;
            run(c, @"spin", &s, @[ vel, spins ], NULL, nil, cells);
            run(c, @"push", &s, @[ vel, all, spins, vel2, all2 ], NULL, nil, cells); h = vel; vel = vel2; vel2 = h; h = all; all = all2; all2 = h;
            run(c, @"spread", &s, @[ vel, div ], NULL, nil, cells);
            for (int j = 0; j < 44; j++) { run(c, @"press", &s, @[ p, div, p2 ], NULL, nil, cells); h = p; p = p2; p2 = h; }
            run(c, @"settle", &s, @[ vel, p, vel2 ], NULL, nil, cells); h = vel; vel = vel2; vel2 = h;
            const bool shows = k > first && (k - first) % steps == 0;
            if (shows) {
                const uint32_t f = (k - first) / steps - 1;
                for (uint32_t axis = 0; axis < 3; axis++) run(c, @"shade", &s, @[ all, up, down ], &axis, nil, axis == 0 ? MTLSizeMake(ny, nz, 1) : axis == 1 ? MTLSizeMake(nx, nz, 1) : MTLSizeMake(nx, ny, 1));
                if (pass) {
                    s.view[0] = frame[f][0]; s.view[1] = frame[f][1]; s.view[3] = frame[f][2];
                    for (int j = 0; j < 2; j++) s.grown[j] = frame[f + 1][j] - frame[f][j];
                    s.grown[3] = frame[f + 1][2] - frame[f][2];
                }
                run(c, @"view", &s, @[ all, vel, up, down ], NULL, out, MTLSizeMake(pixels, high, 1));
            }
            [c commit]; [c waitUntilCompleted];
            if (c.error) { fprintf(stderr, "%s\n", c.error.localizedDescription.UTF8String); return 1; }
            if (shows) {
                const uint32_t f = (k - first) / steps - 1;
                const Texel *t = out.contents;
                if (pass) { fwrite(t, sizeof *t, pixels * high, file); continue; }
                double sum = 0, x = 0, y = 0, far = 0;
                float *w = malloc(pixels * pixels * sizeof *w);
                for (uint32_t j = 0; j < pixels * pixels; j++) { w[j] = t[j].a[3] + fminf(t[j].b[3], 1); sum += w[j]; x += w[j] * (j % pixels + 0.5); y += w[j] * (j / pixels + 0.5); }
                if (sum > 0) { x /= sum; y /= sum; } else x = y = pixels / 2.0;
                // Half the width that holds all of it but what can hardly be seen.
                for (uint32_t j = 0; j < pixels * pixels; j++) if (w[j] > 0.012) far = fmax(far, fmax(fabs(j % pixels + 0.5 - x), fabs(j / pixels + 0.5 - y)));
                const float cell = 2 * s.view[3] / pixels;
                frame[f][0] = nx / 2.f + (x - pixels / 2.0) * cell; frame[f][1] = ny / 2.f - (y - pixels / 2.0) * cell; frame[f][2] = fmaxf((far + 1.5) * cell, 4);
                free(w);
            }
        } }
        if (!pass) {                                         // the frame moves and grows smoothly
            for (int turn = 0; turn < 6; turn++) {
                float (*soft)[4] = calloc(frames + 2, sizeof *soft);
                for (uint32_t f = 0; f < frames; f++) for (int j = 0; j < 3; j++) { const float a = frame[f ? f - 1 : 0][j], b = frame[f][j], d = frame[f + 1 < frames ? f + 1 : f][j]; soft[f][j] = j == 2 ? fmaxf(b, (a + 2 * b + d) / 4) : (a + 2 * b + d) / 4; }
                memcpy(frame, soft, frames * sizeof *frame); free(soft);
            }
            for (int j = 0; j < 3; j++) frame[frames][j] = 2 * frame[frames - 1][j] - frame[frames - 2][j];
        }
    }
    fclose(file);
    printf("%u frames of %u, box %u x %u x %u, %.1f s\n", frames, pixels, nx, ny, nz, [NSDate date].timeIntervalSince1970 - t0);
    printf("half width, height of the middle (widths of the box):"); for (uint32_t f = 0; f < frames; f += frames / 8 ? frames / 8 : 1) printf(" %.3f,%.3f", frame[f][2] / n, frame[f][1] / n); printf("\n");
    return 0;
} }
