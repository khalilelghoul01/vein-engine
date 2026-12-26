/* Mixes many sounds into one and gives it to the loudspeaker, or to whoever asks for it.
   The game's thread never waits: every voice belongs to it while it is FREE, and to the mixer from then on until it is FREE again.
   What takes time, reading files and working out sounds, happens in a queue of its own. The mixer itself never asks for memory. */
#include "made.h"
#include "../pack/pack.h"
#include <AudioToolbox/AudioToolbox.h>
#include <dispatch/dispatch.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum { VOICES = 96, SOUNDS = 512, FASTEST = 8, HOLDS = 1 << 17 };
enum { SILENT, ASKED, SPEAKER };                    /* what a mixer is for */
enum { WAITS, READY, LONG, MISSING };               /* a sound */
enum { FREE, BEGINS, RUNS };                        /* a voice */
#define SHORT 10.0f                                 /* seconds up to which a file is kept in memory whole */
#define MOST 0.97f                                  /* nothing louder ever leaves */

typedef struct { const Kind *kind; char *path; float *data; uint32_t frames, forms; float seconds; _Atomic int state; } Sound;

/* A long file, read piece by piece into a ring. */
typedef struct Flow {
    const Sound *of;
    struct Opened *file;
    uint32_t channels;
    float *ring;
    _Atomic uint64_t in, out;
    _Atomic int over, unused;
    int repeat;
    float from;
    struct Flow *next;
} Flow;

typedef struct {
    _Atomic int state;
    _Atomic uint32_t stop;                          /* frames of fading out that were asked for */
    _Atomic float left, right, cut, wide, pitch;    /* where the game wants them */
    const Sound *sound;
    uint32_t form, at, fade_in;
    int repeat, over;
    float now[4], fade, fall;
    double part;
    float dull[2][2], old[2][3];
    void *me;                                       /* of an endless one */
    size_t room;
    float spare[2][BLOCK];
    uint32_t used;
    Flow *flow;
} Voice;

typedef struct {
    int what;
    dispatch_queue_t queue;
    AudioUnit unit;
    _Atomic int alive, count;
    Sound sounds[SOUNDS];
    Voice voices[VOICES];
    _Atomic float loud;
    _Atomic int runs;
    float loud_now, run_now;
    float held[2 * BLOCK], out[2 * BLOCK], bound, gain;     /* the last piece waits until it is known how loud the next is */
    uint32_t given;
    _Atomic float peak;
    _Atomic uint32_t gaps;                          /* pieces of a long file that came too late */
    Flow *flows;
    _Atomic int later;                              /* what still wants to come back to this mixer */
    int tends, closing;
} Mixer;

/* Files. */

/* A sound inside the one file of a finished game. */
typedef struct Opened { ExtAudioFileRef file; AudioFileID bytes; int from; uint64_t at, size; } Opened;

static OSStatus read_part(void *o, SInt64 at, UInt32 want, void *to, UInt32 *got) {
    const Opened *p = o;
    *got = 0;
    if (at < 0 || (uint64_t)at >= p->size) return kAudioFileEndOfFileError;
    if (want > p->size - (uint64_t)at) want = (UInt32)(p->size - (uint64_t)at);
    const ssize_t n = pread(p->from, to, want, (off_t)(p->at + (uint64_t)at));
    if (n < 0) return kAudioFileUnspecifiedError;
    *got = (UInt32)n;
    return noErr;
}
static SInt64 size_of_part(void *o) { return (SInt64)((const Opened *)o)->size; }

static void close_file(Opened *o) {
    if (!o) return;
    if (o->file) ExtAudioFileDispose(o->file);
    if (o->bytes) AudioFileClose(o->bytes);
    if (o->from >= 0) close(o->from);
    free(o);
}

static Opened *open_file(const char *path, uint32_t *channels, float *seconds) {
    Opened *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    o->from = -1;
    const int packed = pack_part(path, &o->from, &o->at, &o->size);
    OSStatus bad = packed < 0;
    if (packed > 0) {
        bad = AudioFileOpenWithCallbacks(o, read_part, NULL, size_of_part, NULL, 0, &o->bytes);
        if (!bad) bad = ExtAudioFileWrapAudioFileID(o->bytes, false, &o->file);
    } else if (!packed) {
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
        bad = !url || ExtAudioFileOpenURL(url, &o->file);
        if (url) CFRelease(url);
    }
    ExtAudioFileRef f = o->file;
    if (bad || !f) { close_file(o); return NULL; }
    AudioStreamBasicDescription in = {0};
    SInt64 frames = 0;
    UInt32 size = sizeof in, long_ = sizeof frames;
    bad = ExtAudioFileGetProperty(f, kExtAudioFileProperty_FileDataFormat, &size, &in);
    if (!bad) bad = ExtAudioFileGetProperty(f, kExtAudioFileProperty_FileLengthFrames, &long_, &frames);
    if (bad || in.mSampleRate <= 0 || !in.mChannelsPerFrame || in.mChannelsPerFrame > 32) { close_file(o); return NULL; }
    *channels = in.mChannelsPerFrame;
    *seconds = (float)((double)frames / in.mSampleRate);
    UInt32 bytes = 4 * in.mChannelsPerFrame;
    AudioStreamBasicDescription out = { HZ, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked, bytes, 1, bytes, in.mChannelsPerFrame, 32, 0 };
    if (ExtAudioFileSetProperty(f, kExtAudioFileProperty_ClientDataFormat, sizeof out, &out)) { close_file(o); return NULL; }
    return o;
}

/* Up to `n` frames as left and right. Of more channels the first two count, and the middle one goes to both. 0 at the end. */
static uint32_t read_file(Opened *f, uint32_t channels, float *out, uint32_t n) {
    float piece[4096];
    if (n > 4096 / channels) n = 4096 / channels;
    AudioBufferList list = { 1, { { channels, n * channels * 4, piece } } };
    UInt32 got = n;
    if (ExtAudioFileRead(f->file, &got, &list)) return 0;
    for (uint32_t i = 0; i < got; i++) {
        const float *x = piece + i * channels;
        float l = x[0], r = channels > 1 ? x[1] : x[0], m = channels > 2 ? 0.707f * x[2] : 0;
        out[2 * i] = isfinite(l + m) ? l + m : 0;
        out[2 * i + 1] = isfinite(r + m) ? r + m : 0;
    }
    return got;
}

static void read_whole(Sound *s) {
    uint32_t channels = 0, room = 0, n = 0;
    float seconds = 0, *data = NULL;
    Opened *f = open_file(s->path, &channels, &seconds);
    if (!f) { atomic_store(&s->state, MISSING); return; }
    s->seconds = seconds;
    if (seconds > SHORT) { close_file(f); atomic_store(&s->state, LONG); return; }
    for (;;) {
        if (room < n + 4096) {
            room = room ? room * 2 : (uint32_t)((seconds + 0.1f) * HZ) + 4096;
            float *more = realloc(data, (size_t)room * 8);
            if (!more) break;
            data = more;
        }
        uint32_t got = read_file(f, channels, data + 2 * (size_t)n, 4096);
        if (!got) break;
        n += got;
    }
    close_file(f);
    s->data = data; s->frames = n; s->seconds = (float)n / HZ;
    atomic_store(&s->state, n ? READY : MISSING);
}

/* The built-in ones are worked out once, whoever plays them. */
static void make_all(Sound *s) {
    static _Atomic(float *) made[64];
    static _Atomic int busy;
    size_t which = 0;
    while (kind_at(which) != s->kind) which++;
    while (atomic_exchange(&busy, 1)) { struct timespec t = { 0, 1000000 }; nanosleep(&t, NULL); }
    float *d = atomic_load(&made[which]);
    if (!d && (d = malloc((size_t)s->frames * s->forms * 8))) {
        for (uint32_t i = 0; i < s->forms; i++) kind_make(s->kind, i, d + 2 * (size_t)s->frames * i, s->frames);
        atomic_store(&made[which], d);
    }
    atomic_store(&busy, 0);
    s->data = d;
    atomic_store(&s->state, d ? READY : MISSING);
}

static void prepare(void *sound) { Sound *s = sound; if (s->kind) make_all(s); else read_whole(s); }

static void fill(Flow *f) {
    if (!f->file) {
        float seconds;
        f->file = open_file(f->of->path, &f->channels, &seconds);
        if (!f->file) { atomic_store(&f->over, 1); return; }
        if (f->from > 0 && f->from < seconds) {
            AudioStreamBasicDescription in; UInt32 size = sizeof in;
            if (!ExtAudioFileGetProperty(f->file->file, kExtAudioFileProperty_FileDataFormat, &size, &in)) ExtAudioFileSeek(f->file->file, (SInt64)(f->from * in.mSampleRate));
        }
    }
    uint64_t in = atomic_load(&f->in);
    int empty = 0;
    while (!atomic_load(&f->over) && in - atomic_load(&f->out) + 4096 <= HOLDS) {
        uint32_t at = in % HOLDS, n = HOLDS - at < 4096 ? HOLDS - at : 4096, got = read_file(f->file, f->channels, f->ring + 2 * at, n);
        if (got) { in += got; atomic_store(&f->in, in); empty = 0; continue; }
        if (!f->repeat || empty++ || ExtAudioFileSeek(f->file->file, 0)) atomic_store(&f->over, 1);
    }
}
static void drop_flow(Flow *f) { close_file(f->file); free(f->ring); free(f); }
static void tend_flows(Mixer *m) {
    for (Flow **p = &m->flows; *p;) {
        Flow *f = *p;
        if (atomic_load(&f->unused)) { *p = f->next; drop_flow(f); } else { fill(f); p = &f->next; }
    }
}

static void bury(Mixer *m) {
    if (m->unit) { AudioOutputUnitStop(m->unit); AudioUnitUninitialize(m->unit); AudioComponentInstanceDispose(m->unit); }
    for (Flow *f = m->flows; f;) { Flow *next = f->next; drop_flow(f); f = next; }
    for (int i = 0; i < VOICES; i++) free(m->voices[i].me);
    for (int i = 0; i < atomic_load(&m->count); i++) { if (!m->sounds[i].kind) free(m->sounds[i].data); free(m->sounds[i].path); }
    if (m->queue) dispatch_release(m->queue);
    free(m);
}
/* Everything that happens in the queue later on. Only when nothing is left the mixer can go. */
static void later(Mixer *m, float seconds, dispatch_function_t what) {
    atomic_fetch_add(&m->later, 1);
    dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(seconds * NSEC_PER_SEC)), m->queue, m, what);
}
static void done(Mixer *m) { if (atomic_fetch_sub(&m->later, 1) == 1 && m->closing) bury(m); }
/* Ten times a second, as long as a long file plays. */
static void tend(void *mixer) {
    Mixer *m = mixer;
    if (!m->closing) tend_flows(m);
    m->tends = !m->closing && m->flows;
    if (m->tends) later(m, 0.1f, tend);
    done(m);
}
typedef struct { Mixer *m; Flow *f; } New;
static void take_flow(void *new) {
    New n = *(New *)new;
    free(new);
    n.f->next = n.m->flows; n.m->flows = n.f;
    if (n.m->tends) fill(n.f); else { n.m->tends = 1; atomic_fetch_add(&n.m->later, 1); tend(n.m); }
}

/* Mixing. */

/* The next frames of what a voice plays. */
static void fetch(Mixer *m, Voice *v, float *l, float *r, uint32_t n) {
    const Sound *s = v->sound;
    uint32_t i = 0;
    if (v->me && s->kind && !s->kind->make) {
        for (; i < n; i++) {
            if (v->used == BLOCK) { kind_next(s->kind, v->me, v->spare[0], v->spare[1]); v->used = 0; }
            l[i] = v->spare[0][v->used]; r[i] = v->spare[1][v->used++];
        }
    } else if (v->flow) {
        Flow *f = v->flow;
        int over = atomic_load_explicit(&f->over, memory_order_acquire);
        uint64_t out = atomic_load_explicit(&f->out, memory_order_relaxed), in = atomic_load_explicit(&f->in, memory_order_acquire);
        for (; i < n && out < in; i++, out++) { const float *x = f->ring + 2 * (out % HOLDS); l[i] = x[0]; r[i] = x[1]; }
        atomic_store_explicit(&f->out, out, memory_order_release);
        if (i < n) { if (over) v->over = 1; else if (out) atomic_fetch_add(&m->gaps, 1); }
    } else {
        const float *x = s->data + 2 * (size_t)s->frames * v->form;
        while (i < n && !v->over) {
            uint32_t left = s->frames - v->at, k = n - i < left ? n - i : left;
            for (uint32_t j = 0; j < k; j++) {
                /* A file that is cut off does not click. */
                float e = !v->repeat && left - j < 96 ? (float)(left - j) / 96 : 1;
                l[i + j] = x[2 * (v->at + j)] * e; r[i + j] = x[2 * (v->at + j) + 1] * e;
            }
            i += k; v->at += k;
            if (v->at < s->frames) continue;
            if (!v->repeat) { v->over = 1; continue; }
            v->at = 0; v->form = (v->form + 1) % s->forms; x = s->data + 2 * (size_t)s->frames * v->form;
        }
    }
    for (; i < n; i++) l[i] = r[i] = 0;
}

static void end_voice(Voice *v) {
    if (v->flow) { atomic_store(&v->flow->unused, 1); v->flow = NULL; }
    atomic_store_explicit(&v->state, FREE, memory_order_release);
}

static void add_voice(Mixer *m, Voice *v, int state, float *bus_l, float *bus_r) {
    float to[4] = { atomic_load_explicit(&v->left, memory_order_relaxed), atomic_load_explicit(&v->right, memory_order_relaxed), atomic_load_explicit(&v->cut, memory_order_relaxed), atomic_load_explicit(&v->wide, memory_order_relaxed) };
    uint32_t stop = atomic_load_explicit(&v->stop, memory_order_relaxed);
    if (state == BEGINS) {
        if (stop) { end_voice(v); return; }
        if (v->flow && !atomic_load(&v->flow->in) && !atomic_load(&v->flow->over)) return;
        memcpy(v->now, to, sizeof to);
        atomic_store_explicit(&v->state, RUNS, memory_order_relaxed);
    }
    if (stop && v->fall == 0) v->fall = 1.0f / (float)stop;

    float pitch = atomic_load_explicit(&v->pitch, memory_order_relaxed);
    float l[3 + FASTEST * BLOCK + 8], r[3 + FASTEST * BLOCK + 8];
    double end = v->part + (double)pitch * BLOCK;
    uint32_t need = (uint32_t)end;
    memcpy(l, v->old[0], sizeof v->old[0]); memcpy(r, v->old[1], sizeof v->old[1]);
    int was_over = v->over;
    fetch(m, v, l + 3, r + 3, need);
    memcpy(v->old[0], l + need, sizeof v->old[0]); memcpy(v->old[1], r + need, sizeof v->old[1]);

    float step[4];
    for (int i = 0; i < 4; i++) step[i] = (to[i] - v->now[i]) * 0.11f / BLOCK;
    float a = v->now[2] >= 20000 ? 1 : 1 - expf(-6.2831853f * v->now[2] / HZ), gl = v->now[0], gr = v->now[1], w = v->now[3];
    double x = v->part;
    for (int i = 0; i < BLOCK; i++, x += (double)pitch) {
        uint32_t j = (uint32_t)x;
        float t = (float)(x - j), y[2];
        for (int c = 0; c < 2; c++) {
            const float *p = (c ? r : l) + j;
            y[c] = p[1] + 0.5f * t * (p[2] - p[0] + t * (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3] + t * (3 * (p[1] - p[2]) + p[3] - p[0])));
            v->dull[c][0] += (y[c] - v->dull[c][0]) * a;
            v->dull[c][1] += (v->dull[c][0] - v->dull[c][1]) * a;
        }
        if (v->fade_in) { v->fade += (1 - v->fade) / (float)v->fade_in; v->fade_in--; }
        if (v->fall > 0) v->fade = v->fade > v->fall ? v->fade - v->fall : 0;
        float middle = 0.5f * (v->dull[0][1] + v->dull[1][1]), side = 0.5f * (v->dull[0][1] - v->dull[1][1]) * w;
        bus_l[i] += (middle + side) * gl * v->fade;
        bus_r[i] += (middle - side) * gr * v->fade;
        gl += step[0]; gr += step[1]; w += step[3];
    }
    v->part = end - need;
    v->now[0] = gl; v->now[1] = gr; v->now[2] += step[2] * BLOCK; v->now[3] = w;
    if (was_over || (v->fall > 0 && v->fade <= 0)) end_voice(v);
}

/* One more piece. What comes out is the piece before, turned down in time for what follows. */
static void mix_block(Mixer *m) {
    float l[BLOCK] = {0}, r[BLOCK] = {0}, run = m->run_now, to = atomic_load(&m->runs) ? 1 : 0, loud = atomic_load(&m->loud);
    if (run > 0 || to > 0) for (int i = 0; i < VOICES; i++) {
        int state = atomic_load_explicit(&m->voices[i].state, memory_order_acquire);
        if (state != FREE) add_voice(m, &m->voices[i], state, l, r);
    }
    float run_to = to > run ? fminf(to, run + 0.125f) : fmaxf(to, run - 0.125f);
    float loud_to = m->loud_now + (loud - m->loud_now) * 0.11f, a = m->loud_now * run, b = loud_to * run_to, peak = 0;
    if (fabsf(loud_to - loud) < 1e-4f) loud_to = loud;
    for (int i = 0; i < BLOCK; i++) {
        float g = a + (b - a) * (float)i / BLOCK;
        l[i] *= g; r[i] *= g;
        peak = fmaxf(peak, fmaxf(fabsf(l[i]), fabsf(r[i])));
    }
    m->run_now = run_to; m->loud_now = loud_to;
    if (peak > atomic_load(&m->peak)) atomic_store(&m->peak, peak);
    float bound = peak > MOST ? MOST / peak : 1, gain = fminf(fminf(m->bound, bound), m->gain + (1 - m->gain) * (float)BLOCK / (0.16f * HZ));
    for (int i = 0; i < BLOCK; i++) {
        float g = m->gain + (gain - m->gain) * (float)(i + 1) / BLOCK;
        m->out[2 * i] = m->held[2 * i] * g; m->out[2 * i + 1] = m->held[2 * i + 1] * g;
        m->held[2 * i] = l[i]; m->held[2 * i + 1] = r[i];
    }
    m->bound = bound; m->gain = gain;
}

static void mix(Mixer *m, float *out, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        if (m->given == BLOCK) { mix_block(m); m->given = 0; }
        out[2 * i] = m->out[2 * m->given]; out[2 * i + 1] = m->out[2 * m->given + 1];
        m->given++;
    }
}

/* The loudspeaker. */

static OSStatus wanted(void *mixer, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *when, UInt32 bus, UInt32 n, AudioBufferList *out) {
    (void)flags; (void)when; (void)bus;
    mix(mixer, out->mBuffers[0].mData, n);
    return noErr;
}

/* The system asks for less at a time, so that a sound begins sooner. */
static void hurry(AudioUnit unit) {
    AudioDeviceID device = 0;
    UInt32 size = sizeof device, frames = 256;
    if (AudioUnitGetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &device, &size) || !device) return;
    AudioObjectPropertyAddress what = { kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    AudioObjectSetPropertyData(device, &what, 0, NULL, sizeof frames, &frames);
}
static void other_device(void *mixer, AudioUnit unit, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement element) { (void)mixer; (void)id; (void)scope; (void)element; hurry(unit); }

static void open_speaker(void *mixer) {
    Mixer *m = mixer;
    AudioComponentDescription what = { kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput, kAudioUnitManufacturer_Apple, 0, 0 };
    AudioComponent c = AudioComponentFindNext(NULL, &what);
    AudioUnit unit = NULL;
    if (!c || AudioComponentInstanceNew(c, &unit)) { atomic_store(&m->alive, 2); return; }
    AudioStreamBasicDescription form = { HZ, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked, 8, 1, 8, 2, 32, 0 };
    AURenderCallbackStruct call = { wanted, m };
    int bad = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &form, sizeof form)
        || AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &call, sizeof call);
    if (!bad) { hurry(unit); AudioUnitAddPropertyListener(unit, kAudioOutputUnitProperty_CurrentDevice, other_device, m); }
    if (bad || AudioUnitInitialize(unit) || AudioOutputUnitStart(unit)) { AudioComponentInstanceDispose(unit); atomic_store(&m->alive, 2); return; }
    m->unit = unit;
    atomic_store(&m->alive, 1);
}
/* While the game holds still, so does the loudspeaker, and the Mac may go to sleep. */
static void rest(void *mixer) { Mixer *m = mixer; if (m->unit && !m->closing && !atomic_load(&m->runs)) AudioOutputUnitStop(m->unit); done(m); }
static void wake(void *mixer) { Mixer *m = mixer; if (m->unit && !m->closing) AudioOutputUnitStart(m->unit); done(m); }
static void leave(void *mixer) { Mixer *m = mixer; m->closing = 1; done(m); }

/* What the game calls. */

/* 0 works nothing out and only knows what there is, 1 mixes when `sound_render` asks, 2 plays. */
uint64_t sound_open(uint32_t what) {
    Mixer *m = calloc(1, sizeof *m);
    if (!m) return 0;
    m->what = (int)what;
    m->bound = m->gain = 1; m->given = BLOCK;
    atomic_store(&m->loud, 1); atomic_store(&m->runs, 1);
    m->loud_now = 1; m->run_now = 1;
    for (int i = 0; i < VOICES; i++) m->voices[i].used = BLOCK;
    if (what == SPEAKER) {
        m->queue = dispatch_queue_create("vein-engine.sound", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
        dispatch_async_f(m->queue, m, open_speaker);
    }
    return (uint64_t)m;
}

/* The number of a built-in sound, or of a file with its whole path, from 1. 0 when there are too many. */
uint32_t sound_find(uint64_t mixer, const uint8_t *text, uint64_t length) {
    Mixer *m = (Mixer *)mixer;
    int n = atomic_load(&m->count);
    const Kind *k = kind_of((const char *)text, length);
    for (int i = 0; i < n; i++) {
        const Sound *s = &m->sounds[i];
        if (k ? s->kind == k : s->path && strlen(s->path) == length && !memcmp(s->path, text, length)) return (uint32_t)i + 1;
    }
    if (n == SOUNDS) return 0;
    Sound *s = &m->sounds[n];
    s->kind = k; s->forms = 1;
    if (k) { s->seconds = k->seconds; s->forms = k->make ? k->forms : 1; s->frames = (uint32_t)(k->seconds * HZ); if (!k->make) atomic_store(&s->state, READY); }
    else if ((s->path = malloc(length + 1))) { memcpy(s->path, text, length); s->path[length] = 0; } else return 0;
    atomic_store(&m->count, n + 1);
    if (k && !k->make) return (uint32_t)n + 1;
    if (m->what == SPEAKER) dispatch_async_f(m->queue, s, prepare);
    else if (m->what == ASKED) prepare(s);
    else if (k) atomic_store(&s->state, READY);
    else {
        uint32_t channels;
        Opened *f = open_file(s->path, &channels, &s->seconds);
        atomic_store(&s->state, f ? READY : MISSING);
        close_file(f);
    }
    return (uint32_t)n + 1;
}

/* How long it is in seconds, 0 for one without end. `state` 0 is not known yet, 1 is there, 2 cannot be read. */
float sound_about(uint64_t mixer, uint32_t id, uint32_t *out, uint64_t count) {
    Mixer *m = (Mixer *)mixer;
    if (!id || (int)id > atomic_load(&m->count) || count < 2) return 0;
    Sound *s = &m->sounds[id - 1];
    int state = atomic_load(&s->state);
    out[0] = state == WAITS ? 0 : state == MISSING ? 2 : 1;
    out[1] = s->forms;
    return s->seconds;
}

uint32_t sound_busy(uint64_t mixer, uint32_t voice) { return voice >= VOICES || atomic_load_explicit(&((Mixer *)mixer)->voices[voice].state, memory_order_acquire) != FREE; }

void sound_set(uint64_t mixer, uint32_t voice, float left, float right, float cut, float wide, float pitch) {
    if (voice >= VOICES) return;
    Voice *v = &((Mixer *)mixer)->voices[voice];
    atomic_store_explicit(&v->left, left, memory_order_relaxed); atomic_store_explicit(&v->right, right, memory_order_relaxed);
    atomic_store_explicit(&v->cut, cut, memory_order_relaxed); atomic_store_explicit(&v->wide, wide, memory_order_relaxed);
    atomic_store_explicit(&v->pitch, pitch < 0.02f ? 0.02f : pitch > FASTEST ? FASTEST : pitch, memory_order_relaxed);
}

/* Begins on a voice that is not busy, with a sound that is there. `from` seconds after its beginning, louder over `rise` seconds. */
void sound_play(uint64_t mixer, uint32_t voice, uint32_t id, uint32_t form, uint32_t repeat, float from, float rise) {
    Mixer *m = (Mixer *)mixer;
    if (!id || (int)id > atomic_load(&m->count) || sound_busy(mixer, voice)) return;
    Voice *v = &m->voices[voice];
    const Sound *s = &m->sounds[id - 1];
    int state = atomic_load(&s->state);
    if (state != READY && state != LONG) return;
    v->sound = s; v->form = s->kind && s->kind->make ? form % s->forms : 0; v->repeat = repeat != 0;
    v->at = s->frames ? (uint32_t)(from * HZ) % s->frames : 0; v->over = 0; v->fall = 0; v->part = 0; v->used = BLOCK;
    v->fade_in = rise > 0 ? (uint32_t)(rise * HZ) + 1 : 0; v->fade = v->fade_in ? 0 : 1;
    memset(v->dull, 0, sizeof v->dull); memset(v->old, 0, sizeof v->old);
    atomic_store(&v->stop, 0);
    if (s->kind && !s->kind->make) {
        if (v->room < s->kind->size) { free(v->me); v->me = malloc(s->kind->size); v->room = v->me ? s->kind->size : 0; }
        if (!v->me) return;
        memset(v->me, 0, s->kind->size);
        s->kind->begin(v->me, form);
    } else if (state == LONG) {
        Flow *f = calloc(1, sizeof *f);
        if (!f || !(f->ring = malloc(HOLDS * 8))) { free(f); return; }
        f->of = s; f->repeat = v->repeat; f->from = s->seconds > 0 ? fmodf(from, s->seconds) : 0;
        v->flow = f;
        if (m->what == SPEAKER) { New *n = malloc(sizeof *n); if (!n) { v->flow = NULL; drop_flow(f); return; } *n = (New){ m, f }; dispatch_async_f(m->queue, n, take_flow); }
        else { f->next = m->flows; m->flows = f; fill(f); }
    }
    atomic_store_explicit(&v->state, BEGINS, memory_order_release);
}

void sound_stop(uint64_t mixer, uint32_t voice, float seconds) {
    if (voice < VOICES) atomic_store(&((Mixer *)mixer)->voices[voice].stop, (uint32_t)(seconds * HZ) + 1);
}

/* How loud everything is, and whether it goes on. */
void sound_master(uint64_t mixer, float loud, uint32_t runs) {
    Mixer *m = (Mixer *)mixer;
    atomic_store(&m->loud, loud);
    int was = atomic_exchange(&m->runs, runs != 0);
    if (m->what != SPEAKER || was == (runs != 0)) return;
    if (runs) later(m, 0, wake); else later(m, 0.25f, rest);
}

/* 0 the loudspeaker is being opened, 1 it plays, 2 there is none. */
uint32_t sound_alive(uint64_t mixer) { return (uint32_t)atomic_load(&((Mixer *)mixer)->alive); }

/* The next piece, left and right in turn, for a mixer that was opened with 1. */
void sound_render(uint64_t mixer, float *out, uint64_t count) {
    Mixer *m = (Mixer *)mixer;
    for (uint64_t at = 0; at + 2 <= count; at += 2048) {
        tend_flows(m);
        mix(m, out + at, (uint32_t)((count - at < 2048 ? count - at : 2048) / 2));
    }
}

/* The loudest there was before it was turned down, 1 is full, and how often a long file came too late. Both begin again. */
float sound_strain(uint64_t mixer, uint32_t *gaps, uint64_t count) {
    Mixer *m = (Mixer *)mixer;
    uint32_t g = atomic_exchange(&m->gaps, 0);
    if (count) gaps[0] = g;
    return atomic_exchange(&m->peak, 0);
}

/* Fades out and gives everything back. Does not wait for it. */
void sound_close(uint64_t mixer) {
    Mixer *m = (Mixer *)mixer;
    if (m->what != SPEAKER) { bury(m); return; }
    atomic_store(&m->runs, 0);
    later(m, 0.05f, leave);
}
