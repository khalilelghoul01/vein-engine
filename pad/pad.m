// Keys and mouse for playing. The interface library tells which letter was typed; a game needs which key is down, by its place
// on the keyboard, and how far the mouse moved, also when the pointer stands still.
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <objc/runtime.h>
#include <stdint.h>
#include <string.h>

enum { FORWARD = 1, BACK = 2, LEFT = 4, RIGHT = 8, JUMP = 16, RUN = 32, UP = 64, DOWN = 128, OK = 256, SHOOT = 512 };

static uint32_t held;
static uint32_t letters;                                                        // bit 0 is A, by their places on an American keyboard
static double moved_x, moved_y;
static int eating, holding, placed;
static int typing;
static uint8_t typed[256];                                                      // UTF-8, only while a field of the game asks for it
static uint64_t typed_count;
static UInt32 dead_key;

// Which places on the keyboard do what: forward, back, left, right, jump, use, run. A person can change them. The arrows and Enter stay.
enum { DEEDS = 7, SHIFT_KEY = 56 };
static const uint32_t deeds[DEEDS] = { FORWARD, BACK, LEFT, RIGHT, JUMP, UP, RUN };
static uint32_t mine[DEEDS] = { 13, 1, 0, 2, 49, 14, SHIFT_KEY };
static int catching;                                                            // the next key is for `pad_caught` and nobody else
static uint32_t caught;

static uint32_t bit_of(unsigned short code) {
    for (int i = 0; i < DEEDS; i++) if (mine[i] == code) return deeds[i];
    switch (code) {
        case 126: return FORWARD;
        case 125: return BACK;
        case 123: return LEFT;
        case 124: return RIGHT;
        case 12: return DOWN;
        case 36: case 76: return OK;                                             // Return and Enter
        default: return 0;
    }
}
// Shift, Control and Option tell only that something about them changed: the left and the right one are the same key here.
static uint32_t with_of(unsigned short code) { return code == 60 ? SHIFT_KEY : code == 62 ? 59 : code == 61 ? 58 : code; }
static NSEventModifierFlags flag_of(uint32_t code) { return code == SHIFT_KEY ? NSEventModifierFlagShift : code == 59 ? NSEventModifierFlagControl : code == 58 ? NSEventModifierFlagOption : 0; }

// The places of A to Z.
static const unsigned char places[26] = { 0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6 };
static uint32_t letter_of(unsigned short code) { for (int i = 0; i < 26; i++) if (places[i] == code) return 1u << i; return 0; }

// What a key writes, with Shift, Option and the marks that wait for their letter. 8 takes the last letter away, 10 is Enter.
static void write_key(NSEvent *e) {
    unsigned short code = e.keyCode;
    NSString *text = nil;
    if (code == 51) text = @"\x08";
    else if (code == 36 || code == 76) text = @"\n";
    else {
        TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
        CFDataRef data = source ? TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData) : NULL;
        if (data) {
            NSEventModifierFlags f = e.modifierFlags;
            UInt32 with = (f & NSEventModifierFlagShift ? 2 : 0) | (f & NSEventModifierFlagCapsLock ? 4 : 0) | (f & NSEventModifierFlagOption ? 8 : 0);
            UniChar out[8];
            UniCharCount n = 0;
            if (!UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(data), code, kUCKeyActionDown, with, LMGetKbdType(), 0, &dead_key, 8, &n, out) && n) text = [NSString stringWithCharacters:out length:n];
        } else text = e.characters;
        if (source) CFRelease(source);
        // Arrows, Tab and their like write nothing.
        if (text.length && ([text characterAtIndex:0] < 32 || [text characterAtIndex:0] == 127 || ([text characterAtIndex:0] >= 0xF700 && [text characterAtIndex:0] < 0xF900))) text = nil;
    }
    const char *bytes = text.UTF8String;
    uint64_t n = bytes ? strlen(bytes) : 0;
    if (n && typed_count + n <= sizeof typed) { memcpy(typed + typed_count, bytes, n); typed_count += n; }
}

// Hears one event, and says whether it goes on to the window.
static BOOL hear(NSEvent *e) {
    switch (e.type) {
        case NSEventTypeKeyDown:
            if (e.modifierFlags & NSEventModifierFlagCommand) return YES;       // Cmd and a key is for the window
            if (e.modifierFlags & NSEventModifierFlagOption && (e.keyCode == 36 || e.keyCode == 76)) return YES;   // so is Enter with Option: full screen
            if (catching) { if (!e.isARepeat) { caught = e.keyCode + 1u; catching = 0; } return NO; }
            if (typing && e.keyCode != 53) { write_key(e); return NO; }
            held |= bit_of(e.keyCode);
            letters |= letter_of(e.keyCode);
            return !eating || e.keyCode == 53;                                  // so is Escape
        case NSEventTypeKeyUp: held &= ~bit_of(e.keyCode); letters &= ~letter_of(e.keyCode); return YES;
        case NSEventTypeFlagsChanged:
            if (catching && e.modifierFlags & flag_of(with_of(e.keyCode))) { caught = with_of(e.keyCode) + 1u; catching = 0; return YES; }
            for (int i = 0; i < DEEDS; i++) if (flag_of(mine[i])) { if (e.modifierFlags & flag_of(mine[i])) held |= deeds[i]; else held &= ~deeds[i]; }
            if (e.modifierFlags & NSEventModifierFlagCommand) { held &= RUN; letters = 0; }   // the system keeps back the letting go of keys pressed with Cmd
            return YES;
        case NSEventTypeLeftMouseDown: held |= SHOOT; return YES;
        case NSEventTypeLeftMouseUp: held &= ~(uint32_t)SHOOT; return YES;
        case NSEventTypeMouseMoved: case NSEventTypeLeftMouseDragged: case NSEventTypeRightMouseDragged: case NSEventTypeOtherMouseDragged:
            if (placed && e.type == NSEventTypeMouseMoved) { placed = 0; return YES; }   // the window hears once that the pointer stands in the middle now
            moved_x += e.deltaX; moved_y += e.deltaY;
            return !holding;
        default: return YES;
    }
}

// Where events leave the queue, and not a monitor of AppKit: that one hears only what is sent on with sendEvent:, and the interface library keeps keys and mouse for itself.
typedef NSEvent *(*Next)(id, SEL, NSEventMask, NSDate *, NSRunLoopMode, BOOL);
static Next usual;
static NSEvent *next_heard(id app, SEL how, NSEventMask mask, NSDate *until, NSRunLoopMode mode, BOOL take) {
    NSEvent *e = usual(app, how, mask, until, mode, take);
    while (e && take && [mode isEqualToString:NSDefaultRunLoopMode] && !hear(e)) e = usual(app, how, mask, NSDate.distantPast, mode, take);
    return e;
}
void pad_open(void) {
    if (usual || !NSApp) return;
    Method m = class_getInstanceMethod([NSApp class], @selector(nextEventMatchingMask:untilDate:inMode:dequeue:));
    usual = (Next)method_getImplementation(m);
    method_setImplementation(m, (IMP)next_heard);
}

// Does what the interface library does with a key that somebody presses, for the test: 1 it was heard, 2 the window got it as well.
uint32_t pad_try(uint32_t code) {
    [NSApplication sharedApplication];
    pad_open();
    held = letters = 0;
    [NSApp postEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:@"z" charactersIgnoringModifiers:@"z" isARepeat:NO keyCode:(unsigned short)code] atStart:NO];
    NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskKeyDown untilDate:[NSDate dateWithTimeIntervalSinceNow:0.2] inMode:NSDefaultRunLoopMode dequeue:YES];
    return (held || letters ? 1 : 0) | (e ? 2 : 0);
}

// Where the pointer waits while it is held, in parts of the window from the left and from the top. Else it would stay on the button that began the game, and a click would end it.
static double rest_x = 0.5, rest_y = 0.5;
void pad_rest(float x, float y) { rest_x = x; rest_y = y; }
static void put_pointer(void) {
    NSView *in = NSApp.keyWindow.contentView;
    if (!in || !NSScreen.screens.count) return;
    NSRect r = [in.window convertRectToScreen:[in convertRect:in.bounds toView:nil]];
    placed = 1;
    CGWarpMouseCursorPosition(CGPointMake(NSMinX(r) + rest_x * NSWidth(r), NSMaxY(NSScreen.screens[0].frame) - NSMaxY(r) + rest_y * NSHeight(r)));
    // The system tells nobody that it moved the pointer.
    NSEvent *e = [NSEvent mouseEventWithType:NSEventTypeMouseMoved location:NSMakePoint(rest_x * NSWidth(r), (1 - rest_y) * NSHeight(r)) modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
        windowNumber:in.window.windowNumber context:nil eventNumber:0 clickCount:0 pressure:0];
    if (e) [NSApp postEvent:e atStart:YES]; else placed = 0;
}

// eat: keys do not reach the window. hold: the pointer is hidden and stands still, so that the mouse can turn without end.
void pad_mode(uint32_t eat, uint32_t hold) {
    eating = eat != 0;
    int want = hold != 0;
    if (want == holding) return;
    if (want) put_pointer();
    holding = want;
    CGAssociateMouseAndMouseCursorPosition(!want);
    if (want) [NSCursor hide]; else [NSCursor unhide];
    moved_x = moved_y = 0;
}

// The places of the keys for forward, back, left, right, jump, use and run.
void pad_keys(const uint32_t *codes, uint64_t count) {
    if (count != DEEDS) return;
    memcpy(mine, codes, sizeof mine);
    held = letters = 0;
}

// on: the next key that is pressed counts for nothing and is kept for pad_caught. Answers with the one that was, plus one, or 0.
void pad_catch(uint32_t on) { catching = on != 0; caught = 0; }
uint32_t pad_caught(void) { uint32_t k = caught; caught = 0; return k; }

// on: keys write text for a field of the game, and are down for nobody.
void pad_typing(uint32_t on) {
    if (typing == (on != 0)) return;
    typing = on != 0;
    held = letters = 0;
    dead_key = 0;
    memset(typed, 0, sizeof typed);
    typed_count = 0;
}

// What was typed since the last call. Nothing of it stays here.
uint64_t pad_typed(uint8_t *out, uint64_t count) {
    uint64_t n = typed_count <= count ? typed_count : 0;
    memcpy(out, typed, n);
    memset(typed, 0, sizeof typed);
    typed_count = 0;
    return n;
}

// The keys that are down, and how far the mouse moved since the last call: right and down, in points. Bit 31: another app is in front.
uint32_t pad_read(float *out, uint64_t count) {
    if (count >= 2) { out[0] = (float)moved_x; out[1] = (float)moved_y; }
    moved_x = moved_y = 0;
    if (NSApp && !NSApp.active) { held = letters = 0; return 1u << 31; }
    return held;
}

// The letters that are down.
uint32_t pad_letters(void) { return letters; }

// The letter that this person's keyboard has at a place, as a big letter; 0 if it is not a plain letter or sign. On the window's thread only.
uint32_t pad_letter(uint32_t code) {
    if (code >= 1000) { if (code >= 1026) return 0; code = places[code - 1000]; }   // 1000 is A, 1025 is Z
    TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
    if (!source) return 0;
    uint32_t out = 0;
    CFDataRef data = TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData);
    if (data) {
        UInt32 dead = 0;
        UniChar text[4];
        UniCharCount n = 0;
        OSStatus bad = UCKeyTranslate((const UCKeyboardLayout *)CFDataGetBytePtr(data), (UInt16)code, kUCKeyActionDisplay, 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, text);
        if (!bad && n == 1 && text[0] > 32 && text[0] < 127) out = (text[0] >= 'a' && text[0] <= 'z') ? text[0] - 32u : text[0];
    }
    CFRelease(source);
    return out;
}
