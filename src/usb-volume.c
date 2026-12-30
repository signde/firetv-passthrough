/* Volume of direct USB output (Cube 3). Android sends a direct stream its volume through the driver's set_volume, which
 * Fire OS's USB driver doesn't have: a direct stream always plays at full scale, however low the volume is. This takes
 * the place of set_volume and write in a direct stream's own function table, and of nothing else.
 *
 * At full volume the samples are passed on untouched. Below it each one is multiplied by the volume, at 32 bits; the
 * 16- and 24-bit formats get dither when they are rounded again. A volume change is spread over 20 ms, so that it makes
 * no click. Nothing is heard before Android has sent the stream's first volume, which it does before the first sound.
 * The DAC's own volume and mute are never touched.
 *
 * A DAC without 32-bit samples gets 32-bit tracks in the best format it has. Android then keeps writing 32-bit ones.
 * Bits that are all zero are just left out, so 16-bit music stays as it is; else the samples get dither here too.
 *
 * As a line output (volume control off), every volume but none at all counts as full. What an app plays muted, such as
 * a preview, still makes no sound.
 *
 * No floating point, 64-bit arithmetic or signed division: this is built on the Cube by a small compiler (Frida's
 * CModule) that leaves those to library functions. It may put variables in memory that can't be written, so the one
 * there is comes from the script: usb_volumes, 4096 bytes of zeros.
 */
#include <stdint.h>
#include <stddef.h>

#define STREAMS 8
#define FULL 0x40000000 /* volume 1.0 as a 2.30 fixed point number */
#define HIGHEST 0x7fffffff
#define LOWEST (-HIGHEST - 1)

/* The start of audio_stream_out on Android 9, as far as it is used here. */
struct stream {
  uint32_t (*get_sample_rate)(const struct stream *);
  void *set_sample_rate, *get_buffer_size, *get_channels;
  uint32_t (*get_format)(const struct stream *);
  void *common[10]; /* set_format to get_latency */
  int (*set_volume)(struct stream *, uint32_t, uint32_t);
  int (*write)(struct stream *, const void *, size_t);
};
typedef int (*write_fn)(struct stream *, const void *, size_t);

struct volume {
  struct stream *stream; /* null: a free place */
  write_fn write;        /* the driver's */
  uint32_t input, format; /* what Android writes, and what the DAC gets */
  uint32_t channels, ramp, line;
  int32_t wanted[2];     /* left and right, set by Android at any time; -1 before the first time */
  /* The rest is only used by the thread that writes. */
  int32_t goal[2], now[2], step[2];
  uint32_t left;         /* frames until now is goal */
  uint32_t random, played;
};
extern struct volume usb_volumes[STREAMS];

static struct volume *find(struct stream *stream) {
  int i;
  for (i = 0; i < STREAMS; i++)
    if (usb_volumes[i].stream == stream) return &usb_volumes[i];
  return 0;
}

/* A volume as Android sends it, the bits of a float from 0 to 1, as a 2.30 number. */
static int32_t fixed(uint32_t bits) {
  uint32_t shift;
  if (bits >= 0x80000000u || bits > 0x7f800000u) return 0; /* negative, or no number */
  if (bits >= 0x3f800000u) return FULL;
  shift = 127 - (bits >> 23);
  return shift > 30 ? 0 : (int32_t)((((bits & 0x7fffff) | 0x800000) << 7) >> shift);
}

/* sample * volume, rounded, for a volume from 0 to FULL. */
static int32_t times(int32_t sample, int32_t volume) {
  uint32_t s = sample < 0 ? 0u - (uint32_t)sample : (uint32_t)sample, v = (uint32_t)volume;
  uint32_t middle = (s >> 16) * (v & 0xffff) + (s & 0xffff) * (v >> 16);
  uint32_t low = (s & 0xffff) * (v & 0xffff), high = (s >> 16) * (v >> 16) + (middle >> 16), sum;
  sum = low + (middle << 16);
  if (sum < low) high++;
  low = sum + (1u << 29); /* half of the last bit */
  if (low < sum) high++;
  s = (high << 2) | (low >> 30);
  return (int32_t)(sample < 0 ? 0u - s : s);
}

/* The 32-bit value rounded to its upper bits, with dither of two random numbers: `below` is what the last kept bit
 * counts for. The lower bits are of no use after it. Silence stays silence. */
static int32_t dithered(struct volume *v, int32_t value, uint32_t below) {
  int32_t noise;
  uint32_t a, b;
  if (value == 0) return 0;
  a = v->random = v->random * 1664525u + 1013904223u;
  b = v->random = v->random * 1664525u + 1013904223u;
  noise = (int32_t)((a >> 8) & (below - 1)) - (int32_t)((b >> 8) & (below - 1)) + (int32_t)(below >> 1);
  if (noise > 0 && value > HIGHEST - noise) return HIGHEST;
  if (noise < 0 && value < LOWEST - noise) return LOWEST;
  return value + noise;
}

static uint32_t sample_bytes(uint32_t format) {
  switch (format) { /* system/audio.h: 16-bit, 32-bit, 24-bit in the lower part of 32, 24-bit packed */
    case 0x1: return 2;
    case 0x3: case 0x4: return 4;
    case 0x6: return 3;
  }
  return 0;
}

/* A sample as the upper bits of a 32-bit value. */
static uint32_t load(const uint8_t *p, uint32_t format) {
  switch (format) {
    case 0x1: return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 24);
    case 0x6: return ((uint32_t)p[0] << 8) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 24);
    case 0x4: return *(const uint32_t *)p << 8;
  }
  return *(const uint32_t *)p;
}

static void store(uint8_t *p, uint32_t format, int32_t value) {
  uint32_t x = (uint32_t)value;
  switch (format) {
    case 0x1:
      p[0] = (uint8_t)(x >> 16);
      p[1] = (uint8_t)(x >> 24);
      break;
    case 0x6:
      p[0] = (uint8_t)(x >> 8);
      p[1] = (uint8_t)(x >> 16);
      p[2] = (uint8_t)(x >> 24);
      break;
    case 0x4:
      *(int32_t *)p = value >> 8;
      break;
    default:
      *(int32_t *)p = value;
  }
}

/* In place: a sample for the DAC is never larger than the one it is made from. */
static void apply(struct volume *v, uint8_t *p, uint32_t frames) {
  uint32_t c, in = sample_bytes(v->input), out = sample_bytes(v->format);
  uint32_t below = v->format == 0x1 ? 1u << 16 : v->format == 0x3 ? 0 : 1u << 8;
  int32_t x, volume;
  uint8_t *to = p;
  for (; frames > 0; frames--) {
    if (v->left > 0) {
      if (--v->left == 0) {
        v->now[0] = v->goal[0];
        v->now[1] = v->goal[1];
      } else {
        v->now[0] += v->step[0];
        v->now[1] += v->step[1];
      }
    }
    for (c = 0; c < v->channels; c++) {
      volume = v->now[c & 1];
      if (volume != FULL || v->input != v->format) {
        x = (int32_t)load(p, v->input);
        if (volume != FULL) x = times(x, volume);
        if (below != 0 && (volume != FULL || ((uint32_t)x & (below - 1)) != 0)) x = dithered(v, x, below);
        store(to, v->format, x);
      }
      p += in;
      to += out;
    }
  }
}

static int32_t step(int32_t from, int32_t to, uint32_t frames) {
  return to >= from ? (int32_t)((uint32_t)(to - from) / frames) : -(int32_t)((uint32_t)(from - to) / frames);
}

/* The driver's set_volume: left and right, floats passed in integer registers. */
static int set_volume(struct stream *stream, uint32_t left, uint32_t right) {
  struct volume *v = find(stream);
  if (v == 0) return -38;
  v->wanted[1] = fixed(right);
  v->wanted[0] = fixed(left);
  return 0;
}

/* The driver's get_format, for a stream whose samples are made smaller here. */
static uint32_t get_format_32(const struct stream *stream) {
  (void)stream;
  return 0x3;
}

/* The driver's write. The buffer is the audio HAL's own copy, made for each write. */
static int write_scaled(struct stream *stream, const void *buffer, size_t bytes) {
  struct volume *v = find(stream);
  uint32_t frames, in, out;
  int32_t left, right, result;
  if (v == 0) return -22; /* can't be: this is in the table only while the stream has its place */
  if (buffer != 0 && bytes > 0) {
    in = sample_bytes(v->input);
    out = sample_bytes(v->format);
    frames = (uint32_t)bytes / (in * v->channels);
    left = v->wanted[0];
    right = v->wanted[1];
    if (left < 0 || right < 0) left = right = 0;
    if (v->line) {
      if (left > 0) left = FULL;
      if (right > 0) right = FULL;
    }
    if (left != v->goal[0] || right != v->goal[1]) {
      v->goal[0] = left;
      v->goal[1] = right;
      if (v->played == 0) { /* the first sound starts at its volume */
        v->now[0] = left;
        v->now[1] = right;
        v->left = 0;
      } else {
        v->step[0] = step(v->now[0], left, v->ramp);
        v->step[1] = step(v->now[1], right, v->ramp);
        v->left = v->ramp;
      }
    }
    v->played = 1;
    if (v->left > 0 || v->now[0] != FULL || v->now[1] != FULL || v->input != v->format) apply(v, (uint8_t *)buffer, frames);
    if (in != out) { /* the driver counts the DAC's bytes, and Android its own */
      result = v->write(stream, buffer, frames * out * v->channels);
      return result < 0 ? result : (int32_t)((uint32_t)result / out * in);
    }
  }
  return v->write(stream, buffer, bytes);
}

/* A direct stream has opened, with this many channels; line: 1 as a line output; narrow: 1 if Android is
 * to write 32-bit samples, which the DAC doesn't take. Returns 0, or what is wrong: the stream is then untouched. */
int usb_volume_open(struct stream *stream, uint32_t channels, uint32_t line, uint32_t narrow) {
  struct volume *v = find(stream);
  uint32_t format = stream->get_format(stream), rate = stream->get_sample_rate(stream);
  if (v == 0) v = find(0);
  if (v == 0) return 1;
  if (sample_bytes(format) == 0) return 2;
  if (channels == 0 || channels > 32 || rate < 1000) return 3;
  if (stream->write != write_scaled) v->write = stream->write;
  v->input = narrow ? 0x3 : format;
  v->format = format;
  v->channels = channels;
  v->ramp = rate / 50;
  v->line = line;
  v->wanted[0] = v->wanted[1] = -1;
  v->goal[0] = v->goal[1] = v->now[0] = v->now[1] = 0;
  v->left = v->played = 0;
  v->random = 1;
  v->stream = stream;
  stream->set_volume = set_volume;
  stream->write = write_scaled;
  if (narrow) stream->get_format = get_format_32;
  return 0;
}

/* It closes, and is written to no more. Returns 1 if it played without Android having sent a volume. */
int usb_volume_close(struct stream *stream) {
  struct volume *v = find(stream);
  int silent;
  if (stream == 0 || v == 0) return 0;
  silent = v->played != 0 && v->wanted[0] < 0;
  v->stream = 0;
  return silent;
}

/* Run once on the Cube, on the code as its compiler made it. Returns 0 or the number of the check that failed. */
int usb_volume_check(void) {
  static const uint32_t bits[8] = {0x3f800000, 0x3f000000, 0x3e800000, 0x3c23d70a, 0, 0x80000000, 0x7fc00000, 0x41200000};
  static const int32_t volume[8] = {FULL, FULL / 2, FULL / 4, 10737418, 0, 0, 0, FULL};
  static const int32_t sample[6] = {HIGHEST, LOWEST, 1000000007, -1000000007, 3, -3};
  static const int32_t half[6] = {1073741824, -1073741824, 500000004, -500000004, 2, -2};
  static const int32_t hundredth[6] = {21474836, -21474836, 10000000, -10000000, 0, 0};
  struct volume v;
  int32_t block[8];
  uint8_t packed[6];
  int i;
  if (sizeof(usb_volumes) > 4096) return 8;
  for (i = 0; i < 8; i++) if (fixed(bits[i]) != volume[i]) return 1;
  for (i = 0; i < 6; i++) {
    if (times(sample[i], FULL) != sample[i] || times(sample[i], 0) != 0) return 2;
    if (times(sample[i], FULL / 2) != half[i] || times(sample[i], volume[3]) != hundredth[i]) return 3;
  }
  if (step(0, FULL, 960) != 1118481 || step(FULL, 0, 960) != -1118481) return 4;
  /* A ramp of four frames up to half. */
  v.input = v.format = 3;
  v.channels = 2;
  v.random = 1;
  v.now[0] = v.now[1] = 0;
  v.goal[0] = v.goal[1] = FULL / 2;
  v.step[0] = v.step[1] = step(0, FULL / 2, 4);
  v.left = 4;
  for (i = 0; i < 8; i++) block[i] = i & 1 ? -(1 << 30) : 1 << 30;
  apply(&v, (uint8_t *)block, 4);
  for (i = 0; i < 8; i++) if (block[i] != (i & 1 ? -1 : 1) * (1 << 27) * ((i >> 1) + 1)) return 5;
  /* 24-bit packed at half: 2 and -2 with at most the dither's one up or down. */
  v.input = v.format = 6;
  packed[0] = 0; packed[1] = 0; packed[2] = 0x40;
  packed[3] = 0; packed[4] = 0; packed[5] = 0xc0;
  apply(&v, packed, 1);
  i = packed[0] | (packed[1] << 8) | (packed[2] << 16);
  if (i < 0x1fffff || i > 0x200001) return 6;
  i = packed[3] | (packed[4] << 8) | (packed[5] << 16);
  if (i < 0xdfffff || i > 0xe00001) return 7;
  /* 32-bit samples to 16 and 24-bit packed at full volume: exact, and in place. */
  v.input = 3;
  v.now[0] = v.now[1] = FULL;
  for (v.format = 1; v.format <= 6; v.format += 5) {
    for (i = 0; i < 4; i++) block[i] = (int32_t)(0x81230000u + ((uint32_t)i << 16));
    apply(&v, (uint8_t *)block, 2);
    for (i = 0; i < 4; i++)
      if (load((uint8_t *)block + (uint32_t)i * sample_bytes(v.format), v.format) != 0x81230000u + ((uint32_t)i << 16)) return 9;
  }
  return 0;
}
