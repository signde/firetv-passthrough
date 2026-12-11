/* IEC stream callbacks adapted from Broken Light under the MIT license. */
#include "hal_types.h"
#include "iecpos.h"
#include <android/log.h>
#include <errno.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,"FireTVAV-IEC",__VA_ARGS__)
#define STOCK "/vendor/lib/hw/audio.primary.amlogic.so"
#define EXPORT __attribute__((visibility("default")))
static int in_stock(const void *fn) {
    Dl_info info;
    return fn && dladdr(fn,&info) && info.dli_fname && strcmp(info.dli_fname, STOCK) == 0;
}
#define MAX_IEC 4
struct iec_fns {
    ssize_t (*write)(struct audio_stream_out *, const void *, size_t);
    int (*render)(const struct audio_stream_out *, uint32_t *);
    int (*pres)(const struct audio_stream_out *, uint64_t *, struct timespec *);
    int (*flush)(struct audio_stream_out *);
    int (*standby)(struct audio_stream *);
    uint32_t (*latency)(const struct audio_stream_out *);
};

static pthread_mutex_t g_iec_lock = PTHREAD_MUTEX_INITIALIZER;
static struct iec_fns g_iec_fns; /* the stock's, the same for every stock stream: for a stream not found */
static struct iec_out {
    struct audio_stream_out *_Atomic o;
    struct iec_fns fns;
    atomic_bool dolby;           /* Position callbacks stay stock until a Dolby burst is accepted. */
    int lat;                     /* the stock latency has been read (after the first write, once the HAL is set up) */
    pthread_mutex_t lock;
    struct iecpos p;
    uint64_t frames, skipped;
} g_iec[MAX_IEC] = { /* the locks live as long as the service: a late position read may still hold one at close */
    { .lock = PTHREAD_MUTEX_INITIALIZER }, { .lock = PTHREAD_MUTEX_INITIALIZER },
    { .lock = PTHREAD_MUTEX_INITIALIZER }, { .lock = PTHREAD_MUTEX_INITIALIZER },
};

static struct iec_out *iec_find(const void *s)
{
    if (!s) return NULL;
    for (int i = 0; i < MAX_IEC; i++)
        if ((const void *)atomic_load_explicit(&g_iec[i].o, memory_order_acquire) == s) return &g_iec[i];
    return NULL;
}

static uint64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static ssize_t iec_write(struct audio_stream_out *o, const void *buf, size_t bytes)
{
    struct iec_out *w = iec_find(o);
    if (!w) return g_iec_fns.write ? g_iec_fns.write(o, buf, bytes) : -ENODEV;
    uint32_t n = (uint32_t)(bytes / 4);
    pthread_mutex_lock(&w->lock);
    iecpos_start(&w->p, n);    /* the stock write can block and move the stock count itself */
    pthread_mutex_unlock(&w->lock);
    ssize_t rc = w->fns.write(o, buf, bytes);
    uint32_t took = rc > 0 && (size_t)rc <= bytes ? (uint32_t)((size_t)rc / 4) : 0;

    uint32_t ms = took && !w->lat && w->fns.latency ? w->fns.latency(o) : 0;
    pthread_mutex_lock(&w->lock);
    uint32_t nc = buf ? iecpos_scan(&w->p, buf, took) : took;
    atomic_store(&w->dolby, w->p.dolby);
    iecpos_wrote(&w->p, took, nc, mono_ns());
    if (ms) { iecpos_latency(&w->p, ms); w->lat = 1; }
    w->frames += took;
    w->skipped += nc;
    pthread_mutex_unlock(&w->lock);
    return rc;
}

/* the stock call runs outside our lock: a binder read must never wait behind a write blocked in the HAL */
static uint64_t iec_position(struct iec_out *w, const struct audio_stream_out *o, int *rc, uint64_t *raw,
                             struct timespec *raw_ts, uint64_t *ts_ns, uint64_t *base)
{
    *raw = 0;
    raw_ts->tv_sec = raw_ts->tv_nsec = 0;
    *rc = w->fns.pres(o, raw, raw_ts);
    uint64_t raw_ns = (uint64_t)raw_ts->tv_sec * 1000000000ull + (uint64_t)raw_ts->tv_nsec;
    pthread_mutex_lock(&w->lock);
    uint64_t pos = iecpos_eval(&w->p, *rc == 0, *raw, raw_ns, mono_ns(), ts_ns);
    *base = w->p.base;
    pthread_mutex_unlock(&w->lock);
    return pos;
}

static int iec_get_render_position(const struct audio_stream_out *o, uint32_t *frames)
{
    struct iec_out *w = iec_find(o);
    if (!w) return g_iec_fns.render ? g_iec_fns.render(o, frames) : -ENOSYS;
    if (!atomic_load(&w->dolby)) return w->fns.render(o, frames);
    if (!frames) return -EINVAL;
    int rc;
    uint64_t raw, ts_ns, base;
    struct timespec raw_ts;
    uint64_t pos = iec_position(w, o, &rc, &raw, &raw_ts, &ts_ns, &base);
    *frames = (uint32_t)pos;   /* AudioFlinger widens it by the difference, so it may wrap */
    return pos ? 0 : 3;        /* the stock's answer before anything has played (Result::INVALID_STATE) */
}

static int iec_get_presentation_position(const struct audio_stream_out *o, uint64_t *frames, struct timespec *ts)
{
    struct iec_out *w = iec_find(o);
    if (!w) return g_iec_fns.pres ? g_iec_fns.pres(o, frames, ts) : -ENOSYS;
    if (!atomic_load(&w->dolby)) return w->fns.pres(o, frames, ts);
    if (!frames || !ts) return -EINVAL;
    int rc;
    uint64_t raw, ts_ns, base;
    struct timespec raw_ts;
    uint64_t pos = iec_position(w, o, &rc, &raw, &raw_ts, &ts_ns, &base);
    pos += base;
    *frames = pos;             /* 0 until something has played: never a stock count from before a flush */
    ts->tv_sec = (time_t)(ts_ns / 1000000000ull);
    ts->tv_nsec = (long)(ts_ns % 1000000000ull);
    return pos ? 0 : rc;
}

static void iec_epoch(struct iec_out *w, const struct audio_stream_out *o, int standby)
{
    uint64_t raw = 0;
    struct timespec ts;
    if (w->fns.pres(o, &raw, &ts)) raw = 0;
    pthread_mutex_lock(&w->lock);
    if (standby) iecpos_standby(&w->p, raw);
    else iecpos_flush(&w->p, raw);
    pthread_mutex_unlock(&w->lock);
}

static int iec_flush(struct audio_stream_out *o)
{
    struct iec_out *w = iec_find(o);
    if (!w) return g_iec_fns.flush ? g_iec_fns.flush(o) : -ENOSYS;
    int rc = w->fns.flush(o);
    if (rc == 0) iec_epoch(w, o, 0);
    return rc;
}

static int iec_standby(struct audio_stream *s)
{
    struct iec_out *w = iec_find(s);
    if (!w) return g_iec_fns.standby ? g_iec_fns.standby(s) : -ENODEV;
    int rc = w->fns.standby(s);
    if (rc == 0) iec_epoch(w, (const struct audio_stream_out *)s, 1);
    return rc;
}

EXPORT void iec_attach(struct audio_stream_out *o, audio_output_flags_t flags, uint32_t rate, uint32_t mask)
{
    if (!o || __builtin_popcount(mask) != 2 || !(flags & AUDIO_OUTPUT_FLAG_DIRECT) ||
        (flags & (AUDIO_OUTPUT_FLAG_HW_AV_SYNC | AUDIO_OUTPUT_FLAG_COMPRESS_OFFLOAD | AUDIO_OUTPUT_FLAG_MMAP_NOIRQ)) ||
        !in_stock(o->write) || !in_stock(o->get_render_position) || !in_stock(o->get_presentation_position) ||
        !in_stock(o->common.standby) || (o->flush && !in_stock(o->flush)))
        return;
    if (!rate) return;
    struct iec_out *w = NULL;
    pthread_mutex_lock(&g_iec_lock);
    for (int i = 0; i < MAX_IEC && !w; i++)
        if (!atomic_load(&g_iec[i].o)) w = &g_iec[i];
    if (w) {
        w->fns = (struct iec_fns){ o->write, o->get_render_position, o->get_presentation_position, o->flush,
                                   o->common.standby, in_stock(o->get_latency) ? o->get_latency : NULL };
        if (!g_iec_fns.write) g_iec_fns = w->fns;
        atomic_store(&w->dolby, false);
        w->lat = 0;
        pthread_mutex_lock(&w->lock);
        iecpos_init(&w->p, rate);
        w->frames = w->skipped = 0;
        pthread_mutex_unlock(&w->lock);
        atomic_store_explicit(&w->o, o, memory_order_release);
        o->write = iec_write;
        o->get_render_position = iec_get_render_position;
        o->get_presentation_position = iec_get_presentation_position;
        if (o->flush) o->flush = iec_flush;
        o->common.standby = iec_standby;
    }
    pthread_mutex_unlock(&g_iec_lock);
}

/* Restore the callbacks before the HAL releases the stream. */
EXPORT void iec_detach(struct audio_stream_out *o)
{
    pthread_mutex_lock(&g_iec_lock);
    struct iec_out *w = iec_find(o);
    uint64_t frames = 0, skipped = 0, bridged = 0, queue = 0;
    uint32_t rate = 1;
    int counts = 0, dolby = 0;
    if (w) {
        o->write = w->fns.write;
        o->get_render_position = w->fns.render;
        o->get_presentation_position = w->fns.pres;
        o->flush = w->fns.flush;
        o->common.standby = w->fns.standby;
        pthread_mutex_lock(&w->lock);
        frames = w->frames;
        skipped = w->skipped;
        bridged = w->p.bridged;
        queue = w->p.qn;
        rate = w->p.rate;
        counts = w->p.nc_in_stock;
        dolby = atomic_load(&w->dolby);
        pthread_mutex_unlock(&w->lock);
        atomic_store(&w->o, NULL);
    }
    pthread_mutex_unlock(&g_iec_lock);
    if (w)
        LOGI("iecpos: stream %p closed (%s): %llu ms taken, %llu ms outside codec bursts, HAL queue %llu ms, longest stock "
             "stall bridged %llu ms, stock counts pause %d", (void *)o, dolby ? "DD/DD+ position" : "stock position",
             (unsigned long long)(frames * 1000 / rate), (unsigned long long)(skipped * 1000 / rate),
             (unsigned long long)(queue * 1000 / rate), (unsigned long long)(bridged * 1000 / rate), counts);
}

EXPORT unsigned iec_active(void)
{
    unsigned count = 0;
    for (int i = 0; i < MAX_IEC; i++)
        if (atomic_load(&g_iec[i].o)) count++;
    return count;
}
