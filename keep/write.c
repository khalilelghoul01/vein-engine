// Files are written by a thread of its own, so that a slow disk never holds up a picture. One after the other, in the order they were given.
#include <copyfile.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct job { char *path; uint8_t *bytes; uint64_t n; uint32_t spare; };

static dispatch_queue_t line;
static dispatch_once_t once;
static _Atomic uint32_t open_jobs, wrong;

static void make_line(void *x) { (void)x; line = dispatch_queue_create("blood.keep", DISPATCH_QUEUE_SERIAL); }

static int down(int fd) { return fcntl(fd, F_BARRIERFSYNC) == 0 || fsync(fd) == 0; }

// Beside the old one, down to the disk, and then in its place: whenever the power goes, there is a whole one.
static int store(const struct job *j) {
    size_t n = strlen(j->path) + 32;
    char *new = malloc(n), *old = malloc(n);
    if (!new || !old) { free(new); free(old); return ENOMEM; }
    int bad = 0;
    if (j->spare) {
        snprintf(new, n, "%s.old-%d", j->path, getpid());
        snprintf(old, n, "%s.before", j->path);
        unlink(new);
        if (copyfile(j->path, new, NULL, COPYFILE_CLONE | COPYFILE_NOFOLLOW) == 0) { if (rename(new, old) != 0) unlink(new); }
    }
    snprintf(new, n, "%s.new-%d", j->path, getpid());
    unlink(new);
    int fd = open(new, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) bad = errno;
    for (uint64_t at = 0; !bad && at < j->n;) {
        ssize_t k = write(fd, j->bytes + at, j->n - at);
        if (k > 0) at += (uint64_t)k; else if (k == 0 || errno != EINTR) bad = k == 0 ? EIO : errno;
    }
    if (!bad && !down(fd)) bad = errno;
    if (fd >= 0) close(fd);
    if (!bad && rename(new, j->path) != 0) bad = errno;
    if (bad && fd >= 0) unlink(new);
    if (!bad) {
        // The folder has to know the new name as well.
        char *cut = strrchr(new, '/');
        if (cut) { *cut = 0; int dir = open(new, O_RDONLY | O_DIRECTORY | O_CLOEXEC); if (dir >= 0) { down(dir); close(dir); } }
    }
    free(new); free(old);
    return bad;
}

static void work(void *x) {
    struct job *j = x;
    int bad = store(j);
    if (bad) atomic_store(&wrong, (uint32_t)bad);
    free(j->path); free(j->bytes); free(j);
    atomic_fetch_sub(&open_jobs, 1);
}

// Takes copies of both, and returns 0 only without memory. With `spare` the file that is there stays as the one before.
uint32_t keep_write(const uint8_t *path, uint64_t path_n, const uint8_t *bytes, uint64_t n, uint32_t spare) {
    dispatch_once_f(&once, NULL, make_line);
    struct job *j = calloc(1, sizeof *j);
    if (!j) return 0;
    j->path = malloc(path_n + 1); j->bytes = malloc(n ? n : 1); j->n = n; j->spare = spare;
    if (!j->path || !j->bytes) { free(j->path); free(j->bytes); free(j); return 0; }
    memcpy(j->path, path, path_n); j->path[path_n] = 0;
    memcpy(j->bytes, bytes, n);
    atomic_fetch_add(&open_jobs, 1);
    dispatch_async_f(line, j, work);
    return 1;
}

// How many are not yet on the disk.
uint32_t keep_writing(void) { return atomic_load(&open_jobs); }

// What went wrong since the last question, as the system's number, or 0.
uint32_t keep_wrong(void) { return atomic_exchange(&wrong, 0); }

static void nothing(void *x) { (void)x; }
// Until everything is on the disk.
void keep_finish(void) { dispatch_once_f(&once, NULL, make_line); dispatch_sync_f(line, NULL, nothing); }
