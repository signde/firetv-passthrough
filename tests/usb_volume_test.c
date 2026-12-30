/* Host test of the direct USB output's volume (src/usb-volume.c): sh tests/usb-volume.sh
 * The volume code is compiled into this file, with a stand-in for the driver's stream. */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/usb-volume.c"

struct volume usb_volumes[STREAMS];
static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

struct fake { struct stream s; uint32_t format, rate; uint8_t got[1 << 20]; size_t size; int calls, result; };
static uint32_t get_rate(const struct stream *s) { return ((const struct fake *)s)->rate; }
static uint32_t get_format(const struct stream *s) { return ((const struct fake *)s)->format; }
static int no_volume(struct stream *s, uint32_t l, uint32_t r) { (void)s; (void)l; (void)r; return -38; }
static int driver_write(struct stream *s, const void *p, size_t n) {
  struct fake *f = (struct fake *)s;
  f->calls++;
  if (p && f->size + n <= sizeof(f->got)) { memcpy(f->got + f->size, p, n); f->size += n; }
  return f->result ? f->result : (int)n;
}
static struct fake *make(uint32_t format, uint32_t rate, uint32_t channels) {
  struct fake *f = calloc(1, sizeof(*f));
  f->s.get_sample_rate = get_rate; f->s.get_format = get_format;
  f->s.set_volume = no_volume; f->s.write = driver_write;
  f->format = format; f->rate = rate;
  CHECK(usb_volume_open(&f->s, channels, 0, 0) == 0);
  return f;
}
static uint32_t bits(float v) { uint32_t b; memcpy(&b, &v, 4); return b; }
static void volume(struct fake *f, float l, float r) { CHECK(f->s.set_volume(&f->s, bits(l), bits(r)) == 0); }
static int32_t get(const uint8_t *p, uint32_t format) { /* a sample as the upper bits of 32 */
  int32_t v;
  switch (format) {
    case 1: return (int32_t)(((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 24));
    case 6: return (int32_t)(((uint32_t)p[0] << 8) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 24));
    case 4: memcpy(&v, p, 4); return (int32_t)((uint32_t)v << 8);
    default: memcpy(&v, p, 4); return v;
  }
}
static void put(uint8_t *p, uint32_t format, int32_t v) {
  uint32_t u = (uint32_t)v;
  switch (format) {
    case 1: p[0] = u >> 16; p[1] = u >> 24; break;
    case 6: p[0] = u >> 8; p[1] = u >> 16; p[2] = u >> 24; break;
    case 4: v >>= 8; memcpy(p, &v, 4); break;
    default: memcpy(p, &v, 4);
  }
}
static int32_t noise(void) { static uint32_t x = 7; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (int32_t)x; }
static const uint32_t formats[] = {1, 3, 4, 6};
#define FRAMES 48000

/* Writes `frames` frames of random samples, in a buffer of exactly their size, and keeps what went in. */
static uint8_t *play(struct fake *f, uint32_t channels, uint32_t frames, uint8_t *in) {
  size_t n = sample_bytes(f->format) * channels * frames, i;
  uint8_t *buffer = malloc(n);
  for (i = 0; i < frames * channels; i++) put(buffer + i * sample_bytes(f->format), f->format, noise());
  if (in) memcpy(in, buffer, n);
  CHECK(f->s.write(&f->s, buffer, n) == (int)n);
  free(buffer);
  return in;
}

static void full_volume(void) {
  uint32_t k, i;
  puts("at full volume every sample is untouched, in each format");
  for (k = 0; k < 4; k++) {
    struct fake *f = make(formats[k], 96000, 2);
    uint8_t *in = malloc(8 * 9600);
    volume(f, 1.0f, 1.0f);
    for (i = 0; i < 5; i++) {
      size_t n = sample_bytes(formats[k]) * 2 * 9600;
      f->size = 0;
      play(f, 2, 9600, in);
      CHECK(f->size == n && !memcmp(f->got, in, n));
    }
    /* The balance to one side: the other side is untouched still. */
    volume(f, 1.0f, 0.3f);
    play(f, 2, 9600, NULL);
    f->size = 0;
    play(f, 2, 9600, in);
    for (i = 0; i < 2 * 9600; i += 2) if (get(f->got + i * sample_bytes(formats[k]), formats[k]) != get(in + i * sample_bytes(formats[k]), formats[k])) break;
    CHECK(i == 2 * 9600);
    free(in); usb_volume_close(&f->s); free(f);
  }
}

static void levels(void) {
  static const float at[] = {0.51f, 0.0141f, 0.001f, 0.9999f};
  uint32_t k, a, i, channels;
  puts("below it each sample is multiplied by the volume: rounded at 32 bits, with dither at 16 and 24");
  for (channels = 1; channels <= 4; channels += channels == 2 ? 2 : 1) for (k = 0; k < 4; k++) for (a = 0; a < 4; a++) {
    uint32_t size = sample_bytes(formats[k]), count = 9600 * channels;
    struct fake *f = make(formats[k], 48000, channels);
    uint8_t *in = malloc(size * count);
    double lsb = formats[k] == 1 ? 65536 : formats[k] == 3 ? 1 : 256, worst = 0, sum = 0, power = 0;
    volume(f, at[a], at[a] / 2);
    play(f, channels, 9600, in);
    for (i = 0; i < count; i++) {
      double g = floor((double)(i % channels & 1 ? at[a] / 2 : at[a]) * FULL) / FULL;
      double error = (get(f->got + i * size, formats[k]) - get(in + i * size, formats[k]) * g) / lsb;
      if (fabs(error) > worst) worst = fabs(error);
      sum += error; power += error * error;
    }
    CHECK(worst <= (formats[k] == 3 ? 0.5 : 1.5));
    CHECK(fabs(sum / count) < 0.03);
    /* Rounding alone: 1/12 of a step. With triangular dither: 3/12, whatever the signal is. */
    CHECK(fabs(power / count - (formats[k] == 3 ? 1 : 3) / 12.0) < 0.02);
    free(in); usb_volume_close(&f->s); free(f);
  }
}

static void quiet_signal(void) {
  int16_t tone[2 * FRAMES], *out;
  double c = 0, e = 0;
  struct fake *f = make(1, 48000, 2);
  int i;
  puts("a 16-bit tone below the last bit after the volume is still there, and silence stays silence");
  for (i = 0; i < FRAMES; i++) tone[2 * i] = tone[2 * i + 1] = (int16_t)lrint(100 * sin(2 * M_PI * 1000 * i / 48000.0));
  volume(f, 0.003f, 0.003f);
  f->s.write(&f->s, tone, sizeof(tone));
  out = (int16_t *)f->got;
  for (i = 0; i < FRAMES; i++) { c += out[2 * i] * sin(2 * M_PI * 1000 * i / 48000.0); e += out[2 * i]; }
  CHECK(fabs(2 * c / FRAMES - 0.3) < 0.02 && fabs(e / FRAMES) < 0.02);
  memset(tone, 0, sizeof(tone));
  f->size = 0;
  f->s.write(&f->s, tone, sizeof(tone));
  for (i = 0; i < 2 * FRAMES; i++) if (out[i] != 0) break;
  CHECK(i == 2 * FRAMES);
  usb_volume_close(&f->s); free(f);
}

static void clip(void) {
  struct fake *f = make(1, 48000, 2);
  int16_t top[2000], *out = (int16_t *)f->got;
  int i;
  puts("dither never wraps a full-scale sample around");
  for (i = 0; i < 2000; i++) top[i] = i & 1 ? -32768 : 32767;
  volume(f, 0.99999f, 0.99999f);
  f->s.write(&f->s, top, sizeof(top));
  for (i = 0; i < 2000; i++) if (i & 1 ? out[i] > -32700 : out[i] < 32700) break;
  CHECK(i == 2000);
  usb_volume_close(&f->s); free(f);
}

static void changes(void) {
  struct fake *f = make(3, 48000, 2);
  static int32_t steady[2 * 4800];
  int32_t *out = (int32_t *)f->got, last;
  int i, block;
  puts("a change takes 20 ms, without a jump, also when it changes again on the way, and ends exactly there");
#define STEADY() for (i = 0; i < 2 * 4800; i++) steady[i] = 1 << 30
  /* The first sound: right away at its volume. */
  volume(f, 0.25f, 0.25f);
  STEADY(); f->size = 0; f->s.write(&f->s, steady, 2 * 100 * 4);
  CHECK(out[0] == 1 << 28 && out[199] == 1 << 28);
  /* Up to full, in writes of 7 frames; and back to a hundredth half way. */
  volume(f, 1.0f, 1.0f);
  f->size = 0;
  for (block = 0; block < 60; block++) { STEADY(); f->s.write(&f->s, steady, 2 * 7 * 4); }
  volume(f, 0.01f, 0.5f);
  for (block = 0; block < 300; block++) { STEADY(); f->s.write(&f->s, steady, 2 * 7 * 4); }
  last = 1 << 28;
  for (i = 0; i < 360 * 7; i++) {
    CHECK(abs(out[2 * i] - last) <= (1 << 30) / 960 + 1);
    last = out[2 * i];
    if (i == 419) CHECK(fabs(last / 1073741824.0 - (0.25 + 0.75 * 420 / 960)) < 0.001);
    if (i == 420 + 959) CHECK(last == times(1 << 30, fixed(bits(0.01f))) && out[2 * i + 1] == 1 << 29);
  }
  CHECK(last == times(1 << 30, fixed(bits(0.01f))));
  /* Up to full: from the 960th frame on untouched again. */
  volume(f, 1.0f, 1.0f);
  STEADY(); f->size = 0; f->s.write(&f->s, steady, 2 * 4800 * 4);
  CHECK(out[2 * 958] < 1 << 30);
  for (i = 2 * 959; i < 2 * 4800; i++) if (out[i] != 1 << 30) break;
  CHECK(i == 2 * 4800);
  /* Muted: exact zeros after the ramp. */
  volume(f, 0.0f, 0.0f);
  STEADY(); f->size = 0; f->s.write(&f->s, steady, 2 * 4800 * 4);
  for (i = 2 * 960; i < 2 * 4800; i++) if (out[i] != 0) break;
  CHECK(i == 2 * 4800 && out[0] > 0);
  usb_volume_close(&f->s); free(f);
}

static void first_volume(void) {
  struct fake *f = make(3, 48000, 2);
  int32_t block[2 * 960], *out = (int32_t *)f->got;
  int i;
  puts("nothing is heard before the first volume, and it is reported when none came");
  for (i = 0; i < 2 * 960; i++) block[i] = 1 << 30;
  f->s.write(&f->s, block, sizeof(block));
  for (i = 0; i < 2 * 960; i++) if (out[i] != 0) break;
  CHECK(i == 2 * 960);
  CHECK(usb_volume_close(&f->s) == 1);
  CHECK(usb_volume_open(&f->s, 2, 0, 0) == 0 && f->s.write == write_scaled);
  CHECK(usb_volume_close(&f->s) == 0); /* never played */
  CHECK(usb_volume_open(&f->s, 2, 0, 0) == 0);
  volume(f, 1.0f, 1.0f);
  for (i = 0; i < 2 * 960; i++) block[i] = 1 << 30;
  f->size = 0;
  f->s.write(&f->s, block, sizeof(block));
  CHECK(out[0] == 1 << 30 && usb_volume_close(&f->s) == 0);
  free(f);
}

static void line_output(void) {
  uint32_t k, i;
  puts("as a line output: every volume counts as full, untouched, but what is muted stays silent");
  for (k = 0; k < 4; k++) {
    struct fake *f = make(formats[k], 44100, 2);
    size_t n = sample_bytes(formats[k]) * 2 * 4410;
    uint8_t *in = malloc(n);
    static const float at[] = {1.0f, 0.0141f, 0.5f, 0.0000001f};
    usb_volume_close(&f->s);
    CHECK(usb_volume_open(&f->s, 2, 1, 0) == 0);
    f->s.write(&f->s, memset(in, 1, n), n); /* no volume yet */
    for (i = 0; i < n; i++) if (f->got[i] != 0) break;
    CHECK(i == n);
    usb_volume_close(&f->s);
    CHECK(usb_volume_open(&f->s, 2, 1, 0) == 0);
    for (i = 0; i < 4; i++) {
      volume(f, at[i], at[i]);
      f->size = 0;
      play(f, 2, 4410, in);
      CHECK(f->size == n && !memcmp(f->got, in, n));
    }
    volume(f, 0, 0);
    play(f, 2, 4410, NULL);
    f->size = 0;
    play(f, 2, 4410, NULL);
    for (i = 0; i < n; i++) if (f->got[i] != 0) break;
    CHECK(i == n);
    free(in); usb_volume_close(&f->s); free(f);
  }
}

static void odd_calls(void) {
  struct fake *f = make(3, 48000, 2), *g[STREAMS], bad;
  int i;
  puts("empty writes pass through, more streams each have their own volume, and what isn't known is left alone");
  volume(f, 0.5f, 0.5f);
  CHECK(f->s.write(&f->s, NULL, 0) == 0 && f->calls == 1);
  CHECK(f->s.write(&f->s, NULL, 64) == 64 && f->calls == 2);
  for (i = 0; i < STREAMS - 1; i++) {
    int32_t x[2] = {1 << 20, 1 << 20};
    g[i] = make(3, 48000, 2);
    volume(g[i], 1.0f / (float)(1 << i), 0);
    g[i]->s.write(&g[i]->s, x, 8);
    CHECK(((int32_t *)g[i]->got)[0] == 1 << (20 - i) && ((int32_t *)g[i]->got)[1] == 0);
  }
  memset(&bad, 0, sizeof(bad));
  bad.s.get_sample_rate = get_rate; bad.s.get_format = get_format; bad.s.set_volume = no_volume; bad.s.write = driver_write;
  bad.format = 3; bad.rate = 48000;
  CHECK(usb_volume_open(&bad.s, 2, 0, 0) == 1 && bad.s.write == driver_write && bad.s.set_volume == no_volume);
  usb_volume_close(&g[0]->s);
  bad.format = 5;
  CHECK(usb_volume_open(&bad.s, 2, 0, 0) == 2 && bad.s.write == driver_write);
  bad.format = 3;
  CHECK(usb_volume_open(&bad.s, 0, 0, 0) == 3 && bad.s.write == driver_write);
  CHECK(usb_volume_open(&bad.s, 2, 0, 0) == 0 && bad.s.write == write_scaled);
  CHECK(usb_volume_close(&bad.s) == 0 && usb_volume_close(&bad.s) == 0 && usb_volume_close(NULL) == 0);
  for (i = 1; i < STREAMS - 1; i++) usb_volume_close(&g[i]->s);
  for (i = 0; i < STREAMS - 1; i++) free(g[i]);
  usb_volume_close(&f->s); free(f);
}

static void multiply(void) {
  int i;
  puts("the multiplication and the volume's conversion are exact");
  for (i = 0; i < 2000000; i++) {
    int32_t s = i < 10 ? LOWEST + i : i < 20 ? HIGHEST - i + 10 : noise() >> (i & 31), v = (int32_t)((uint32_t)noise() % (FULL + 1u));
    int64_t p = (int64_t)(s < 0 ? -(int64_t)s : s) * v + (1 << 29);
    int64_t want = s < 0 ? -(p >> 30) : p >> 30;
    if (times(s, v) != want) { CHECK(times(s, v) == want); break; }
  }
  for (i = 0; i <= 1000000; i++) {
    float v = (float)i / 1000000.0f;
    if (fixed(bits(v)) != (int32_t)((double)v * FULL)) { CHECK(fixed(bits(v)) == (int32_t)((double)v * FULL)); break; }
  }
  CHECK(usb_volume_check() == 0);
}

static struct fake *shared;
static int done;
static void *turn(void *unused) {
  float v = 0;
  (void)unused;
  while (!__atomic_load_n(&done, __ATOMIC_RELAXED)) { shared->s.set_volume(&shared->s, bits(v), bits(v)); v = v > 0.98f ? 0 : v + 0.013f; }
  return NULL;
}
static void two_threads(void) {
  pthread_t t;
  int32_t block[2 * 480], last = 0;
  int i, k;
  puts("the volume may change at any moment during a write: no jump, nothing past the sample");
  shared = make(3, 48000, 2);
  shared->s.set_volume(&shared->s, bits(0), bits(0));
  pthread_create(&t, NULL, turn, NULL);
  for (k = 0; k < 3000; k++) {
    for (i = 0; i < 2 * 480; i++) block[i] = 1 << 30;
    shared->size = 0;
    shared->s.write(&shared->s, block, sizeof(block));
    for (i = 0; i < 480 && k > 0; i++) {
      int32_t x = ((int32_t *)shared->got)[2 * i];
      if (x < 0 || x > 1 << 30 || abs(x - last) > (1 << 30) / 960 + 1) { CHECK(!"jump"); k = 3000; break; }
      last = x;
    }
    if (k == 0) last = ((int32_t *)shared->got)[2 * 479];
  }
  __atomic_store_n(&done, 1, __ATOMIC_RELAXED);
  pthread_join(t, NULL);
  usb_volume_close(&shared->s); free(shared);
}

/* A DAC without 32-bit samples: Android writes 32-bit, the driver gets the DAC's format. */
static void narrow(void) {
  static const uint32_t to[] = {1, 6, 4}, channels[] = {2, 1, 6};
  static const float at[] = {1.0f, 0.3f};
  uint32_t k, i, a, line, bad;
  puts("32-bit samples for a DAC without them: what fits is exact, the rest gets dither, and the volume counts once");
  for (k = 0; k < 3; k++) for (line = 0; line < 2; line++) {
    uint32_t size = sample_bytes(to[k]), n = channels[k], count = 9600 * n;
    double lsb = to[k] == 1 ? 65536 : 256;
    int32_t *in = malloc(4 * count), *buffer = malloc(4 * count);
    struct fake *f = make(to[k], 44100, n);
    usb_volume_close(&f->s);
    CHECK(usb_volume_open(&f->s, n, line, 1) == 0 && f->s.get_format(&f->s) == 3);
    volume(f, 1.0f, 1.0f);
    /* From a file of the DAC's size: only zeros are left out. All extremes are in it. */
    for (i = 0; i < count; i++) in[i] = buffer[i] = (int32_t)((uint32_t)(i < 2 ? LOWEST : i < 4 ? HIGHEST : noise()) & (to[k] == 1 ? 0xffff0000u : 0xffffff00u));
    CHECK(f->s.write(&f->s, buffer, 4 * count) == (int)(4 * count));
    CHECK(f->size == size * count && f->calls == 1);
    for (i = bad = 0; i < count; i++) bad += get(f->got + i * size, to[k]) != in[i];
    CHECK(bad == 0);
    /* With more bits than the DAC takes, at full volume and below it. */
    for (a = 0; a < 2; a++) {
      double worst = 0, sum = 0, power = 0, g = line ? 1 : floor((double)at[a] * FULL) / FULL;
      volume(f, at[a], at[a]);
      for (i = 0; i < 3; i++) { memset(buffer, 0, 4 * count); f->s.write(&f->s, buffer, 4 * count); }
      for (i = 0; i < count; i++) in[i] = buffer[i] = noise() / 2;
      f->size = 0;
      f->s.write(&f->s, buffer, 4 * count);
      for (i = 0; i < count; i++) {
        double error = (get(f->got + i * size, to[k]) - in[i] * g) / lsb;
        if (fabs(error) > worst) worst = fabs(error);
        sum += error; power += error * error;
      }
      CHECK(worst <= 1.51 && fabs(sum / count) < 0.03 && fabs(power / count - 0.25) < 0.02);
    }
    /* Silence stays silence, an empty write passes, and a refused one is told as it is. */
    memset(buffer, 0, 4 * count);
    f->size = 0;
    f->s.write(&f->s, buffer, 4 * count);
    for (i = bad = 0; i < size * count; i++) bad += f->got[i] != 0;
    CHECK(bad == 0 && f->s.write(&f->s, NULL, 0) == 0);
    f->result = -19;
    CHECK(f->s.write(&f->s, buffer, 4 * count) == -19);
    f->result = (int)(size * n * 100);
    CHECK(f->s.write(&f->s, buffer, 4 * count) == (int)(4 * n * 100));
    usb_volume_close(&f->s); free(f); free(in); free(buffer);
  }
}

int main(void) {
  multiply(); full_volume(); levels(); quiet_signal(); clip(); changes(); first_volume(); line_output(); narrow(); odd_calls(); two_threads();
  if (failures) { printf("%d check(s) failed\n", failures); return 1; }
  puts("PASS: volume of direct USB output");
  return 0;
}
