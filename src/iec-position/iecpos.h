#pragma once
/* Position model for two-channel IEC 61937. The Cube's Dolby route may omit pause bursts
 * and zeros from its position. The stream adapter uses this model only after identifying
 * Dolby Digital or Dolby Digital Plus. The caller serializes access. */
#include <stdint.h>

struct iecpos {
    uint32_t rate;       /* IEC frames per second */
    int dolby;           /* Last identified codec burst was AC-3 or E-AC-3. Padding has no codec identity. */
    uint32_t cover;      /* frames left in the current codec burst (writer thread only) */
    int pend;            /* the last frame written was a burst's Pa Pb (writer thread only) */
    uint32_t inflight;   /* frames of the stock write in progress */
    uint64_t f, nc;      /* frames the stock write took this epoch; of those, outside codec bursts */
    uint64_t f_codec, t_codec; /* f and the time when a codec frame was last taken */
    uint64_t s, s_prev;  /* stock progress this epoch; the last raw stock count */
    int rebase;          /* the stock count did not restart with the epoch: its next change is a new base */
    uint64_t qn;         /* frames taken that the stock may not have counted yet: the HAL's queue */
    uint64_t kc, kr;     /* frames counted beside the stock: frozen (see nc_in_stock), and reported so far */
    uint64_t pos, t_ns, ts_ns;
    uint64_t nc_adv;     /* stock progress during the current run with no codec frames, once that run is long */
    uint64_t base;       /* presentation frames of earlier epochs since open or flush */
    int nc_in_stock;     /* this route's stock count includes pause bursts and zeros */
    uint64_t bridged;    /* most frames counted past the stock while it stood still (for the close log) */
};

void iecpos_init(struct iecpos *p, uint32_t rate);
/* a new epoch; stock_raw is the stock count right after it. A flush restarts both positions at 0; a standby restarts
 * the render position, and the presentation position counts on from all the frames taken (the HAL dropped the rest) */
void iecpos_flush(struct iecpos *p, uint64_t stock_raw);
void iecpos_standby(struct iecpos *p, uint64_t stock_raw);
/* the stock's own latency, read once it has written: sets the queue the stock may trail what it took by */
void iecpos_latency(struct iecpos *p, uint32_t ms);
/* frames outside codec bursts among n frames of 16-bit stereo IEC 61937 */
uint32_t iecpos_scan(struct iecpos *p, const uint8_t *d, uint32_t n);
/* around each stock write: n frames handed to it; then the n it took, nc of them outside codec bursts */
void iecpos_start(struct iecpos *p, uint32_t n);
void iecpos_wrote(struct iecpos *p, uint32_t n, uint32_t nc, uint64_t now_ns);
/* render position (this epoch) by now; ok/raw/raw_ns: the stock presentation position; *ts_ns: when that count was
 * presented. The presentation position is base + the result. */
uint64_t iecpos_eval(struct iecpos *p, int ok, uint64_t raw, uint64_t raw_ns, uint64_t now_ns, uint64_t *ts_ns);
