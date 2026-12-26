// Words into lines. What was laid out once is kept, so that asking again for the same words costs next to nothing.
// Everything here belongs to one thread, the one that draws.
#import <AppKit/AppKit.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "letters.h"

enum { HEAVY = 3, FIGURES = 4 };                                    // style: weight 0 to 3, and figures that are all equally wide
enum { SLOTS = 4096, KEPT = 1500 };

typedef struct { uint64_t hash; uint32_t id; uint32_t used; Words w; uint8_t *key; uint32_t key_n; } Entry;
static Entry *entries[SLOTS], *by_number[SLOTS * 2];
static uint32_t turn, filled, named;

typedef struct { CTFontRef font; bool colors; } Font;
static Font *fonts;
static uint32_t fonts_n, fonts_room;

static uint16_t number_of(CTFontRef f) {
    for (uint32_t i = 0; i < fonts_n; i++) if (fonts[i].font == f || CFEqual(fonts[i].font, f)) return (uint16_t)i;
    if (fonts_n == fonts_room) { fonts_room = fonts_room ? fonts_room * 2 : 32; fonts = realloc(fonts, fonts_room * sizeof *fonts); }
    fonts[fonts_n] = (Font){ (CTFontRef)CFRetain(f), (CTFontGetSymbolicTraits(f) & kCTFontTraitColorGlyphs) != 0 };
    return (uint16_t)fonts_n++;
}
CTFontRef font_at(uint16_t n, bool *colors) { if (n >= fonts_n) return NULL; if (colors) *colors = fonts[n].colors; return fonts[n].font; }

// The round letters of the system: friendly, and easy to read from far away.
static NSFont *system_font(uint32_t style, CGFloat size) {
    static NSMutableDictionary<NSNumber *, NSFont *> *known;
    if (!known) known = [NSMutableDictionary new];
    NSNumber *key = @((uint64_t)(size * 4) << 8 | style);
    NSFont *f = known[key];
    if (f) return f;
    static const CGFloat weights[4] = { 0.0, 0.23, 0.3, 0.4 };      // regular, medium, semibold, bold
    f = [NSFont systemFontOfSize:size weight:weights[style & HEAVY]];
    NSFontDescriptor *d = [f.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignRounded] ?: f.fontDescriptor;
    if (style & FIGURES) d = [d fontDescriptorByAddingAttributes:@{ NSFontFeatureSettingsAttribute: @[@{ NSFontFeatureTypeIdentifierKey: @(kNumberSpacingType), NSFontFeatureSelectorIdentifierKey: @(kMonospacedNumbersSelector) }] }];
    f = [NSFont fontWithDescriptor:d size:size] ?: f;
    if (known.count > 400) [known removeAllObjects];
    known[key] = f;
    return f;
}

static CFIndex break_after(CTTypesetterRef t, CFIndex from, double wide) {
    CFIndex n = CTTypesetterSuggestLineBreak(t, from, wide);
    return n > 0 ? n : 1;
}
// `cuts` counts the words that had to be cut in two.
static uint32_t lines_at(CTTypesetterRef t, NSString *text, double wide, uint32_t *cuts) {
    uint32_t n = 0;
    NSCharacterSet *letters = [NSCharacterSet alphanumericCharacterSet];
    CFIndex to = (CFIndex)text.length;
    *cuts = 0;
    for (CFIndex at = 0; at < to; n++) {
        at += break_after(t, at, wide);
        if (at >= to) continue;
        // Chinese and Japanese go on in the next line anywhere.
        unichar a = [text characterAtIndex:(NSUInteger)at - 1], b = [text characterAtIndex:(NSUInteger)at];
        if (a < 0x2E80 && b < 0x2E80 && [letters characterIsMember:a] && [letters characterIsMember:b]) *cuts += 1;
    }
    return n;
}

static void lay(Entry *e, NSString *text, float cap, uint32_t style, float wide, float align) {
    // The size of a font is not the height of its capitals: that is measured here once per size.
    CGFloat part = CTFontGetCapHeight((__bridge CTFontRef)system_font(style, 100)) / 100.0;
    CGFloat size = MAX(1.0, round(cap / part * 4.0) / 4.0);
    NSFont *font = system_font(style, size);
    NSAttributedString *s = [[NSAttributedString alloc] initWithString:text attributes:@{ NSFontAttributeName: font }];
    CTTypesetterRef t = CTTypesetterCreateWithAttributedString((__bridge CFAttributedStringRef)s);
    Words *w = &e->w;
    w->cap = cap; w->size = (float)size;
    CFIndex all = (CFIndex)text.length;
    // Where each letter, as people count them, begins.
    uint32_t *rank = calloc((size_t)all + 1, sizeof *rank);
    __block uint32_t count = 0;
    [text enumerateSubstringsInRange:NSMakeRange(0, text.length) options:NSStringEnumerationByComposedCharacterSequences usingBlock:^(NSString *x, NSRange r, NSRange y, BOOL *stop) {
        (void)x; (void)y; (void)stop;
        for (NSUInteger i = r.location; i < NSMaxRange(r); i++) rank[i] = count;
        count++;
    }];
    w->count = count;
    double room = wide > 0 ? wide : 1e7;
    uint32_t cuts, now;
    uint32_t lines = lines_at(t, text, room, &cuts);
    if (wide > 0 && lines > 1 && lines < 7 && align != 0) {
        // Lines of about the same length look better in the middle than one long and one short.
        double low = wide / lines * 0.6, high = wide;
        for (int k = 0; k < 9; k++) { double mid = (low + high) / 2; if (lines_at(t, text, mid, &now) <= lines && now <= cuts) high = mid; else low = mid; }
        room = high;
    }
    float lead = (float)round(size * 1.34);
    uint32_t n = 0, room_n = (uint32_t)all + 8;
    Letter *out = malloc(room_n * sizeof *out);
    float *wides = calloc(lines + 1, sizeof *wides);
    uint32_t *first = calloc(lines + 2, sizeof *first);
    uint32_t line = 0;
    for (CFIndex at = 0; at < all && line < lines; line++) {
        CFIndex len = break_after(t, at, room);
        CTLineRef l = CTTypesetterCreateLine(t, CFRangeMake(at, len));
        float width = (float)(CTLineGetTypographicBounds(l, NULL, NULL, NULL) - CTLineGetTrailingWhitespaceWidth(l));
        wides[line] = width;
        first[line] = n;
        if (width > w->w) w->w = width;
        for (id item in (__bridge NSArray *)CTLineGetGlyphRuns(l)) {
            CTRunRef run = (__bridge CTRunRef)item;
            CFIndex g = CTRunGetGlyphCount(run);
            CTFontRef used = CFDictionaryGetValue(CTRunGetAttributes(run), kCTFontAttributeName);
            if (!used || g <= 0) continue;
            uint16_t number = number_of(used);
            while (n + g > room_n) { room_n *= 2; out = realloc(out, room_n * sizeof *out); }
            CGGlyph *ids = malloc((size_t)g * sizeof *ids);
            CGPoint *places = malloc((size_t)g * sizeof *places);
            CFIndex *from = malloc((size_t)g * sizeof *from);
            CTRunGetGlyphs(run, CFRangeMake(0, 0), ids);
            CTRunGetPositions(run, CFRangeMake(0, 0), places);
            CTRunGetStringIndices(run, CFRangeMake(0, 0), from);
            for (CFIndex k = 0; k < g; k++) {
                if (from[k] < all && [[NSCharacterSet whitespaceAndNewlineCharacterSet] characterIsMember:[text characterAtIndex:(NSUInteger)from[k]]]) continue;
                out[n++] = (Letter){ number, ids[k], (float)places[k].x, cap + (float)line * lead - (float)places[k].y, (float)rank[MIN(from[k], all)] };
            }
            free(ids); free(places); free(from);
        }
        CFRelease(l);
        at += len;
    }
    first[line] = n;
    for (uint32_t k = 0; k < line; k++) {
        float by = roundf((w->w - wides[k]) * align);
        for (uint32_t i = first[k]; i < first[k + 1]; i++) out[i].x += by;
    }
    free(wides); free(first); free(rank);
    w->all = out; w->n = n; w->lines = line;
    w->h = line ? cap + (float)(line - 1) * lead : 0;
    CFRelease(t);
}

static void forget(uint32_t slot) { Entry *e = entries[slot]; by_number[e->id % (SLOTS * 2)] = NULL; free(e->w.all); free(e->key); free(e); entries[slot] = NULL; filled--; }

static void clear_out(void) {
    // Half of them go: the ones that nobody asked for longest.
    uint32_t oldest = turn;
    for (uint32_t i = 0; i < SLOTS; i++) if (entries[i] && entries[i]->used < oldest) oldest = entries[i]->used;
    uint32_t line = oldest + (turn - oldest) / 2;
    Entry *left[SLOTS]; uint32_t n = 0;
    for (uint32_t i = 0; i < SLOTS; i++) {
        if (!entries[i]) continue;
        if (entries[i]->used <= line && entries[i]->used != turn) forget(i); else { left[n++] = entries[i]; entries[i] = NULL; }
    }
    for (uint32_t k = 0; k < n; k++) { uint32_t i = (uint32_t)left[k]->hash % SLOTS; while (entries[i]) i = (i + 1) % SLOTS; entries[i] = left[k]; }
}

const Words *words_of(uint32_t id) {
    Entry *e = by_number[id % (SLOTS * 2)];
    return e && e->id == id ? &e->w : NULL;
}

// A new picture is being laid out: what was not asked for since the last ones may be forgotten.
void face_turn(void) { turn++; if (filled > KEPT) clear_out(); }

// Lays out words and returns their number. `cap`: height of a capital in pixels. `wide`: where lines end, 0 is one line. `align`: 0 left, 0.5 middle, 1 right.
// `out`: width, height, lines, letters.
uint32_t face_words(const uint8_t *text, uint64_t n, float cap, uint32_t style, float wide, float align, float *out, uint64_t outn) {
    if (outn < 4) return 0;
    for (int i = 0; i < 4; i++) out[i] = 0;
    if (!(cap > 0) || n > 20000) return 0;
    cap = roundf(cap * 4) / 4; wide = ceilf(wide);
    struct { float cap, wide, align; uint32_t style; } about = { cap, wide, align, style };
    uint64_t hash = 1469598103934665603ull;
    for (uint64_t i = 0; i < n; i++) hash = (hash ^ text[i]) * 1099511628211ull;
    for (size_t i = 0; i < sizeof about; i++) hash = (hash ^ ((uint8_t *)&about)[i]) * 1099511628211ull;
    uint32_t slot = (uint32_t)hash % SLOTS;
    uint32_t key_n = (uint32_t)n + sizeof about;
    for (; entries[slot]; slot = (slot + 1) % SLOTS) {
        Entry *e = entries[slot];
        if (e->hash == hash && e->key_n == key_n && !memcmp(e->key, &about, sizeof about) && !memcmp(e->key + sizeof about, text, n)) break;
    }
    Entry *e = entries[slot];
    if (!e) @autoreleasepool {
        if (filled >= SLOTS - 64) return 0;
        NSString *s = [[NSString alloc] initWithBytes:text length:n encoding:NSUTF8StringEncoding];
        if (!s) return 0;
        e = calloc(1, sizeof *e);
        do named++; while (!named || by_number[named % (SLOTS * 2)]);
        by_number[named % (SLOTS * 2)] = e;
        e->hash = hash; e->id = named; e->key_n = key_n; e->key = malloc(key_n);
        memcpy(e->key, &about, sizeof about); if (n) memcpy(e->key + sizeof about, text, n);
        lay(e, s, cap, style, wide, align);
        entries[slot] = e; filled++;
    }
    e->used = turn;
    out[0] = e->w.w; out[1] = e->w.h; out[2] = (float)e->w.lines; out[3] = (float)e->w.count;
    return e->id;
}
