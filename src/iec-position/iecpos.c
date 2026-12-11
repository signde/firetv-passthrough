#include "iecpos.h"

#include <string.h>

/* Codec frames the stock has not counted, past what the HAL may hold, count anyway: its own latency plus 96 ms for
 * MS12 and a write, 160 ms at least (its start, format detection to first output, took about 130 ms) and 500 ms at most.
 * Kodi calls a sink stuck after 400 ms of packets, 160 ms of them buffered. */
#define QUEUE_MS 160
#define QUEUE_MAX_MS 500
#define NS 1000000000ull
#define MS 1000000ull

static const uint8_t PRE[4] = { 0x72, 0xF8, 0x1F, 0x4E };

static uint64_t umin(uint64_t a, uint64_t b) { return a < b ? a : b; }
static uint64_t sub0(uint64_t a, uint64_t b) { return a > b ? a - b : 0; }

void iecpos_init(struct iecpos *p, uint32_t rate)
{
    memset(p, 0, sizeof(*p));
    p->rate = rate ? rate : 48000;
    p->qn = (uint64_t)p->rate * QUEUE_MS / 1000;
}

static void epoch(struct iecpos *p, uint64_t stock_raw, uint64_t base)
{
    struct iecpos keep = *p;
    iecpos_init(p, keep.rate);
    p->dolby = keep.dolby;
    p->qn = keep.qn;
    p->nc_in_stock = keep.nc_in_stock;
    p->bridged = keep.bridged;
    p->s_prev = stock_raw;
    p->rebase = stock_raw != 0;
    p->base = base;
}

void iecpos_flush(struct iecpos *p, uint64_t stock_raw) { epoch(p, stock_raw, 0); }

void iecpos_latency(struct iecpos *p, uint32_t ms)
{
    uint64_t q = ms + 96ull;
    p->qn = (uint64_t)p->rate * (q < QUEUE_MS ? QUEUE_MS : q > QUEUE_MAX_MS ? QUEUE_MAX_MS : q) / 1000;
}

void iecpos_standby(struct iecpos *p, uint64_t stock_raw) { epoch(p, stock_raw, p->base + p->f); }

/* a codec burst's repetition period in frames (IEC 61937-3, -5, -9); 0 for null and pause bursts */
static uint32_t burst_frames(struct iecpos *p, uint8_t pc_lo, uint8_t pc_hi)
{
    uint8_t type = pc_lo & 0x1f;
    if (type != 0 && type != 3)
        p->dolby = type == 1 || type == 21;
    switch (type) {
    case 0: case 3: return 0;
    case 1: return 1536;
    case 11: return 512;
    case 12: return 1024;
    case 13: return 2048;
    case 17: return 512u << ((pc_hi & 7) > 5 ? 5 : (pc_hi & 7));
    case 21: return 6144;
    case 22: return 15360;
    default: return 1024;
    }
}

uint32_t iecpos_scan(struct iecpos *p, const uint8_t *d, uint32_t n)
{
    uint32_t nc = 0, i = 0;
    if (p->pend && n) {
        uint32_t r = burst_frames(p, d[0], d[1]);
        p->pend = 0;
        if (r) p->cover = r - 1;
        else nc++;
    }
    while (i < n) {
        if (p->cover) {
            uint32_t k = n - i < p->cover ? n - i : p->cover;
            p->cover -= k;
            i += k;
            continue;
        }
        const uint8_t *q = d + 4 * (size_t)i, *end = d + 4 * (size_t)n;
        uint32_t j = n;
        while ((q = memchr(q, PRE[0], (size_t)(end - q))) && end - q >= 4) {
            if (!((q - d) & 3) && !memcmp(q, PRE, 4)) { j = (uint32_t)((q - d) / 4); break; }
            q++;
        }
        nc += j - i;
        i = j;
        if (i == n) break;
        if (i + 1 == n) { p->pend = 1; break; }
        uint32_t r = burst_frames(p, d[4 * i + 4], d[4 * i + 5]);
        if (r) p->cover = r;
        else { nc++; i++; }
    }
    return nc;
}

void iecpos_start(struct iecpos *p, uint32_t n) { p->inflight = n; }

void iecpos_wrote(struct iecpos *p, uint32_t n, uint32_t nc, uint64_t now_ns)
{
    p->inflight = 0;
    p->f += n;
    p->nc += nc;
    if (n > nc) { p->f_codec = p->f; p->t_codec = now_ns; p->nc_adv = 0; }
    if (!p->t_ns) p->t_ns = now_ns;
}

uint64_t iecpos_eval(struct iecpos *p, int ok, uint64_t raw, uint64_t raw_ns, uint64_t now_ns, uint64_t *ts_ns)
{
    uint64_t dt = p->t_ns && now_ns > p->t_ns ? now_ns - p->t_ns : 0;
    if (dt > 10 * NS) dt = 10 * NS;
    uint64_t step = p->rate * dt / NS, d = 0, grace = (uint64_t)p->rate * QUEUE_MS / 1000;
    p->t_ns = now_ns;
    if (ok && raw) {
        if (p->rebase && raw > p->s_prev) {
            /* its first rise after an epoch it did not restart for may catch up what the HAL dropped then: a new base */
            p->rebase = 0;
            p->s_prev = raw;
        } else if (raw >= p->s_prev) {
            d = raw - p->s_prev;
            p->s_prev = raw;
        } else if (p->s_prev - raw >= p->rate / 4) {
            /* a count that starts again (routing, MS12 set up again) is progress; a small step back is jitter */
            d = raw < 2ull * p->rate ? raw : 0;
            p->s_prev = raw;
            p->rebase = 0;
        }
        d = umin(d, sub0(p->f + p->inflight, p->s));   /* it never presents more than it took */
    }
    uint64_t np = p->nc_in_stock ? 0 : p->nc;
    if (d) {
        /* still moving well into a run of pause bursts or zeros only: this route counts them itself */
        if (!p->nc_in_stock && p->f > p->f_codec + grace && now_ns > p->t_codec + QUEUE_MS * MS &&
            (p->nc_adv += d) > p->rate / 4) {
            p->nc_in_stock = 1;
            p->kc = umin(p->kr, np + p->kc);
            np = 0;
        }
        p->s += d;
    }
    /* frames taken past the HAL's queue that the stock has not counted: dropped, or late and counted when the stock
     * catches up (then this shrinks as it moves, so nothing is counted twice) */
    uint64_t ex = sub0(sub0(p->nc_in_stock ? p->f : p->f - p->nc, p->s), p->qn);
    if (ex > p->bridged) p->bridged = ex;
    if (p->nc_in_stock) p->kc -= umin(p->kc, step / 16);
    uint64_t k = np + p->kc + ex;
    /* what is counted beside the stock never goes past what the stock write took */
    if (p->s + k > p->f) {
        k = sub0(p->f, p->s);
        if (p->kc > k) p->kc = k;
    }
    /* at most at twice real time: Kodi writes pause bursts at 2x once its delay is up to its buffer, so its delay stays
     * put when the HAL drops them at once, and it never writes them back to back for long */
    p->kr = umin(p->kr + 2 * step, k);
    uint64_t c = p->s + p->kr;
    if (c > p->pos) p->pos = c;
    int fresh = ok && raw && raw_ns && raw_ns <= now_ns && now_ns - raw_ns < NS / 10;
    uint64_t ts = fresh && !ex && p->kr == k && p->pos == c ? raw_ns : now_ns;
    if (ts < p->ts_ns) ts = p->ts_ns;
    p->ts_ns = ts;
    if (ts_ns) *ts_ns = ts;
    return p->pos;
}
