#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#include <unistd.h>
#include "surface.h"

void *surface_over(void *memory, size_t bytes, uint32_t w, uint32_t h, uint32_t row, void (*unused)(void *user), void *user) {
    /* On a Mac with one graphics chip this is the device that SDL and the window use too. The window checks that again. */
    static id<MTLDevice> device;
    if (!device) device = MTLCreateSystemDefaultDevice();
    size_t page = (size_t)getpagesize();
    if (!device || !device.hasUnifiedMemory || (uintptr_t)memory % page || row % SURFACE_ROW || (size_t)row * h * 4 > bytes) return NULL;
    id<MTLTexture> t = nil;
    @autoreleasepool {
        id<MTLBuffer> b = [device newBufferWithBytesNoCopy:memory length:bytes / page * page options:MTLResourceStorageModeShared deallocator:^(void *p, NSUInteger n) { (void)p; (void)n; unused(user); }];
        if (b && b.length >= (size_t)row * h * 4) {
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm_sRGB width:w height:h mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModeShared;
            if ((size_t)row * 4 % [device minimumLinearTextureAlignmentForPixelFormat:d.pixelFormat] == 0) t = [b newTextureWithDescriptor:d offset:0 bytesPerRow:(NSUInteger)row * 4];
        }
        [b release];                                         /* the texture keeps it */
    }
    return t;
}
void surface_free(void *texture) { [(id<MTLTexture>)texture release]; }

float screen_rate(void) {
    if (!NSThread.isMainThread) return 0;
    @autoreleasepool {
        NSScreen *at = NSApp.keyWindow.screen ? NSApp.keyWindow.screen : NSScreen.mainScreen;
        if (@available(macOS 12.0, *)) return at ? (float)at.maximumFramesPerSecond : 0;
    }
    return 0;
}
