/* On a Mac the system keeps large pieces of memory that were given back, up to 2 GB of them, in case the program wants them again. An engine frees
   gigabytes while it loads and never wants them again, and the whole computer pays for it. Only a setting that is read before the program begins turns
   that off, so the program starts itself once more with it, which takes some thousandths of a second. Elsewhere `trim_heap` is enough. */
#include <stdlib.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <unistd.h>

void asset_lean(void) {
    static const char *const name = "MallocLargeCache";
    /* Whoever set it meant it, and that can be this program a moment ago. What it starts itself later need not have it. */
    if (getenv(name)) { unsetenv(name); return; }
    char path[4096];
    uint32_t room = sizeof path;
    if (_NSGetExecutablePath(path, &room) != 0 || setenv(name, "0", 1) != 0) return;
    execv(path, *_NSGetArgv());
    unsetenv(name);
}
#else
void asset_lean(void) {}
#endif
