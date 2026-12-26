// Loaded into the host by the tests, for what cannot be done from outside at the right moment.
// POWER_LOSS_FILE: notes how much of the journal was really flushed, so that the test can throw the rest away
//   after a kill, as a power cut would.
// KILL_AT: ends the process right before its n-th step that changes a file or sends an answer. Flushing is skipped,
//   because a kill does not need it and hundreds of runs would wait for the disk.
// INSTANT_FILE: when this file is there, a person saves a scene at the very moment the host swaps it. Its first line is
//   "HOW N": HOW is a letter for each save, see `save_now`, and N > 0 kills the host N steps later. The rest is one text per save,
//   with a zero byte between them.
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static atomic_long done;
static long last = -1;
static int half_fd = -1;
static const char *half_rest;

static void step(void) {
    if (last < 0) { const char *n = getenv("KILL_AT"); last = n ? atol(n) : 0; }
    long now = atomic_fetch_add(&done, 1) + 1;
    if (last > 0 && now == last) kill(getpid(), SIGKILL);
    static int waited;
    if (half_fd >= 0 && ++waited == 3) { write(half_fd, half_rest, strlen(half_rest)); close(half_fd); half_fd = -1; }
}

// b, a: written in place before or after the swap. B, A: with a rename. h: half before the swap, the rest three steps later.
static void save_now(char how, const char *path, const char *text) {
    char other[MAXPATHLEN + 8];
    snprintf(other, sizeof other, "%s.mine", path);
    int renames = how == 'B' || how == 'A';
    int fd = open(renames ? other : path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    size_t n = strlen(text);
    if (how == 'h') { write(fd, text, n / 2); half_rest = text + n / 2; half_fd = fd; return; }
    write(fd, text, n);
    close(fd);
    if (renames) rename(other, path);
}

static int swap_with_saves(int x, const char *a, int y, const char *b, unsigned f) {
    static char plan[1 << 16];
    const char *file = getenv("INSTANT_FILE");
    int fd = file && (f & RENAME_SWAP) && strstr(b, ".scene.json") ? open(file, O_RDONLY) : -1;
    if (fd < 0) return renameatx_np(x, a, y, b, f);
    ssize_t n = read(fd, plan, sizeof plan - 1);
    plan[n > 0 ? n : 0] = 0;
    close(fd);
    unlink(file);
    char how[4];
    int later = 0, r = 0, swapped = 0;
    sscanf(plan, "%3s %d", how, &later);
    const char *text = strchr(plan, '\n') + 1;
    for (char *h = how; *h; h++, text += strlen(text) + 1) {
        if (!swapped && (*h == 'a' || *h == 'A')) { r = renameatx_np(x, a, y, b, f); swapped = 1; }
        save_now(*h, b, text);
    }
    if (!swapped) r = renameatx_np(x, a, y, b, f);
    if (later > 0) last = atomic_load(&done) + later;
    return r;
}

static void note(int fd) {
    char path[MAXPATHLEN], text[24];
    struct stat s;
    const char *out = getenv("POWER_LOSS_FILE");
    if (!out || fcntl(fd, F_GETPATH, path) != 0) return;
    size_t n = strlen(path);
    if (n < 14 || strcmp(path + n - 14, "/journal.jsonl") != 0 || fstat(fd, &s) != 0) return;
    snprintf(text, sizeof text, "%020lld", (long long)s.st_size);
    int o = open(out, O_WRONLY | O_CREAT, 0600);
    if (o >= 0) { pwrite(o, text, 20, 0); close(o); }
}

static int my_fsync(int fd) { step(); int r = fsync(fd); if (r == 0) note(fd); return r; }
static int my_fcntl(int fd, int cmd, ...) {
    va_list v;
    va_start(v, cmd);
    void *arg = va_arg(v, void *);
    va_end(v);
    int flush = cmd == F_FULLFSYNC || cmd == F_BARRIERFSYNC;
    if (flush) step();
    if (flush && getenv("KILL_AT")) return 0;
    int r = fcntl(fd, cmd, arg);
    if (r != -1 && cmd == F_FULLFSYNC) note(fd);
    return r;
}
static int my_open(const char *path, int flags, ...) {
    va_list v;
    va_start(v, flags);
    int mode = va_arg(v, int);
    va_end(v);
    if (flags & (O_CREAT | O_TRUNC)) step();
    return open(path, flags, mode);
}
static int my_openat(int at, const char *path, int flags, ...) {
    va_list v;
    va_start(v, flags);
    int mode = va_arg(v, int);
    va_end(v);
    if (flags & (O_CREAT | O_TRUNC)) step();
    return openat(at, path, flags, mode);
}
static ssize_t my_write(int fd, const void *b, size_t n) { step(); return write(fd, b, n); }
static ssize_t my_pwrite(int fd, const void *b, size_t n, off_t at) { step(); return pwrite(fd, b, n, at); }
static ssize_t my_send(int fd, const void *b, size_t n, int f) { step(); return send(fd, b, n, f); }
static int my_ftruncate(int fd, off_t n) { step(); return ftruncate(fd, n); }
static int my_rename(const char *a, const char *b) { step(); return rename(a, b); }
static int my_renameat(int x, const char *a, int y, const char *b) { step(); return renameat(x, a, y, b); }
static int my_renameatx(int x, const char *a, int y, const char *b, unsigned f) { step(); return swap_with_saves(x, a, y, b, f); }
static int my_linkat(int x, const char *a, int y, const char *b, int f) { step(); return linkat(x, a, y, b, f); }
static int my_unlink(const char *a) { step(); return unlink(a); }
static int my_unlinkat(int x, const char *a, int f) { step(); return unlinkat(x, a, f); }

#define SWAP(f, g) {(const void *)f, (const void *)g}
__attribute__((used, section("__DATA,__interpose"))) static struct { const void *mine, *theirs; } swaps[] = {
    SWAP(my_fsync, fsync), SWAP(my_fcntl, fcntl), SWAP(my_open, open), SWAP(my_openat, openat), SWAP(my_write, write),
    SWAP(my_pwrite, pwrite), SWAP(my_send, send), SWAP(my_ftruncate, ftruncate), SWAP(my_rename, rename),
    SWAP(my_renameat, renameat), SWAP(my_renameatx, renameatx_np), SWAP(my_linkat, linkat), SWAP(my_unlink, unlink), SWAP(my_unlinkat, unlinkat),
};
