/* MetalFX wants Metal's own objects, and SDL does not say which ones are behind its textures and its list of commands. They are looked for in the memory that SDL's
   pointers lead to: only memory that was given out is read, and something counts only when its class is that of such an object and its size is right. Should a later SDL keep
   them elsewhere, nothing is found, and gpu.c goes on with its own way. */
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <objc/runtime.h>
#include <malloc/malloc.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "upscale.h"

static id<MTLDevice> device;
static Class textures, commands;
static bool can(void) {
    static dispatch_once_t once;
    static bool yes;
    dispatch_once(&once, ^{ @autoreleasepool {
        if (@available(macOS 14.0, *)) {
            device = MTLCreateSystemDefaultDevice();
            if (!device || ![MTLFXTemporalScalerDescriptor supportsDevice:device] || [MTLFXTemporalScalerDescriptor supportedInputContentMaxScaleForDevice:device] < 2) return;
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:8 height:8 mipmapped:NO];
            d.storageMode = MTLStorageModePrivate;
            id<MTLTexture> t = [device newTextureWithDescriptor:d];
            id<MTLCommandQueue> q = [device newCommandQueue];
            textures = object_getClass(t); commands = object_getClass([q commandBuffer]);
            [t release]; [q release];
            yes = textures && commands;
        }
    } });
    return yes;
}

/* The first object of this class that `at` leads to, over at most `deep` pointers. */
static bool given(const void *p) { return p && (uintptr_t)p % 16 == 0 && malloc_size(p) >= 16; }
static id behind(const void *at, Class wanted, int deep) {
    if (!given(at)) return nil;
    const size_t all = malloc_size(at) / sizeof(void *), n = all < 64 ? all : 64;
    void *const *in = at;
    for (size_t k = 0; k < n; k++) if (given(in[k]) && object_getClass((id)in[k]) == wanted) return (id)in[k];
    for (size_t k = 0; deep > 1 && k < n; k++) { id found = behind(in[k], wanted, deep - 1); if (found) return found; }
    return nil;
}
static id<MTLTexture> metal_of(SDL_GPUTexture *t, UpscaleSize size) {
    id<MTLTexture> m = behind(t, textures, 2);
    return m.width == size.room_w && m.height == size.room_h ? m : nil;
}

/* Whoever still needs it counts: gpu.c, the thread that makes it, and every list of commands on its way. */
struct Upscale { UpscaleSize size; id made; atomic_int state, users; };
static void let_go(Upscale *u) { if (atomic_fetch_sub(&u->users, 1) == 1) { [u->made release]; free(u); } }
void upscale_free(Upscale *u) { if (u) let_go(u); }
int upscale_state(Upscale *u) { return u ? atomic_load(&u->state) : UPSCALE_NONE; }
void upscale_wait(Upscale *u) { while (upscale_state(u) == UPSCALE_COMING) SDL_DelayNS(1000000); }

int upscale_ready(Upscale **at, UpscaleSize size, bool make) {
    if (!can()) return UPSCALE_NONE;
    if (*at && !memcmp(&(*at)->size, &size, sizeof size)) return upscale_state(*at);
    if (!make) return UPSCALE_NONE;
    upscale_free(*at);
    Upscale *u = *at = calloc(1, sizeof *u);
    if (!u) return UPSCALE_NONE;
    u->size = size;
    atomic_store(&u->state, UPSCALE_COMING);
    atomic_store(&u->users, 2);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ @autoreleasepool {
        if (@available(macOS 14.0, *)) {
            MTLFXTemporalScalerDescriptor *d = [MTLFXTemporalScalerDescriptor new];
            d.colorTextureFormat = d.motionTextureFormat = d.outputTextureFormat = MTLPixelFormatRGBA16Float;
            d.depthTextureFormat = MTLPixelFormatDepth32Float;
            d.inputWidth = size.room_w; d.inputHeight = size.room_h; d.outputWidth = size.w; d.outputHeight = size.h;
            /* How many pixels are drawn may differ from picture to picture. A little over 2, as half of an odd size is rounded. */
            d.inputContentPropertiesEnabled = YES; d.inputContentMinScale = 1; d.inputContentMaxScale = 2.05f;
            d.requiresSynchronousInitialization = YES;
            @try { u->made = [d newTemporalScalerWithDevice:device]; } @catch (NSException *e) { (void)e; }
            [d release];
        }
        atomic_store(&u->state, u->made ? UPSCALE_THERE : UPSCALE_NONE);
        let_go(u);
    } });
    return UPSCALE_COMING;
}

bool upscale(Upscale *u, SDL_GPUCommandBuffer *c, const UpscaleGiven *a) { @autoreleasepool {
    if (@available(macOS 14.0, *)) {
        id<MTLCommandBuffer> to = behind(c, commands, 1);
        id<MTLTexture> light = metal_of(a->light, u->size), near = metal_of(a->near, u->size), move = metal_of(a->move, u->size), out = metal_of(a->out, u->size);
        if (upscale_state(u) != UPSCALE_THERE) return false;
        if (!to || !light || !near || !move || !out) { atomic_store(&u->state, UPSCALE_LOST); return false; }
        id<MTLFXTemporalScaler> s = u->made;
        s.colorTexture = light; s.depthTexture = near; s.motionTexture = move; s.outputTexture = out;
        s.inputContentWidth = a->iw; s.inputContentHeight = a->ih;
        s.motionVectorScaleX = (float)a->iw; s.motionVectorScaleY = (float)a->ih;       /* `move` leads back to where something was, in parts of the picture */
        s.jitterOffsetX = a->x; s.jitterOffsetY = -a->y;
        s.depthReversed = NO; s.preExposure = 1; s.reset = a->anew;
        [s encodeToCommandBuffer:to];
        atomic_fetch_add(&u->users, 1);
        [to addCompletedHandler:^(id<MTLCommandBuffer> b) { (void)b; let_go(u); }];
        return true;
    }
    return false;
} }
