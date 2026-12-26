/* Finds a part of a pack, see pack.blood, for whoever reads a file of the project without Blood: the interface its pictures, the mixer its sounds.
   Both are stored as they are, never compressed, so a part is a piece of the file. Damage was looked for before the game began. */
#pragma once
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* 1: `path` leads into a pack, and `*file` is it, open, with the part from `*at` on, `*size` long. 0: it is a path like any other. -1: there is no such part. */
static int pack_part(const char *path, int *file, uint64_t *at, uint64_t *size) {
    const char *end = strstr(path, ".bloodpack/");
    if (!end) return 0;
    char name[1024];
    const size_t n = (size_t)(end - path) + 10;
    if (n >= sizeof name) return -1;
    memcpy(name, path, n); name[n] = 0;
    const char *want = end + 11;
    const size_t length = strlen(want);
    uint64_t head[5];
    int found = -1, f = open(name, O_RDONLY | O_CLOEXEC);
    uint8_t *all = NULL;
    if (f < 0) return -1;
    if (pread(f, head, sizeof head, 0) == sizeof head && !memcmp(head, "BLDPACK1", 8) && head[1] <= 1000000 && head[2] <= 256000000) {
        const size_t rows = (size_t)head[1] * 40, long_ = rows + (size_t)head[2];
        if ((all = malloc(long_ + 1)) && pread(f, all, long_, sizeof head) == (ssize_t)long_) {
            uint64_t low = 0, high = head[1];
            while (low < high) {
                const uint64_t mid = (low + high) / 2;
                uint32_t where[2]; uint64_t part[3];
                memcpy(where, all + mid * 40, 8); memcpy(part, all + mid * 40 + 8, 24);
                if ((uint64_t)where[0] + where[1] > head[2]) break;
                const size_t shared = where[1] < length ? where[1] : length;
                int way = memcmp(all + rows + where[0], want, shared);
                if (!way) way = where[1] < length ? -1 : where[1] > length;
                if (!way) { if (part[1] == part[2] && part[0] + part[1] <= head[3]) { *file = f; *at = part[0]; *size = part[1]; found = 1; } break; }
                if (way < 0) low = mid + 1; else high = mid;
            }
        }
    }
    free(all);
    if (found != 1) close(f);
    return found;
}
