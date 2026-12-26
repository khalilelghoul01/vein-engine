#import <Metal/Metal.h>
#include <string.h>
#include "custom.h"

char *custom_wrong(const char *code) {
    char *wrong = NULL;
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        NSError *error = nil;
        id<MTLLibrary> made = [device newLibraryWithSource:@(code) options:nil error:&error];
        if (!made) wrong = strdup(error ? error.localizedDescription.UTF8String : "it cannot be compiled");
        [made release];
        [device release];
    }
    return wrong;
}
