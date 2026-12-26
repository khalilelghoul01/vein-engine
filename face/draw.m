// The one Metal pass that draws the interface of a game: rectangles with a kind, letters out of one store, images, and the small map.
// Everything here belongs to one thread, except that images are read elsewhere.
#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include "letters.h"
#include "../pack/pack.h"

static const char shaders[] = {
#embed "draw.metal"
    , 0
};

enum { STRIDE = 20, CHART_STRIDE = 16, SHEETS = 4, CELLS = 8192, STORE = 1024, STORE_MOST = 4096 };
enum { BOX = 0, WORDS = 1, COLORED = 2, IMAGE = 3, CHART = 10, VIEW = 14, VEIL = 16 };

typedef struct { float box[4], uv[4], color[4], more[4], other[4]; uint32_t kind; float turn; float about[2]; } One;       // as in draw.metal
_Static_assert(sizeof(One) == 96, "as in draw.metal");
typedef struct { uint64_t key; uint16_t x, y, w, h; float left, top; bool there, colored; } Cell;
typedef struct { uint32_t image, from, n; } Run;

@interface FacePicture : NSObject { @public id<MTLTexture> texture; atomic_int state; float w, h; NSString *path; NSDate *changed; bool mips; uint32_t stamp; } @end
@implementation FacePicture @end

@interface FaceSheet : NSObject { @public id<MTLTexture> texture; id<MTLBuffer> ones; id<MTLCommandBuffer> work; uint64_t number; } @end
@implementation FaceSheet @end

@interface FaceForm : NSObject { @public id<MTLBuffer> points, corners; uint32_t n; } @end
@implementation FaceForm @end

@interface FacePainter : NSObject {
@public
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> pipe, chart_pipe, shade_pipe;
    id<MTLDepthStencilState> depth;
    id<MTLTexture> letters, colored, blank, over, aside;
    uint32_t room, x, y, tall, colored_x, colored_y, colored_tall;
    Cell *cells;
    uint32_t cells_n;
    bool full;
    FaceSheet *sheets[SHEETS];
    FaceSheet *through;
    int shown, shown_before;
    uint64_t number;
    NSMutableData *last, *ones;
    NSMutableArray<FacePicture *> *pictures;
    NSMutableArray<FaceForm *> *forms;
    NSMutableArray *boards;
    NSString *root;
    dispatch_group_t reading;
    atomic_uint arrived;
    uint32_t arrived_last;
    id<MTLTexture> chart, chart_many, chart_depth;
    float took;
    Run *runs;
    uint32_t runs_n, runs_room;
}
@end
@implementation FacePainter
- (void)dealloc { free(cells); free(runs); }
@end

static char problem[400];
static uint32_t fail(NSString *why) { strlcpy(problem, why.UTF8String ?: "", sizeof problem); return 0; }
uint32_t face_problem(uint8_t *out, uint64_t n) { size_t k = MIN(strlen(problem), n); memcpy(out, problem, k); return (uint32_t)k; }

static id<MTLTexture> sheet(id<MTLDevice> d, MTLPixelFormat f, NSUInteger w, NSUInteger h, MTLTextureUsage use, MTLStorageMode mode, NSUInteger samples, bool mips) {
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:mips];
    t.usage = use; t.storageMode = mode; t.sampleCount = samples; if (samples > 1) t.textureType = MTLTextureType2DMultisample;
    return [d newTextureWithDescriptor:t];
}

static void new_store(FacePainter *f, uint32_t room) {
    f->room = room;
    f->letters = sheet(f->device, MTLPixelFormatRG8Unorm, room, room, MTLTextureUsageShaderRead, MTLStorageModeShared, 1, false);
    f->colored = f->blank;
    f->x = f->y = f->tall = 1; f->tall = 0; f->colored_x = f->colored_y = 0; f->colored_tall = 0;
    memset(f->cells, 0, CELLS * sizeof *f->cells); f->cells_n = 0; f->full = false;
}

uint64_t face_open(const uint8_t *root, uint64_t n) {
    @autoreleasepool {
        FacePainter *f = [FacePainter new];
        f->device = MTLCreateSystemDefaultDevice();
        if (!f->device) return fail(@"there is no graphics card");
        f->queue = [f->device newCommandQueue];
        f->root = [[NSString alloc] initWithBytes:root length:n encoding:NSUTF8StringEncoding] ?: @"";
        NSError *e = nil;
        id<MTLLibrary> lib = [f->device newLibraryWithSource:[NSString stringWithUTF8String:shaders] options:nil error:&e];
        if (!lib) return fail(e.localizedDescription);
        MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"face_vertex"];
        d.fragmentFunction = [lib newFunctionWithName:@"face_fragment"];
        MTLRenderPipelineColorAttachmentDescriptor *c = d.colorAttachments[0];
        c.pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB;
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorOne;
        c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        f->pipe = [f->device newRenderPipelineStateWithDescriptor:d error:&e];
        if (!f->pipe) return fail(e.localizedDescription);
        d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [lib newFunctionWithName:@"chart_vertex"];
        d.fragmentFunction = [lib newFunctionWithName:@"chart_fragment"];
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.rasterSampleCount = 4;
        f->chart_pipe = [f->device newRenderPipelineStateWithDescriptor:d error:&e];
        if (!f->chart_pipe) return fail(e.localizedDescription);
        d.vertexFunction = [lib newFunctionWithName:@"shade_vertex"];
        d.fragmentFunction = [lib newFunctionWithName:@"shade_fragment"];
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorZero; d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero; d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        f->shade_pipe = [f->device newRenderPipelineStateWithDescriptor:d error:&e];
        if (!f->shade_pipe) return fail(e.localizedDescription);
        MTLDepthStencilDescriptor *z = [MTLDepthStencilDescriptor new];
        z.depthCompareFunction = MTLCompareFunctionLess; z.depthWriteEnabled = YES;
        f->depth = [f->device newDepthStencilStateWithDescriptor:z];
        f->blank = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, 1, 1, MTLTextureUsageShaderRead, MTLStorageModeShared, 1, false);
        uint32_t none = 0;
        [f->blank replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&none bytesPerRow:4];
        f->cells = calloc(CELLS, sizeof *f->cells);
        new_store(f, STORE);
        for (int i = 0; i < SHEETS; i++) f->sheets[i] = [FaceSheet new];
        f->shown = f->shown_before = -1;
        f->last = [NSMutableData new]; f->ones = [NSMutableData new];
        f->pictures = [NSMutableArray new]; f->forms = [NSMutableArray new];
        f->reading = dispatch_group_create();
        return (uint64_t)(uintptr_t)CFBridgingRetain(f);
    }
}
static FacePainter *painter(uint64_t h) { return (__bridge FacePainter *)(void *)(uintptr_t)h; }
void face_close(uint64_t h) { if (h) @autoreleasepool { FacePainter *f = CFBridgingRelease((void *)(uintptr_t)h); [f->queue commandBuffer]; } }

// Letters.

// Three times the mean of `r` pixels to each side is as good as a bell.
static void blur(uint8_t *p, uint8_t *q, int w, int h, int r) {
    if (r < 1) return;
    int d = r * 2 + 1;
    for (int k = 0; k < 3; k++) {
        for (int y = 0; y < h; y++) {
            uint8_t *a = p + y * w, *b = q + y * w; int sum = 0;
            for (int x = -r; x < w; x++) { sum += x + r < w ? a[x + r] : 0; if (x - r - 1 >= 0) sum -= a[x - r - 1]; if (x >= 0) b[x] = (uint8_t)((sum + r) / d); }
        }
        for (int x = 0; x < w; x++) {
            int sum = 0;
            for (int y = -r; y < h; y++) { sum += y + r < h ? q[(y + r) * w + x] : 0; if (y - r - 1 >= 0) sum -= q[(y - r - 1) * w + x]; if (y >= 0) p[y * w + x] = (uint8_t)((sum + r) / d); }
        }
    }
}

// Light does not add up as written colours do, so transparent pixels are turned into light times how solid they are.
static void to_light(uint8_t *p, size_t n) {
    static float in[256]; static uint8_t back[4096]; static dispatch_once_t once;
    dispatch_once(&once, ^{
        for (int i = 0; i < 256; i++) { float c = (float)i / 255.0f; in[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }
        for (int i = 0; i < 4096; i++) { float c = (float)i / 4095.0f; back[i] = (uint8_t)lrintf(255.0f * (c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f)); }
    });
    for (size_t i = 0; i < n; i++, p += 4) {
        int a = p[3];
        if (a == 0 || a == 255) continue;
        for (int k = 0; k < 3; k++) { int c = MIN(255, (p[k] * 255 + a / 2) / a); p[k] = back[(int)(in[c] * (float)a / 255.0f * 4095.0f + 0.5f)]; }
    }
}

static Cell *cell_of(FacePainter *f, uint16_t font, CGGlyph glyph, uint32_t phase) {
    uint64_t key = ((uint64_t)font << 20 | (uint64_t)glyph << 2 | phase) + 1;
    uint32_t at = (uint32_t)(key * 11400714819323198485ull >> 51);
    for (; f->cells[at].key; at = (at + 1) % CELLS) if (f->cells[at].key == key) return &f->cells[at];
    if (f->cells_n > CELLS * 3 / 4) { f->full = true; return NULL; }
    bool colors = false;
    CTFontRef t = font_at(font, &colors);
    if (!t) return NULL;
    float size = (float)CTFontGetSize(t);
    CGRect box = CTFontGetBoundingRectsForGlyphs(t, kCTFontOrientationHorizontal, &glyph, NULL, 1);
    Cell c = { .key = key, .there = true };
    if (box.size.width > 0 && box.size.height > 0 && size < 1200) {
        int r = colors ? 0 : (int)MAX(1.0f, roundf(size * 0.055f));             // how far the shade spreads
        int pad = colors ? 2 : r * 3 + 2;
        float dx = (float)phase / 4.0f;
        int left = (int)floor(box.origin.x + dx) - pad, right = (int)ceil(CGRectGetMaxX(box) + dx) + pad;
        int low = (int)floor(box.origin.y) - pad, high = (int)ceil(CGRectGetMaxY(box)) + pad;
        int w = right - left, h = high - low;
        if (w <= (int)STORE_MOST / 2 && h <= (int)STORE_MOST / 2) {
            uint32_t *x = colors ? &f->colored_x : &f->x, *y = colors ? &f->colored_y : &f->y, *tall = colors ? &f->colored_tall : &f->tall;
            if (colors && f->colored == f->blank) f->colored = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, 1024, 1024, MTLTextureUsageShaderRead, MTLStorageModeShared, 1, false);
            uint32_t room = colors ? 1024 : f->room;
            if (*x + (uint32_t)w + 1 > room) { *x = 1; *y += *tall + 1; *tall = 0; }
            if (*y + (uint32_t)h + 1 > room || (uint32_t)w + 2 > room) { f->full = true; return NULL; }
            CGColorSpaceRef space = colors ? CGColorSpaceCreateWithName(kCGColorSpaceSRGB) : CGColorSpaceCreateDeviceGray();
            size_t each = colors ? 4 : 1;
            uint8_t *p = calloc((size_t)w * (size_t)h, each);
            CGContextRef g = CGBitmapContextCreate(p, (size_t)w, (size_t)h, 8, (size_t)w * each, space, colors ? (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little : (CGBitmapInfo)kCGImageAlphaNone);
            CGColorSpaceRelease(space);
            CGContextSetAllowsFontSmoothing(g, false);
            CGContextSetAllowsFontSubpixelQuantization(g, false);
            CGContextSetShouldSubpixelPositionFonts(g, true);
            CGContextSetGrayFillColor(g, 1.0, 1.0);
            CGPoint at0 = CGPointMake(dx - (float)left, -(float)low);
            CTFontDrawGlyphs(t, &glyph, &at0, 1, g);
            CGContextRelease(g);
            MTLRegion where = MTLRegionMake2D(*x, *y, (NSUInteger)w, (NSUInteger)h);
            if (colors) { to_light(p, (size_t)w * (size_t)h); [f->colored replaceRegion:where mipmapLevel:0 withBytes:p bytesPerRow:(NSUInteger)w * 4]; }
            else {
                size_t n = (size_t)w * (size_t)h;
                uint8_t *soft = malloc(n), *hand = malloc(n), *both = malloc(n * 2);
                memcpy(soft, p, n);
                blur(soft, hand, w, h, r);
                for (size_t i = 0; i < n; i++) { both[i * 2] = p[i]; both[i * 2 + 1] = soft[i]; }
                [f->letters replaceRegion:where mipmapLevel:0 withBytes:both bytesPerRow:(NSUInteger)w * 2];
                free(soft); free(hand); free(both);
            }
            free(p);
            c.x = (uint16_t)*x; c.y = (uint16_t)*y; c.w = (uint16_t)w; c.h = (uint16_t)h; c.left = (float)left; c.top = -(float)high; c.colored = colors;
            *x += (uint32_t)w + 1; *tall = MAX(*tall, (uint32_t)h);
        }
    }
    f->cells[at] = c; f->cells_n++;
    return &f->cells[at];
}

static void add(FacePainter *f, const One *o, uint32_t image) {
    uint32_t n = (uint32_t)(f->ones.length / sizeof *o);
    [f->ones appendBytes:o length:sizeof *o];
    Run *r = f->runs_n ? &f->runs[f->runs_n - 1] : NULL;
    if (r && (image == 0 || r->image == image || r->image == 0)) { if (image) r->image = image; r->n++; return; }
    if (f->runs_n == f->runs_room) { f->runs_room = f->runs_room ? f->runs_room * 2 : 16; f->runs = realloc(f->runs, f->runs_room * sizeof *f->runs); }
    f->runs[f->runs_n++] = (Run){ image, n, 1 };
}

// Words: first all shades, then all letters, or a shade would lie on the letter before it.
static void add_words(FacePainter *f, const float *p, uint32_t id) {
    const Words *w = words_of(id);
    if (!w) return;
    float scale = p[3], shade = p[9], count = p[10], ax = p[18], ay = p[19];
    bool still = scale == 1.0f;
    float left = p[1], top = roundf(p[2]);
    for (int layer = shade > 0 ? 0 : 1; layer < 2; layer++) {
        for (uint32_t i = 0; i < w->n; i++) {
            const Letter *l = &w->all[i];
            float a = count < 0 ? 1.0f : fminf(fmaxf((count - l->order) * 0.34f, 0.0f), 1.0f);        // each letter comes softly
            if (a <= 0) continue;
            float x = left + l->x, y = top + l->y;
            if (still) y = roundf(y);
            float pen = floorf(x * 4.0f + 0.5f) / 4.0f;
            float whole = floorf(pen);
            Cell *c = cell_of(f, l->font, l->glyph, still ? (uint32_t)((pen - whole) * 4.0f) : 0);
            if (!c) return;
            if (!c->w || (c->colored && layer == 0)) continue;
            One o = { .kind = c->colored ? COLORED : WORDS };
            o.box[0] = (still ? whole : x) + c->left; o.box[1] = y + c->top; o.box[2] = c->w; o.box[3] = c->h;
            if (layer == 0) o.box[1] += still ? fmaxf(1.0f, roundf(w->size * 0.03f)) : w->size * 0.03f;
            if (!still) { o.box[0] = ax + (o.box[0] - ax) * scale; o.box[1] = ay + (o.box[1] - ay) * scale; o.box[2] *= scale; o.box[3] *= scale; }
            o.uv[0] = c->x; o.uv[1] = c->y; o.uv[2] = c->x + c->w; o.uv[3] = c->y + c->h;
            if (layer == 0) {
                // Dark behind light letters, light behind dark ones.
                bool dark = p[5] * 0.3f + p[6] * 0.59f + p[7] * 0.11f < 0.4f;
                for (int k = 0; k < 3; k++) o.color[k] = dark ? 1.0f : 0.0f;
                o.color[3] = p[8] * a * shade * (dark ? 0.7f : 1.0f); o.more[0] = 1;
            } else { memcpy(o.color, p + 5, 4 * sizeof(float)); o.color[3] *= a; }
            o.turn = p[17]; o.about[0] = ax; o.about[1] = ay;
            add(f, &o, 0);
        }
    }
}

// Pictures.

static void read_picture(FacePainter *f, FacePicture *p) {
    atomic_store(&p->state, 0);
    id<MTLDevice> device = f->device;
    dispatch_group_async(f->reading, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            // A finished game has its pictures in one file with everything else.
            int from; uint64_t at, size;
            NSData *part = nil;
            const int packed = pack_part(p->path.fileSystemRepresentation, &from, &at, &size);
            if (packed > 0) {
                void *b = size && size < 1u << 30 ? malloc(size) : NULL;
                if (b && pread(from, b, size, (off_t)at) == (ssize_t)size) part = [NSData dataWithBytesNoCopy:b length:size freeWhenDone:YES]; else free(b);
                close(from);
            }
            CGImageSourceRef s = part ? CGImageSourceCreateWithData((__bridge CFDataRef)part, NULL) : packed ? NULL : CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:p->path], NULL);
            NSDictionary *how = @{ (id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (id)kCGImageSourceThumbnailMaxPixelSize: @4096, (id)kCGImageSourceCreateThumbnailWithTransform: @YES };
            CGImageRef i = s ? CGImageSourceCreateThumbnailAtIndex(s, 0, (__bridge CFDictionaryRef)how) : NULL;
            if (s) CFRelease(s);
            int state = 2;
            if (i) {
                size_t w = CGImageGetWidth(i), h = CGImageGetHeight(i);
                uint8_t *b = calloc(w * h, 4);
                CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
                CGContextRef g = b ? CGBitmapContextCreate(b, w, h, 8, w * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little) : NULL;
                CGColorSpaceRelease(space);
                if (g) {
                    CGContextDrawImage(g, CGRectMake(0, 0, (CGFloat)w, (CGFloat)h), i);
                    CGContextRelease(g);
                    to_light(b, w * h);
                    id<MTLTexture> t = sheet(device, MTLPixelFormatBGRA8Unorm_sRGB, w, h, MTLTextureUsageShaderRead, MTLStorageModeShared, 1, true);
                    if (t) { [t replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0 withBytes:b bytesPerRow:w * 4]; p->texture = t; p->w = (float)w; p->h = (float)h; p->mips = false; state = 1; }
                }
                free(b);
                CGImageRelease(i);
            }
            atomic_store(&p->state, state);
            atomic_fetch_add(&f->arrived, 1);
        }
    });
}
static NSDate *change_of(NSString *path) { return [[NSFileManager defaultManager] attributesOfItemAtPath:path error:nil].fileModificationDate; }

// The number of an image file of the project. It is read elsewhere and appears when it is there.
uint32_t face_image(uint64_t h, const uint8_t *name, uint64_t n) {
    FacePainter *f = painter(h);
    @autoreleasepool {
        NSString *s = [[NSString alloc] initWithBytes:name length:n encoding:NSUTF8StringEncoding];
        if (!s.length) return 0;
        NSString *path = [f->root stringByAppendingPathComponent:s];
        for (NSUInteger i = 0; i < f->pictures.count; i++) if ([f->pictures[i]->path isEqualToString:path]) return (uint32_t)i + 1;
        FacePicture *p = [FacePicture new];
        p->path = path; p->changed = change_of(path);
        [f->pictures addObject:p];
        read_picture(f, p);
        return (uint32_t)f->pictures.count;
    }
}
// A texture that somebody else draws. It is shown as it is when a picture is drawn, so its owner must not write to it any more.
uint32_t face_guest(uint64_t h, uint32_t n, uint64_t texture, uint32_t stamp) {
    FacePainter *f = painter(h);
    @autoreleasepool {
        if (n == 0 || n > f->pictures.count) { [f->pictures addObject:[FacePicture new]]; n = (uint32_t)f->pictures.count; }
        FacePicture *p = f->pictures[n - 1];
        id<MTLTexture> t = (__bridge id<MTLTexture>)(void *)(uintptr_t)texture;
        p->texture = t; p->w = (float)t.width; p->h = (float)t.height; p->mips = true; p->stamp = stamp;
        atomic_store(&p->state, 1);
        return n;
    }
}
// Where somebody has been, for a map: one byte for each place, 255 is known.
uint32_t face_veil(uint64_t h, uint32_t n, uint32_t side, const uint8_t *known, uint64_t kn, uint32_t stamp) {
    FacePainter *f = painter(h);
    if (!f || !side || side > 1024 || kn < (uint64_t)side * side) return 0;
    @autoreleasepool {
        if (n && n <= f->pictures.count && f->pictures[n - 1]->texture && f->pictures[n - 1]->stamp == stamp) return n;
        // A new one every time: pictures that are still being drawn keep the old one.
        id<MTLTexture> t = sheet(f->device, MTLPixelFormatR8Unorm, side, side, MTLTextureUsageShaderRead, MTLStorageModeShared, 1, false);
        if (!t) return 0;
        [t replaceRegion:MTLRegionMake2D(0, 0, side, side) mipmapLevel:0 withBytes:known bytesPerRow:side];
        return face_guest(h, n, (uint64_t)(uintptr_t)(__bridge void *)t, stamp);
    }
}
// 0 while it is being read, 1 there, 2 cannot be read.
uint32_t face_image_state(uint64_t h, uint32_t id, uint32_t wait) {
    FacePainter *f = painter(h);
    if (id == 0 || id > f->pictures.count) return 2;
    if (wait) dispatch_group_wait(f->reading, DISPATCH_TIME_FOREVER);
    return (uint32_t)atomic_load(&f->pictures[id - 1]->state);
}
// Reads images again whose file changed. 1 when any did.
uint32_t face_refresh(uint64_t h) {
    FacePainter *f = painter(h);
    uint32_t any = 0;
    @autoreleasepool {
        for (FacePicture *p in f->pictures) {
            if (atomic_load(&p->state) == 0 || !p->path) continue;
            NSDate *now = change_of(p->path);
            if (now == p->changed || [now isEqualToDate:p->changed]) continue;
            p->changed = now; any = 1;
            read_picture(f, p);
        }
    }
    return any;
}

// The triangles of a model, for the small map.
uint32_t face_form(uint64_t h, const float *points, uint64_t pn, const uint32_t *corners, uint64_t cn) {
    FacePainter *f = painter(h);
    if (pn < 9 || cn < 3) return 0;
    @autoreleasepool {
        FaceForm *m = [FaceForm new];
        m->points = [f->device newBufferWithBytes:points length:pn * 4 options:MTLResourceStorageModeShared];
        m->corners = [f->device newBufferWithBytes:corners length:cn * 4 options:MTLResourceStorageModeShared];
        m->n = (uint32_t)cn;
        if (!m->points || !m->corners) return 0;
        [f->forms addObject:m];
        return (uint32_t)f->forms.count;
    }
}

// The pass.

static void draw_chart(FacePainter *f, id<MTLCommandBuffer> work, uint32_t w, uint32_t h, const float *cut, const float *shade, const float *all, const uint32_t *which, uint64_t n) {
    if (f->chart.width != w || f->chart.height != h) {
        f->chart = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, w, h, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate, 1, false);
        f->chart_many = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, w, h, MTLTextureUsageRenderTarget, MTLStorageModeMemoryless, 4, false);
        f->chart_depth = sheet(f->device, MTLPixelFormatDepth32Float, w, h, MTLTextureUsageRenderTarget, MTLStorageModeMemoryless, 4, false);
    }
    MTLRenderPassDescriptor *d = [MTLRenderPassDescriptor new];
    d.colorAttachments[0].texture = f->chart_many; d.colorAttachments[0].resolveTexture = f->chart;
    d.colorAttachments[0].loadAction = MTLLoadActionClear; d.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    d.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    d.depthAttachment.texture = f->chart_depth; d.depthAttachment.loadAction = MTLLoadActionClear; d.depthAttachment.clearDepth = 1; d.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLRenderCommandEncoder> e = [work renderCommandEncoderWithDescriptor:d];
    [e setRenderPipelineState:f->chart_pipe];
    [e setDepthStencilState:f->depth];
    [e setFragmentBytes:cut length:16 atIndex:0];
    for (uint64_t i = 0; i < n; i++) {
        if (which[i] == 0 || which[i] > f->forms.count) continue;
        FaceForm *m = f->forms[which[i] - 1];
        [e setVertexBuffer:m->points offset:0 atIndex:0];
        [e setVertexBytes:all + i * CHART_STRIDE length:CHART_STRIDE * 4 atIndex:1];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:m->n indexType:MTLIndexTypeUInt32 indexBuffer:m->corners indexBufferOffset:0];
    }
    if (shade[1] > 0) {
        [e setRenderPipelineState:f->shade_pipe];
        [e setVertexBytes:cut length:16 atIndex:2];
        [e setVertexBytes:shade length:8 atIndex:3];
        for (uint64_t i = 0; i < n; i++) {
            if (which[i] == 0 || which[i] > f->forms.count) continue;
            FaceForm *m = f->forms[which[i] - 1];
            [e setVertexBuffer:m->points offset:0 atIndex:0];
            [e setVertexBytes:all + i * CHART_STRIDE length:CHART_STRIDE * 4 atIndex:1];
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:m->n indexType:MTLIndexTypeUInt32 indexBuffer:m->corners indexBufferOffset:0];
        }
    }
    [e endEncoding];
}

static void gather(FacePainter *f, const float *p, const uint32_t *ids, uint64_t n) {
    for (int again = 0; again < 3; again++) {
        f->ones.length = 0; f->runs_n = 0; f->full = false;
        for (uint64_t i = 0; i < n; i++, p += STRIDE) {
            uint32_t kind = (uint32_t)p[0];
            if (kind == WORDS) { add_words(f, p, ids[i]); continue; }
            One o = { .kind = kind, .turn = p[17], .about = { p[18], p[19] }, .uv = { 0, 0, 1, 1 } };
            memcpy(o.box, p + 1, 16); memcpy(o.color, p + 5, 16); memcpy(o.more, p + 9, 16); memcpy(o.other, p + 13, 16);
            uint32_t image = 0;
            if (kind == IMAGE || kind == VIEW || kind == VEIL) {
                if (ids[i] == 0 || ids[i] > f->pictures.count) continue;
                FacePicture *q = f->pictures[ids[i] - 1];
                if (atomic_load(&q->state) != 1 || !q->texture || o.box[2] <= 0 || o.box[3] <= 0) continue;
                image = ids[i];
                if (kind != IMAGE) { add(f, &o, image); continue; }
                // Fills the whole place, and what does not fit is left out on both sides.
                float a = o.box[2] / o.box[3], b = q->w / q->h;
                if (a > b) { float k = b / a; o.uv[1] = 0.5f - k * 0.5f; o.uv[3] = 0.5f + k * 0.5f; } else { float k = a / b; o.uv[0] = 0.5f - k * 0.5f; o.uv[2] = 0.5f + k * 0.5f; }
            }
            add(f, &o, image);
        }
        p -= n * STRIDE;
        if (!f->full) return;
        // The store is full: a larger one, or the same one from the beginning. Pictures that are still being drawn keep the old one.
        new_store(f, again == 0 && f->room < STORE_MOST ? f->room * 2 : f->room);
    }
}

static id<MTLCommandBuffer> paint(FacePainter *f, FaceSheet *s, id<MTLTexture> target, uint32_t w, uint32_t h, bool keep, const float *p, const uint32_t *ids, uint64_t n, const float *chart, const uint32_t *which, uint64_t chart_n, id<MTLTexture> onto) {
    gather(f, p, ids, n);
    id<MTLCommandBuffer> work = [f->queue commandBuffer];
    for (uint64_t i = 0; i < n; i++) {
        const float *o = p + i * STRIDE;
        if ((uint32_t)o[0] != CHART) continue;
        // other: how large it is drawn. more: where it is cut and how light heights are, for chart_fragment.
        float cut[4] = { o[10], o[11], o[12], o[15] };
        draw_chart(f, work, (uint32_t)fminf(fmaxf(o[13], 1), 4096), (uint32_t)fminf(fmaxf(o[14], 1), 4096), cut, o + 18, chart, which, chart_n);
        break;
    }
    bool blits = false;
    for (uint32_t r = 0; r < f->runs_n; r++) if (f->runs[r].image && !f->pictures[f->runs[r].image - 1]->mips) blits = true;
    if (blits) {
        id<MTLBlitCommandEncoder> b = [work blitCommandEncoder];
        for (uint32_t r = 0; r < f->runs_n; r++) if (f->runs[r].image) { FacePicture *q = f->pictures[f->runs[r].image - 1]; if (!q->mips) { q->mips = true; if (q->texture.mipmapLevelCount > 1) [b generateMipmapsForTexture:q->texture]; } }
        [b endEncoding];
    }
    MTLRenderPassDescriptor *d = [MTLRenderPassDescriptor new];
    d.colorAttachments[0].texture = target;
    d.colorAttachments[0].loadAction = keep ? MTLLoadActionLoad : MTLLoadActionClear;
    d.colorAttachments[0].storeAction = MTLStoreActionStore;
    d.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    id<MTLRenderCommandEncoder> e = [work renderCommandEncoderWithDescriptor:d];
    if (f->ones.length) {
        if (s->ones.length < f->ones.length) s->ones = [f->device newBufferWithLength:f->ones.length * 3 / 2 options:MTLResourceStorageModeShared];
        memcpy(s->ones.contents, f->ones.bytes, f->ones.length);
        float page[4] = { (float)w, (float)h, 0, 0 };
        [e setViewport:(MTLViewport){ 0, 0, w, h, 0, 1 }];
        [e setRenderPipelineState:f->pipe];
        [e setVertexBuffer:s->ones offset:0 atIndex:0];
        [e setVertexBytes:page length:sizeof page atIndex:1];
        [e setFragmentTexture:f->letters atIndex:0];
        [e setFragmentTexture:f->colored atIndex:1];
        [e setFragmentTexture:f->chart ?: f->blank atIndex:3];
        for (uint32_t r = 0; r < f->runs_n; r++) {
            [e setFragmentTexture:f->runs[r].image ? f->pictures[f->runs[r].image - 1]->texture : f->blank atIndex:2];
            [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:f->runs[r].n baseInstance:f->runs[r].from];
        }
    }
    [e endEncoding];
    if (onto) {
        id<MTLBlitCommandEncoder> b = [work blitCommandEncoder];
        [b copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, 1) toTexture:onto destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [b endEncoding];
    }
    [work commit];
    return work;
}

static bool fine(FacePainter *f, uint64_t pn, uint64_t idn, uint64_t cn, uint64_t wn) { return f && pn == idn * STRIDE && cn == wn * CHART_STRIDE; }
static bool finished(FaceSheet *s) { return !s->work || s->work.status >= MTLCommandBufferStatusCompleted; }

// Forgets the last picture: nothing is on the screen now.
void face_rest(uint64_t h) { FacePainter *f = painter(h); f->last.length = 0; f->number++; for (int i = 0; i < SHEETS; i++) f->sheets[i]->number = 0; }

// Everything that a picture of the interface depends on. The same again, and there is nothing to draw.
static NSMutableData *wanted(FacePainter *f, uint32_t w, uint32_t hh, const float *p, uint64_t pn, const uint32_t *ids, uint64_t idn, const float *chart, uint64_t cn, const uint32_t *which, uint64_t wn) {
    uint32_t about[5] = { w, hh, atomic_load(&f->arrived), (uint32_t)wn, 0 };
    for (FacePicture *q in f->pictures) about[4] = about[4] * 31 + q->stamp;
    NSMutableData *want = [NSMutableData dataWithCapacity:sizeof about + pn * 4 + idn * 4 + cn * 4 + wn * 4];
    [want appendBytes:about length:sizeof about];
    [want appendBytes:p length:pn * 4]; [want appendBytes:ids length:idn * 4]; [want appendBytes:chart length:cn * 4]; [want appendBytes:which length:wn * 4];
    return want;
}

// Draws a picture that is see-through where nothing is, and hands out the newest one that is done. Nothing is drawn when nothing changed.
// `out`: the id<MTLTexture>, or 0 when there is none yet, whether it is the one that was asked for, and microseconds on the card.
uint32_t face_draw(uint64_t h, uint32_t w, uint32_t hh, const float *p, uint64_t pn, const uint32_t *ids, uint64_t idn, const float *chart, uint64_t cn, const uint32_t *which, uint64_t wn, uint32_t wait, uint64_t *out, uint64_t outn) {
    FacePainter *f = painter(h);
    if (!fine(f, pn, idn, cn, wn) || outn < 3 || !w || !hh || w > 16384 || hh > 16384) return fail(@"wrong numbers");
    @autoreleasepool {
        if (wait) dispatch_group_wait(f->reading, DISPATCH_TIME_FOREVER);
        NSMutableData *want = wanted(f, w, hh, p, pn, ids, idn, chart, cn, which, wn);
        bool same = [want isEqualToData:f->last];
        if (!same) {
            int free_one = -1;
            for (int i = 0; i < SHEETS; i++) if (i != f->shown && i != f->shown_before && finished(f->sheets[i])) {
                // One that was finished but never shown goes first.
                if (free_one < 0 || f->sheets[i]->number < f->sheets[free_one]->number) free_one = i;
            }
            if (free_one >= 0) {
                FaceSheet *s = f->sheets[free_one];
                if (s->texture.width != w || s->texture.height != hh) s->texture = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, w, hh, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate, 1, false);
                if (!s->texture) return fail(@"there is no memory left for the interface");
                s->work = paint(f, s, s->texture, w, hh, false, p, ids, idn, chart, which, wn, nil);
                s->number = ++f->number;
                f->last = want;
                same = true;
                if (wait) [s->work waitUntilCompleted];
            }
        }
        int best = -1;
        for (int i = 0; i < SHEETS; i++) if (f->sheets[i]->number && finished(f->sheets[i]) && (best < 0 || f->sheets[i]->number > f->sheets[best]->number)) best = i;
        if (best >= 0 && best != f->shown) { f->shown_before = f->shown; f->shown = best; id<MTLCommandBuffer> c = f->sheets[best]->work; f->took = (float)((c.GPUEndTime - c.GPUStartTime) * 1e6); }
        out[0] = best < 0 ? 0 : (uint64_t)(uintptr_t)(__bridge void *)f->sheets[best]->texture;
        out[1] = same && best >= 0 && f->sheets[best]->number == f->number;
        out[2] = (uint64_t)f->took;
        return 1;
    }
}

// The same for a window of its own, see render/window.c, whose memory is `target`: it is begun here and done after `face_through_done`, so that the picture under it can be got
// ready meanwhile. 0 is a mistake, 1 nothing new, 2 there is something to paint: ask again with memory, 3 it is on its way.
uint32_t face_through(uint64_t h, uint32_t w, uint32_t hh, const float *p, uint64_t pn, const uint32_t *ids, uint64_t idn, const float *chart, uint64_t cn, const uint32_t *which, uint64_t wn, uint64_t target) {
    FacePainter *f = painter(h);
    if (!fine(f, pn, idn, cn, wn) || !w || !hh || w > 8192 || hh > 8192) return fail(@"wrong numbers");
    @autoreleasepool {
        NSMutableData *want = wanted(f, w, hh, p, pn, ids, idn, chart, cn, which, wn);
        if ([want isEqualToData:f->last]) return 1;
        if (!target) return 2;
        if (!f->through) f->through = [FaceSheet new];
        FaceSheet *s = f->through;
        [s->work waitUntilCompleted];
        if (s->texture.width != w || s->texture.height != hh) s->texture = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, w, hh, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate, 1, false);
        if (!s->texture) return fail(@"there is no memory left for the interface");
        s->work = paint(f, s, s->texture, w, hh, false, p, ids, idn, chart, which, wn, (__bridge id<MTLTexture>)(void *)(uintptr_t)target);
        f->last = want;
        return 3;
    }
}
uint32_t face_through_done(uint64_t h) {
    FacePainter *f = painter(h);
    if (!f->through) return 1;
    [f->through->work waitUntilCompleted];
    f->took = (float)((f->through->work.GPUEndTime - f->through->work.GPUStartTime) * 1e6);
    return f->through->work.status == MTLCommandBufferStatusCompleted || fail(f->through->work.error.localizedDescription ?: @"the graphics card refused");
}

// Draws over a picture in memory: blue, green, red, alpha, top row first.
uint32_t face_onto(uint64_t h, uint32_t w, uint32_t hh, const float *p, uint64_t pn, const uint32_t *ids, uint64_t idn, const float *chart, uint64_t cn, const uint32_t *which, uint64_t wn, uint8_t *pixels, uint64_t n) {
    FacePainter *f = painter(h);
    if (!fine(f, pn, idn, cn, wn) || !w || !hh || w > 16384 || hh > 16384 || n != (uint64_t)w * hh * 4) return fail(@"wrong numbers");
    @autoreleasepool {
        dispatch_group_wait(f->reading, DISPATCH_TIME_FOREVER);
        if (f->over.width != w || f->over.height != hh) f->over = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, w, hh, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModeShared, 1, false);
        if (!f->over) return fail(@"there is no memory left for the interface");
        MTLRegion all = MTLRegionMake2D(0, 0, w, hh);
        [f->over replaceRegion:all mipmapLevel:0 withBytes:pixels bytesPerRow:(NSUInteger)w * 4];
        FaceSheet *s = [FaceSheet new];
        id<MTLCommandBuffer> work = paint(f, s, f->over, w, hh, true, p, ids, idn, chart, which, wn, nil);
        [work waitUntilCompleted];
        if (work.status != MTLCommandBufferStatusCompleted) return fail(work.error.localizedDescription ?: @"the graphics card refused");
        [f->over getBytes:pixels bytesPerRow:(NSUInteger)w * 4 fromRegion:all mipmapLevel:0];
        f->took = (float)((work.GPUEndTime - work.GPUStartTime) * 1e6);
        return 1;
    }
}

// For a check of the window's way: the picture handed out last, as `face_onto` lays it out.
uint32_t face_seen(uint64_t h, uint8_t *pixels, uint64_t n) {
    FacePainter *f = painter(h);
    if (f->shown < 0) return 0;
    @autoreleasepool {
        id<MTLTexture> t = f->sheets[f->shown]->texture;
        if (n != t.width * t.height * 4) return 0;
        id<MTLBuffer> b = [f->device newBufferWithLength:n options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> work = [f->queue commandBuffer];
        id<MTLBlitCommandEncoder> e = [work blitCommandEncoder];
        [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(t.width, t.height, 1) toBuffer:b destinationOffset:0 destinationBytesPerRow:t.width * 4 destinationBytesPerImage:n];
        [e endEncoding]; [work commit]; [work waitUntilCompleted];
        memcpy(pixels, b.contents, n);
        return 1;
    }
}

uint32_t face_took(uint64_t h) { return (uint32_t)painter(h)->took; }

// Painting for things in the scene to wear.

@interface FaceBoard : NSObject { @public NSMutableData *last; FaceSheet *sheet; bool untold; } @end
@implementation FaceBoard @end

// Paints a picture without holes into memory that the scene's own drawing shares, see render/sheet.c. `n` is which one, 0 a new one. `target` is that memory as a texture, or 0 to ask first.
// 0 is a mistake, 1 nothing to do, 2 there is something new to paint, 3 it is on its way, 4 it is done, which is said once. `out`: which one it is.
uint32_t face_board(uint64_t h, uint32_t n, uint32_t w, uint32_t hh, const float *p, uint64_t pn, const uint32_t *ids, uint64_t idn, uint64_t target, uint32_t wait, uint32_t *out, uint64_t outn) {
    FacePainter *f = painter(h);
    if (!fine(f, pn, idn, 0, 0) || outn < 1 || !w || !hh || w > 4096 || hh > 4096) return fail(@"wrong numbers");
    @autoreleasepool {
        if (!f->boards) f->boards = [NSMutableArray new];
        if (n == 0 || n > f->boards.count) { FaceBoard *b = [FaceBoard new]; b->last = [NSMutableData new]; b->sheet = [FaceSheet new]; [f->boards addObject:b]; n = (uint32_t)f->boards.count; }
        out[0] = n;
        FaceBoard *b = f->boards[n - 1];
        if (wait) { dispatch_group_wait(f->reading, DISPATCH_TIME_FOREVER); [b->sheet->work waitUntilCompleted]; }
        if (b->untold) { if (!finished(b->sheet)) return 3; b->untold = false; return 4; }
        // Only the images that are on it: a camera's picture somewhere else is no reason to paint again.
        uint32_t about[4] = { w, hh, 0, 0 };
        for (uint64_t i = 0; i < idn; i++) if ((uint32_t)p[i * STRIDE] == IMAGE && ids[i] && ids[i] <= f->pictures.count) { FacePicture *q = f->pictures[ids[i] - 1]; about[2] = about[2] * 31 + q->stamp; about[3] = about[3] * 7 + (uint32_t)atomic_load(&q->state); }
        NSMutableData *want = [NSMutableData dataWithCapacity:sizeof about + pn * 4 + idn * 4];
        [want appendBytes:about length:sizeof about];
        [want appendBytes:p length:pn * 4]; [want appendBytes:ids length:idn * 4];
        if ([want isEqualToData:b->last]) return 1;
        if (!target) return 2;
        if (f->aside.width < w || f->aside.height < hh)
            f->aside = sheet(f->device, MTLPixelFormatBGRA8Unorm_sRGB, MAX(w, f->aside.width), MAX(hh, f->aside.height), MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, MTLStorageModePrivate, 1, false);
        if (!f->aside) return fail(@"there is no memory left for the interface");
        b->sheet->work = paint(f, b->sheet, f->aside, w, hh, false, p, ids, idn, NULL, NULL, 0, (__bridge id<MTLTexture>)(void *)(uintptr_t)target);
        b->last = want;
        if (!wait) { b->untold = true; return 3; }
        [b->sheet->work waitUntilCompleted];
        if (b->sheet->work.status != MTLCommandBufferStatusCompleted) return fail(b->sheet->work.error.localizedDescription ?: @"the graphics card refused");
        return 4;
    }
}
