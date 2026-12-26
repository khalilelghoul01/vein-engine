/* Words for the world: CoreText puts them into a line, and each letter lies once on one large sheet, as distances to its edge instead of as a picture. So the same letter is sharp
   close by and far away. Everything here belongs to the thread that draws. */
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#include <stdlib.h>
#include <string.h>
#include "letters.h"

/* A capital letter is CAP pixels high on the sheet, and the distances reach REACH pixels to both sides. FINE: so many times finer it is drawn for measuring them. */
enum { CAP = 64, REACH = 8, FINE = 3 };

typedef struct { CTFontRef font; CGGlyph glyph; uint16_t x, y, w, h; float left, top; } Cut;
static Cut *cuts;
static uint32_t cuts_n, cuts_room;
static uint8_t *sheet;
static uint32_t version, shelf_x, shelf_y, shelf_h;
static bool full;

const uint8_t *letters_sheet(uint32_t *now, uint32_t *reach) { *now = version; *reach = REACH * 2; return sheet; }

/* The squared distance to the nearest place where `f` is 0, along one line. After "Distance Transforms of Sampled Functions", Felzenszwalb and Huttenlocher. */
static void along(float *f, int n, int step, float *d, int *v, float *z) {
    int k = 0;
    v[0] = 0; z[0] = -1e20f; z[1] = 1e20f;
    for (int q = 1; q < n; q++) {
        float s;
        for (;;) {
            const int p = v[k];
            s = ((f[q * step] + (float)q * (float)q) - (f[p * step] + (float)p * (float)p)) / (2.0f * (float)(q - p));
            if (s > z[k] || k == 0) break;
            k--;
        }
        if (s <= z[k]) k = -1;
        k++;
        v[k] = q; z[k] = k == 0 ? -1e20f : s; z[k + 1] = 1e20f;
    }
    k = 0;
    for (int q = 0; q < n; q++) { while (z[k + 1] < (float)q) k++; d[q] = (float)(q - v[k]) * (float)(q - v[k]) + f[v[k] * step]; }
    for (int q = 0; q < n; q++) f[q * step] = d[q];
}
static void distances(float *f, int w, int h) {
    const int most = w > h ? w : h;
    float *d = malloc((size_t)most * sizeof *d), *z = malloc((size_t)(most + 1) * sizeof *z);
    int *v = malloc((size_t)most * sizeof *v);
    for (int x = 0; x < w; x++) along(f + x, h, w, d, v, z);
    for (int y = 0; y < h; y++) along(f + y * w, w, 1, d, v, z);
    free(d); free(z); free(v);
}

static const Cut *cut_of(CTFontRef font, CGGlyph glyph) {
    for (uint32_t k = 0; k < cuts_n; k++) if (cuts[k].glyph == glyph && (cuts[k].font == font || CFEqual(cuts[k].font, font))) return &cuts[k];
    CGRect box = CGRectZero;
    CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationDefault, &glyph, &box, 1);
    Cut c = { .font = (CTFontRef)CFRetain(font), .glyph = glyph };
    if (box.size.width > 0 && box.size.height > 0) {
        const int left = (int)floor(box.origin.x) - REACH, low = (int)floor(box.origin.y) - REACH;
        const int w = (int)ceil(box.origin.x + box.size.width) + REACH - left, h = (int)ceil(box.origin.y + box.size.height) + REACH - low;
        if (shelf_x + (uint32_t)w > LETTERS_SIDE) { shelf_x = 0; shelf_y += shelf_h; shelf_h = 0; }
        if (w > LETTERS_SIDE || shelf_y + (uint32_t)h > LETTERS_SIDE) full = true;
        else {
            const int fw = w * FINE, fh = h * FINE;
            uint8_t *ink = calloc((size_t)fw, (size_t)fh);
            CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
            CGContextRef g = CGBitmapContextCreate(ink, (size_t)fw, (size_t)fh, 8, (size_t)fw, gray, (CGBitmapInfo)kCGImageAlphaNone);
            CGColorSpaceRelease(gray);
            CGContextSetGrayFillColor(g, 1, 1);
            CGContextScaleCTM(g, FINE, FINE);
            const CGPoint at = { -left, -low };
            CTFontDrawGlyphs(font, &glyph, &at, 1, g);
            CGContextRelease(g);
            /* Outside and inside each on their own. A pixel that is half covered lies on the edge itself. */
            float *out = malloc((size_t)fw * (size_t)fh * sizeof *out), *in = malloc((size_t)fw * (size_t)fh * sizeof *in);
            for (int k = 0; k < fw * fh; k++) {
                const float a = (float)ink[k] / 255;
                out[k] = a >= 1 ? 0 : a <= 0 ? 1e10f : (a < 0.5f ? (0.5f - a) * (0.5f - a) : 0);
                in[k] = a <= 0 ? 0 : a >= 1 ? 1e10f : (a > 0.5f ? (a - 0.5f) * (a - 0.5f) : 0);
            }
            distances(out, fw, fh); distances(in, fw, fh);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                float sum = 0;
                for (int j = 0; j < FINE; j++) for (int i = 0; i < FINE; i++) { const int k = (y * FINE + j) * fw + x * FINE + i; sum += sqrtf(in[k]) - sqrtf(out[k]); }
                const float d = sum / (FINE * FINE) / FINE;                   /* pixels of the sheet, above 0 inside */
                const float v = 0.5f + d / (2 * REACH);
                sheet[(shelf_y + (uint32_t)y) * LETTERS_SIDE + shelf_x + (uint32_t)x] = (uint8_t)(fminf(fmaxf(v, 0), 1) * 255 + 0.5f);
            }
            free(ink); free(out); free(in);
            c.x = (uint16_t)shelf_x; c.y = (uint16_t)shelf_y; c.w = (uint16_t)w; c.h = (uint16_t)h;
            c.left = (float)left; c.top = (float)(low + h);
            shelf_x += (uint32_t)w; if ((uint32_t)h > shelf_h) shelf_h = (uint32_t)h;
            version++;
        }
    }
    if (cuts_n == cuts_room) { cuts_room = cuts_room * 2 + 64; cuts = realloc(cuts, cuts_room * sizeof *cuts); }
    cuts[cuts_n] = c;
    return &cuts[cuts_n++];
}

/* One line. `out`: how wide it is, whether it is read from the right, 1 when a letter found no room on the sheet, 0, and then for each letter left, middle of its height, width and
   height, all in heights of a capital letter from the left end of the foot of the line, and the part of the sheet: left, top, right, bottom. Answers how many letters there are;
   when they are more than `room`, call again with more. */
uint32_t render_letters(const uint8_t *text, size_t n, float *out, size_t room) {
    @autoreleasepool {
        if (room < 4) return 0;
        static NSFont *font;
        static float cap;
        if (!sheet) {
            sheet = calloc(LETTERS_SIDE, LETTERS_SIDE);
            /* The round letters of the system: friendly, and easy to read from far away. */
            NSFont *f = [NSFont systemFontOfSize:100 weight:0.3];
            NSFontDescriptor *d = [f.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignRounded] ?: f.fontDescriptor;
            /* All figures are equally wide, so that a number that counts does not shake. */
            d = [d fontDescriptorByAddingAttributes:@{ NSFontFeatureSettingsAttribute: @[@{ NSFontFeatureTypeIdentifierKey: @(kNumberSpacingType), NSFontFeatureSelectorIdentifierKey: @(kMonospacedNumbersSelector) }] }];
            f = [NSFont fontWithDescriptor:d size:100] ?: f;
            const CGFloat size = CAP / (CTFontGetCapHeight((__bridge CTFontRef)f) / 100);
            font = [[NSFont fontWithDescriptor:f.fontDescriptor size:size] ?: [NSFont systemFontOfSize:size] retain];
            cap = (float)CTFontGetCapHeight((__bridge CTFontRef)font);
        }
        out[0] = out[1] = out[2] = out[3] = 0;
        NSString *s = [[[NSString alloc] initWithBytes:text length:n encoding:NSUTF8StringEncoding] autorelease];
        if (!s.length) return 0;
        NSAttributedString *a = [[[NSAttributedString alloc] initWithString:s attributes:@{ NSFontAttributeName: font }] autorelease];
        CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)a);
        out[0] = (float)CTLineGetTypographicBounds(line, NULL, NULL, NULL) / cap;
        uint32_t made = 0;
        bool first = true;
        full = false;
        for (id item in (__bridge NSArray *)CTLineGetGlyphRuns(line)) {
            CTRunRef run = (__bridge CTRunRef)item;
            const CFIndex g = CTRunGetGlyphCount(run);
            CTFontRef used = CFDictionaryGetValue(CTRunGetAttributes(run), kCTFontAttributeName);
            if (!used || g <= 0) continue;
            /* The way of reading is that of the first letters. */
            if (first && CTRunGetStringRange(run).location == 0) { out[1] = (CTRunGetStatus(run) & kCTRunStatusRightToLeft) != 0; first = false; }
            for (CFIndex k = 0; k < g; k++) {
                CGGlyph glyph; CGPoint at;
                CTRunGetGlyphs(run, CFRangeMake(k, 1), &glyph);
                CTRunGetPositions(run, CFRangeMake(k, 1), &at);
                const Cut *c = cut_of(used, glyph);
                if (!c->w) continue;
                if (4 + (size_t)(made + 1) * 8 <= room) {
                    float *o = out + 4 + made * 8;
                    o[0] = ((float)at.x + c->left) / cap; o[1] = ((float)at.y + c->top - (float)c->h * 0.5f) / cap;
                    o[2] = (float)c->w / cap; o[3] = (float)c->h / cap;
                    o[4] = (float)c->x / LETTERS_SIDE; o[5] = (float)c->y / LETTERS_SIDE; o[6] = (float)(c->x + c->w) / LETTERS_SIDE; o[7] = (float)(c->y + c->h) / LETTERS_SIDE;
                }
                made++;
            }
        }
        out[2] = full;
        CFRelease(line);
        return made;
    }
}
