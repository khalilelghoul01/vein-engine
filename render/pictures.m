#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#include <stdlib.h>
#include "pictures.h"

float picture_half(uint16_t half) { __fp16 x; __builtin_memcpy(&x, &half, 2); return x; }

uint16_t *picture_light(const uint8_t *file, size_t n, uint32_t most, uint32_t *w, uint32_t *h) { @autoreleasepool {
    CFDataRef data = CFDataCreateWithBytesNoCopy(NULL, file, (CFIndex)n, kCFAllocatorNull);
    CGImageSourceRef from = data ? CGImageSourceCreateWithData(data, NULL) : NULL;
    CGImageRef image = from ? CGImageSourceCreateImageAtIndex(from, 0, (__bridge CFDictionaryRef)@{ (id)kCGImageSourceShouldAllowFloat: @YES }) : NULL;
    uint16_t *out = NULL;
    if (image && CGImageGetWidth(image) >= 4 && CGImageGetHeight(image) >= 4 && CGImageGetWidth(image) <= 32768 && CGImageGetHeight(image) <= 32768) {
        const size_t iw = CGImageGetWidth(image), ih = CGImageGetHeight(image);
        *w = (uint32_t)(iw > most ? most : iw);
        *h = (uint32_t)(iw > most ? (ih * most + iw / 2) / iw : ih);
        if ((out = calloc((size_t)*w * *h, 8))) {
            CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearSRGB);
            CGContextRef c = CGBitmapContextCreate(out, *w, *h, 16, (size_t)*w * 8, space, kCGImageAlphaPremultipliedLast | kCGBitmapFloatComponents | kCGBitmapByteOrder16Little);
            if (c) {
                CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
                CGContextSetBlendMode(c, kCGBlendModeCopy);
                CGContextDrawImage(c, CGRectMake(0, 0, *w, *h), image);
                CGContextRelease(c);
            } else { free(out); out = NULL; }
            CGColorSpaceRelease(space);
        }
    }
    if (image) CGImageRelease(image);
    if (from) CFRelease(from);
    if (data) CFRelease(data);
    return out;
} }
