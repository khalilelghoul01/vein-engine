// Gamepads: what the system calls an extended gamepad, which is every one with two sticks, whoever made it.
#import <AppKit/AppKit.h>
#import <GameController/GameController.h>
#include <stdint.h>

enum { A = 1, B = 2, X = 4, Y = 8, LEFT_SHOULDER = 16, RIGHT_SHOULDER = 32, LEFT_STICK = 64, RIGHT_STICK = 128, D_UP = 256, D_DOWN = 512, D_LEFT = 1024, D_RIGHT = 2048, MENU = 4096, OPTIONS = 8192 };
enum { THERE = 1u << 31 };

// Whoever was there first stays the first, also when the other one is unplugged and comes back.
static GCController *places[2];
// What is printed on the buttons below, on the right, on the left and above.
static uint32_t signs[2][4];
static int watching;

// The system names a picture for every button, such as "x.circle" or "square.circle". That also follows what the person changed in the settings.
static uint32_t sign_of(GCControllerButtonInput *b, uint32_t or) {
    if (@available(macOS 11.0, *)) {
        NSString *s = [b.sfSymbolsName componentsSeparatedByString:@"."].firstObject;
        if ([s isEqualToString:@"xmark"]) return 0x2715;
        if ([s isEqualToString:@"circle"]) return 0x25CB;
        if ([s isEqualToString:@"square"]) return 0x25A1;
        if ([s isEqualToString:@"triangle"]) return 0x25B3;
        if (s.length == 1 && [s characterAtIndex:0] >= 'a' && [s characterAtIndex:0] <= 'z') return [s characterAtIndex:0] - 32;
    }
    return or;
}

static void sort_out(void) {
    NSArray<GCController *> *all = GCController.controllers;
    for (int i = 0; i < 2; i++) if (places[i] && ![all containsObject:places[i]]) places[i] = nil;
    for (GCController *c in all) {
        if (!c.extendedGamepad || c == places[0] || c == places[1]) continue;
        for (int i = 0; i < 2; i++) {
            if (places[i]) continue;
            places[i] = c;
            c.playerIndex = (GCControllerPlayerIndex)i;                          // lights the lamp with that number
            // These two would open things of the system in the middle of a game.
            if (@available(macOS 11.0, *)) {
                c.extendedGamepad.buttonMenu.preferredSystemGestureState = GCSystemGestureStateDisabled;
                c.extendedGamepad.buttonOptions.preferredSystemGestureState = GCSystemGestureStateDisabled;
            }
            break;
        }
    }
    for (int i = 0; i < 2; i++) {
        GCExtendedGamepad *g = places[i].extendedGamepad;
        signs[i][0] = sign_of(g.buttonA, 'A'); signs[i][1] = sign_of(g.buttonB, 'B'); signs[i][2] = sign_of(g.buttonX, 'X'); signs[i][3] = sign_of(g.buttonY, 'Y');
    }
}

// On the window's thread. Asks nobody for anything: a gamepad needs no permission.
void pad_sticks_open(void) {
    if (watching || !NSApp) return;
    watching = 1;
    NSNotificationCenter *c = NSNotificationCenter.defaultCenter;
    [c addObserverForName:GCControllerDidConnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *n) { (void)n; sort_out(); }];
    [c addObserverForName:GCControllerDidDisconnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *n) { (void)n; sort_out(); }];
    if (@available(macOS 13.0, *)) [c addObserverForName:GCControllerUserCustomizationsDidChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *n) { (void)n; sort_out(); }];
    sort_out();
}

// The letter or the sign on one of the four buttons, as a character.
uint32_t pad_sign(uint32_t n, uint32_t button) { return n < 2 && button < 4 ? signs[n][button] : 0; }

// Left stick right and up, right stick right and up, left and right trigger. Answers which buttons are down, or 0 when there is none at this place.
uint32_t pad_stick(uint32_t n, float *out, uint64_t count) {
    for (uint64_t i = 0; i < count; i++) out[i] = 0;
    if (n > 1 || count < 6 || !places[n]) return 0;
    GCExtendedGamepad *g = places[n].extendedGamepad;
    if (!g) return 0;
    uint32_t k = THERE;
    if (!NSApp.active) return k;                                                 // in front of another app it is not for the game
    out[0] = g.leftThumbstick.xAxis.value; out[1] = g.leftThumbstick.yAxis.value;
    out[2] = g.rightThumbstick.xAxis.value; out[3] = g.rightThumbstick.yAxis.value;
    out[4] = g.leftTrigger.value; out[5] = g.rightTrigger.value;
    if (g.buttonA.pressed) k |= A;
    if (g.buttonB.pressed) k |= B;
    if (g.buttonX.pressed) k |= X;
    if (g.buttonY.pressed) k |= Y;
    if (g.leftShoulder.pressed) k |= LEFT_SHOULDER;
    if (g.rightShoulder.pressed) k |= RIGHT_SHOULDER;
    if (g.leftThumbstickButton.pressed) k |= LEFT_STICK;
    if (g.rightThumbstickButton.pressed) k |= RIGHT_STICK;
    if (g.dpad.up.pressed) k |= D_UP;
    if (g.dpad.down.pressed) k |= D_DOWN;
    if (g.dpad.left.pressed) k |= D_LEFT;
    if (g.dpad.right.pressed) k |= D_RIGHT;
    if (g.buttonMenu.pressed) k |= MENU;
    if (g.buttonOptions.pressed) k |= OPTIONS;
    return k;
}
