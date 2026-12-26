#define _DARWIN_C_SOURCE                                      /* for how eagerly a thread runs, which is Apple's own */
/* How long the graphics card has worked for this program alone. macOS counts that for every program, so that it can be told from what others do at
   the same time: how long a picture took by the clock says little while they are busy. Elsewhere it is 0, which means: not known. */
#include <stdbool.h>
#include <stdint.h>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* What `user`, one program's line to the card, has used so far, in nanoseconds. -1: it is not ours. */
static int64_t used_by(io_registry_entry_t user, const char *me) {
    char who[64] = "";
    int64_t sum = -1;
    CFTypeRef name = IORegistryEntryCreateCFProperty(user, CFSTR("IOUserClientCreator"), NULL, 0);
    if (name && CFGetTypeID(name) == CFStringGetTypeID()) CFStringGetCString(name, who, sizeof who, kCFStringEncodingUTF8);
    if (name) CFRelease(name);
    if (strncmp(who, me, strlen(me))) return sum;
    CFTypeRef uses = IORegistryEntryCreateCFProperty(user, CFSTR("AppUsage"), NULL, 0);
    sum = 0;
    if (uses && CFGetTypeID(uses) == CFArrayGetTypeID()) for (CFIndex k = 0; k < CFArrayGetCount(uses); k++) {
        CFTypeRef one = CFArrayGetValueAtIndex(uses, k), time = CFGetTypeID(one) == CFDictionaryGetTypeID() ? CFDictionaryGetValue(one, CFSTR("accumulatedGPUTime")) : NULL;
        int64_t ns = 0;
        if (time && CFGetTypeID(time) == CFNumberGetTypeID() && CFNumberGetValue(time, kCFNumberSInt64Type, &ns)) sum += ns;
    }
    if (uses) CFRelease(uses);
    return sum;
}
/* In nanoseconds, since the program began. For measuring, not for every picture: asking takes the processor a while. */
uint64_t render_worked(void) {
    char me[32];
    uint64_t sum = 0;
    io_iterator_t cards, users;
    snprintf(me, sizeof me, "pid %d,", getpid());
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &cards)) return 0;
    for (io_registry_entry_t card; (card = IOIteratorNext(cards)); IOObjectRelease(card)) {
        if (IORegistryEntryGetChildIterator(card, kIOServicePlane, &users)) continue;
        for (io_registry_entry_t user; (user = IOIteratorNext(users)); IOObjectRelease(user)) { const int64_t ns = used_by(user, me); if (ns > 0) sum += (uint64_t)ns; }
        IOObjectRelease(users);
    }
    IOObjectRelease(cards);
    return sum;
}
#else
uint64_t render_worked(void) { return 0; }
#endif

/* The compiler for shaders is a program of its own and works for a thread as eagerly as that one is allowed to run. A new thread is not allowed much. */
void render_hurry(bool much) {
#ifdef __APPLE__
    pthread_set_qos_class_self_np(much ? QOS_CLASS_USER_INTERACTIVE : QOS_CLASS_USER_INITIATED, 0);
#else
    (void)much;
#endif
}
