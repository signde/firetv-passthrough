/* Host check of iecpos.c against a model of the stock HAL's DD+ route and of Kodi's IEC sink, plus standby, stock
 * stalls (late and dropped frames) and the pause-burst self-check:
 *   cc -O2 -Wall -Wextra -o iecpos_test iecpos_test.c iecpos.c && ./iecpos_test
 * Kodi (Piers) calls the sink stuck after 13 packets of 32 ms with the head position not moving. */
#include "iecpos.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RATE 192000u
#define PKT 6144u      /* one E-AC-3 burst: 32 ms at 192 kHz */
#define CHUNK 4096u    /* AudioFlinger's write to the HAL */
#define AT_CAP 30720u  /* Kodi's AudioTrack buffer, 160 ms */
#define MS (RATE / 1000)

enum { ZERO, PAUSE, CODEC };
enum { MS12, DROPSTART, NEVER, BYPASS };

static uint8_t pkt_bytes[3][PKT * 4];
static uint32_t rng = 1;

static void make_packets(void)
{
    uint8_t *z = pkt_bytes[ZERO], *p = pkt_bytes[PAUSE], *c = pkt_bytes[CODEC];
    memset(z, 0, PKT * 4);
    memset(p, 0, PKT * 4);
    for (uint32_t b = 0; b < PKT; b += 4) { /* Kodi's PackPause: a pause burst every 4 frames */
        uint8_t *h = p + b * 4;
        h[0] = 0x72; h[1] = 0xF8; h[2] = 0x1F; h[3] = 0x4E; h[4] = 3; h[6] = 32; h[8] = 0x80; h[9] = 0x0C;
    }
    memset(c, 0, PKT * 4);
    c[0] = 0x72; c[1] = 0xF8; c[2] = 0x1F; c[3] = 0x4E; c[4] = 0x15; c[6] = 0xD0; c[7] = 0x07;
    for (uint32_t i = 8; i < 8 + 2000; i++) { rng = rng * 1103515245u + 12345u; c[i] = (uint8_t)(rng >> 16); }
    /* a false preamble on a frame boundary inside the payload must not end the burst */
    c[400] = 0x72; c[401] = 0xF8; c[402] = 0x1F; c[403] = 0x4E; c[404] = 3; c[405] = 0;
}

struct frame_run { int type; uint32_t n; };

struct sim {
    int hal, stock_only;
    struct frame_run q[4096]; /* Kodi's packets in the AudioTrack */
    int qh, qt;
    uint32_t at, off;
    uint64_t written;
    int af_started;
    int configured;           /* the HAL model */
    uint64_t queue, presented, dropped;
    int64_t play_from;
    uint64_t stock_raw, stock_ns;
    struct iecpos p;          /* the wrapper */
    uint64_t head_prev;
    int stuck, max_stuck;
    double err_lo, err_hi, end_err, max_delay_ms;
};

static void kodi_write(struct sim *s, int type)
{
    s->q[s->qt].type = type;
    s->q[s->qt].n = PKT;
    s->qt = (s->qt + 1) % 4096;
    s->at += PKT;
    s->written += PKT;
}

/* AudioFlinger hands a chunk to the HAL: the wrapper scans and counts it, then the HAL model takes it */
static int af_write(struct sim *s, uint64_t t_ms)
{
    if (s->at < CHUNK) return 0;
    uint32_t codec = 0;
    for (uint32_t l = CHUNK, k = s->off, h = (uint32_t)s->qh; l; k = 0, h = (h + 1) % 4096) {
        uint32_t take = s->q[h].n - k < l ? s->q[h].n - k : l;
        if (s->q[h].type == CODEC) codec += take;
        l -= take;
    }
    int decodes = s->hal == MS12 || (s->hal == DROPSTART && t_ms >= 500);
    if (s->hal == BYPASS ? s->queue > 100 * MS : codec && decodes && s->configured && s->queue > 100 * MS) return 0;
    static uint8_t buf[CHUNK * 4];
    for (uint32_t left = CHUNK, o = 0; left; ) {
        struct frame_run *r = &s->q[s->qh];
        uint32_t take = r->n - s->off < left ? r->n - s->off : left;
        memcpy(buf + o * 4, pkt_bytes[r->type] + s->off * 4, take * 4);
        o += take; left -= take; s->off += take;
        if (s->off == r->n) { s->off = 0; s->qh = (s->qh + 1) % 4096; }
    }
    s->at -= CHUNK;
    if (!s->stock_only) {
        uint32_t nc = iecpos_scan(&s->p, buf, CHUNK);
        iecpos_start(&s->p, CHUNK);
        iecpos_wrote(&s->p, CHUNK, nc, t_ms * 1000000ull);
    }
    if (s->hal == BYPASS) { /* every frame queued and played: the count includes pause bursts and zeros */
        if (!s->play_from) s->play_from = (int64_t)t_ms + 60;
        s->queue += CHUNK;
    } else if (codec && decodes) {
        if (!s->configured) { s->configured = 1; s->play_from = (int64_t)t_ms + 100; }
        else if (!s->queue && s->play_from < (int64_t)t_ms) s->play_from = (int64_t)t_ms + 20;
        s->queue += codec;
        s->dropped += CHUNK - codec;
    } else {
        s->dropped += CHUNK; /* the HAL drops what MS12 cannot decode, at once */
        return 1;
    }
    s->stock_raw = s->presented; /* hw_write: decoded minus the ALSA delay, as of this write */
    s->stock_ns = t_ms * 1000000ull;
    return 1;
}

static void hal_play(struct sim *s, uint64_t t_ms)
{
    if (s->play_from && (int64_t)t_ms >= s->play_from && s->queue) {
        uint64_t k = s->queue < MS ? s->queue : MS;
        s->queue -= k;
        s->presented += k;
    }
}

/* Kodi's GetDelay after each packet; the head position is the render position. The error is against what the stock
 * position would say if it also counted the frames the HAL dropped (its own count is a sample at its last write). */
static void kodi_delay(struct sim *s, uint64_t t_ms, int settled)
{
    uint64_t ts, head = s->stock_raw;
    if (!s->stock_only) head = iecpos_eval(&s->p, s->stock_raw > 0, s->stock_raw, s->stock_ns, t_ms * 1000000ull, &ts);
    if (head == s->head_prev) s->stuck++;
    else { s->stuck = 0; s->head_prev = head; }
    if (s->stuck > s->max_stuck) s->max_stuck = s->stuck;
    uint64_t truth = s->hal == BYPASS ? s->stock_raw : s->stock_raw + s->dropped;
    double err = ((double)head - (double)truth) / MS, delay = (double)(s->written - head) / MS;
    if (settled && err < s->err_lo) s->err_lo = err;
    if (settled && err > s->err_hi) s->err_hi = err;
    if (t_ms > 24000) s->end_err = err;
    if (delay > s->max_delay_ms) s->max_delay_ms = delay;
    if (!s->stock_only && head > s->p.f) { printf("FAIL head past the frames taken\n"); exit(1); }
}

/* Kodi's packets: silence first, a 5 s pause, a seek with 300 ms of sync silence */
static int script(uint64_t t)
{
    if (t >= 10000 && t < 15000) return PAUSE;
    if (t >= 20000 && t < 20300) return PAUSE;
    return CODEC;
}

static int run(int hal, int stock_only, const char *name, double lo, double hi)
{
    static struct sim s;
    memset(&s, 0, sizeof(s));
    s.hal = hal;
    s.stock_only = stock_only;
    s.err_lo = 1e9;
    s.err_hi = -1e9;
    iecpos_init(&s.p, RATE);
    for (int i = 0; i < 5; i++) kodi_write(&s, i ? CODEC : ZERO); /* Kodi fills the AudioTrack at once */
    uint64_t next_pkt = 32;
    for (uint64_t t = 1; t < 25000; t++) {
        hal_play(&s, t);
        if (!s.af_started && s.at >= AT_CAP) s.af_started = 1;
        if (s.af_started) while (af_write(&s, t)) {}
        if (t >= next_pkt && s.at + PKT <= AT_CAP + 32) {
            kodi_write(&s, script(t));
            next_pkt = t + 32;
            kodi_delay(&s, t, (t > 2000 && t < 10000) || (t > 17000 && t < 20000) || t > 22000);
        }
    }
    int pass = stock_only ? s.max_stuck >= 13 /* the stock position alone: the stall this fixes */
                          : s.max_stuck < 13 && s.err_lo >= lo && s.err_hi <= hi && s.max_delay_ms < 400;
    printf("%s %-36s longest stuck %3d packets, settled error %7.1f..%6.1f ms (end %6.1f), largest delay %7.1f ms, "
           "stock counts pause %d\n", pass ? "PASS" : "FAIL", name, s.max_stuck, s.err_lo, s.err_hi, s.end_err,
           s.max_delay_ms, s.p.nc_in_stock);
    return pass;
}

static int classify(void)
{
    static struct iecpos p;
    iecpos_init(&p, RATE);
    int ok = 1;
    /* a codec burst split at every size, then a pause packet, then zeros */
    for (uint32_t cut = 1; cut < PKT && ok; cut += 509) {
        iecpos_flush(&p, 0);
        uint32_t nc = iecpos_scan(&p, pkt_bytes[CODEC], cut);
        nc += iecpos_scan(&p, pkt_bytes[CODEC] + cut * 4, PKT - cut);
        nc += iecpos_scan(&p, pkt_bytes[PAUSE], PKT);
        uint32_t nz = iecpos_scan(&p, pkt_bytes[ZERO], PKT);
        if (nc != PKT || nz != PKT || !p.dolby) { printf("FAIL classify cut %u: %u %u\n", cut, nc, nz); ok = 0; }
    }
    /* a burst whose Pa Pb is the last frame of a write */
    static uint8_t two[2 * PKT * 4];
    memcpy(two, pkt_bytes[ZERO], PKT * 4);
    memcpy(two + PKT * 4, pkt_bytes[CODEC], PKT * 4);
    iecpos_flush(&p, 0);
    uint32_t nc = iecpos_scan(&p, two, PKT + 1);
    nc += iecpos_scan(&p, two + (PKT + 1) * 4, PKT - 1);
    if (nc != PKT) { printf("FAIL straddled preamble: %u\n", nc); ok = 0; }
    /* DTS type IV subtype 4: 8192 frames */
    static uint8_t dts[8192 * 4 + 64];
    memset(dts, 0, sizeof(dts));
    dts[0] = 0x72; dts[1] = 0xF8; dts[2] = 0x1F; dts[3] = 0x4E; dts[4] = 0x11; dts[5] = 4;
    iecpos_flush(&p, 0);
    nc = iecpos_scan(&p, dts, 8192 + 16);
    if (nc != 16 || p.dolby) { printf("FAIL dts type IV: %u\n", nc); ok = 0; }
    /* Real Pc identifies the stream; a leading pause or a split preamble cannot. */
    uint8_t header[] = {0x72, 0xf8, 0x1f, 0x4e, 0, 0, 0, 0};
    for (unsigned type = 0; type < 32; type++) {
        iecpos_init(&p, RATE);
        iecpos_scan(&p, pkt_bytes[PAUSE], PKT);
        header[4] = type;
        iecpos_scan(&p, header, 1);
        if (p.dolby) ok = 0;
        iecpos_scan(&p, header + 4, 1);
        if (p.dolby != (type == 1 || type == 21)) ok = 0;
    }
    printf("%s classify (split bursts, pause bursts, zeros, DTS type IV)\n", ok ? "PASS" : "FAIL");
    return ok;
}

static int restart(void)
{
    static struct iecpos p;
    iecpos_init(&p, RATE);
    uint64_t ts, pos = 0, prev = 0;
    int ok = 1;
    for (uint64_t t = 1; t < 4000; t++) {
        if (t % 21 == 0) { iecpos_start(&p, CHUNK); iecpos_wrote(&p, CHUNK, 0, t * 1000000ull); }
        uint64_t raw = t < 100 ? 0 : t < 2000 ? (t - 100) * MS : (t - 2000) * MS + 50; /* routing restarts the count */
        pos = iecpos_eval(&p, raw > 0, raw, t * 1000000ull, t * 1000000ull, &ts);
        if (pos < prev) ok = 0;
        prev = pos;
    }
    double err = ((double)pos - (double)(3900 * MS)) / MS;
    if (err > 25 || err < -25) ok = 0;
    printf("%s stock count restart: position kept moving, end error %.1f ms\n", ok ? "PASS" : "FAIL", err);
    return ok;
}

/* a 1 ms step of a HAL with a 100 ms queue that takes a chunk every 21 ms; returns the stock count it would show */
struct hal1 { struct iecpos p; uint64_t t, taken, shown_from, dropped; int max_flat, flat; uint64_t last; };

static void hal1_step(struct hal1 *h, uint32_t nc, uint64_t raw)
{
    uint64_t ts;
    h->t++;
    if (h->t % 21 == 0) { iecpos_start(&h->p, CHUNK); iecpos_wrote(&h->p, CHUNK, nc, h->t * 1000000ull); h->taken += CHUNK; }
    uint64_t pos = iecpos_eval(&h->p, raw > 0, raw, h->t * 1000000ull, h->t * 1000000ull, &ts);
    h->flat = pos == h->last ? h->flat + 1 : 0;
    if (h->flat > h->max_flat) h->max_flat = h->flat;
    h->last = pos;
}

/* a standby: the render position starts again, the presentation position counts on from all the frames taken, and a
 * stock count that then catches up the queue the HAL dropped is not counted twice */
static int standby(void)
{
    static struct hal1 h;
    memset(&h, 0, sizeof(h));
    iecpos_init(&h.p, RATE);
    iecpos_latency(&h.p, 85);
    uint64_t raw = 0;
    while (h.t < 2000) { raw = h.taken > 100 * MS ? h.taken - 100 * MS : 0; hal1_step(&h, 0, raw); }
    uint64_t before = h.taken;
    iecpos_standby(&h.p, raw);
    int ok = h.p.base == before && h.p.pos == 0;
    h.taken = 0;
    while (h.t < 3000) { raw = before + (h.taken > 100 * MS ? h.taken - 100 * MS : 0); hal1_step(&h, 0, raw); }
    double err = ((double)h.p.pos - (double)(h.taken - 100 * MS)) / MS;
    ok &= err > -35 && err < 5 && h.max_flat < 250;
    printf("%s standby: presentation from %.0f ms on, render error %.1f ms after 1 s\n", ok ? "PASS" : "FAIL",
           (double)before / MS, err);
    return ok;
}

/* the stock stands still 1 s while codec frames go in: late (it then catches up) or dropped (it never counts them) */
static int stall(int late)
{
    static struct hal1 h;
    memset(&h, 0, sizeof(h));
    iecpos_init(&h.p, RATE);
    iecpos_latency(&h.p, 85);
    uint64_t raw = 0, frozen = 0, drop = 0;
    while (h.t < 6000) {
        uint64_t truth = h.taken > 100 * MS ? h.taken - 100 * MS : 0;
        if (h.t >= 2000 && h.t < 3000) { if (!frozen) frozen = raw; raw = frozen; if (!late) drop = truth - frozen; }
        else raw = truth - drop;
        hal1_step(&h, 0, raw);
    }
    uint64_t truth = h.taken - 100 * MS;   /* frames presented, the dropped ones counted as passed */
    double err = ((double)h.p.pos - (double)truth) / MS;
    int ok = h.max_flat < 300 && (late ? err > -5 && err < 35 : err > -130 && err < 35);
    printf("%s stock stall of 1 s, frames %s: longest flat %d ms, end error %.1f ms\n", ok ? "PASS" : "FAIL",
           late ? "late" : "dropped", h.max_flat, err);
    return ok;
}

/* pause bursts the HAL takes at once, with MS12's last output a moment later, must not read as a route that counts
 * them; one whose count runs on through 1 s of pause bursts must */
static int pause_check(void)
{
    static struct hal1 h;
    int ok = 1;
    for (int counts = 0; counts < 2; counts++) {
        memset(&h, 0, sizeof(h));
        iecpos_init(&h.p, RATE);
        uint64_t raw = 0, ts;
        while (h.t < 1000) { raw = h.taken > 100 * MS ? h.taken - 100 * MS : 0; hal1_step(&h, 0, raw); }
        for (int i = 0; i < 20; i++) { iecpos_start(&h.p, CHUNK); iecpos_wrote(&h.p, CHUNK, CHUNK, h.t * 1000000ull); }
        uint64_t at = raw;
        while (h.t < 2200) {
            raw = counts ? at + (h.t - 1000) * MS : h.t < 1060 ? at : at + 60 * MS;
            h.t++;
            iecpos_eval(&h.p, 1, raw, h.t * 1000000ull, h.t * 1000000ull, &ts);
        }
        ok &= h.p.nc_in_stock == counts;
    }
    printf("%s pause bursts dropped at once vs a count that runs on through them\n", ok ? "PASS" : "FAIL");
    return ok;
}

static void bench(void)
{
    static struct iecpos p;
    iecpos_init(&p, RATE);
    for (int t = 0; t < 3; t++) {
        clock_t c0 = clock();
        uint64_t sum = 0;
        for (int i = 0; i < 20000; i++) sum += iecpos_scan(&p, pkt_bytes[t] + (i & 1) * 8192, CHUNK);
        double us = (double)(clock() - c0) / CLOCKS_PER_SEC * 1e6 / 20000;
        printf("scan of one 16 KB write (%s): %.2f us on this host (%llu)\n", t == ZERO ? "zeros" : t == PAUSE ? "pause bursts" : "E-AC-3",
               us, (unsigned long long)sum);
    }
}

int main(void)
{
    make_packets();
    int ok = classify();
    ok &= restart();
    ok &= standby();
    ok &= stall(1);
    ok &= stall(0);
    ok &= pause_check();
    ok &= run(MS12, 1, "stock position alone", 0, 0);
    ok &= run(MS12, 0, "DD+ on the MS12 route", -2, 2);
    ok &= run(DROPSTART, 0, "HAL drops the first 500 ms of DD+", -165, 2);
    ok &= run(NEVER, 0, "HAL never decodes", -175, 2);
    ok &= run(BYPASS, 0, "route that counts every frame", -2, 35);
    bench();
    return ok ? 0 : 1;
}
