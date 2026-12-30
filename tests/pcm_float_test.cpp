// Host tests for the native-rate PCM library (src/pcm-float/pcm_float.cpp): run tests/pcm-float.sh.
// The library is compiled into this file with fake AudioTrack::set and write, and with its allocations counted.
#include <android/log.h>
#include <fcntl.h>
#include <jni.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/sysmacros.h>
#include <sys/system_properties.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "zygisk.hpp"

namespace counted {
std::mutex lock;
std::map<void *, size_t> live;  // the library's allocations still held, with their sizes
size_t largest = 0;

void note(void *p, size_t size) {
    std::lock_guard<std::mutex> guard(lock);
    live[p] = size;
    if (size > largest) largest = size;
}
void *callocCounted(size_t n, size_t size) {
    void *p = ::calloc(n, size);
    if (p) note(p, n * size);
    return p;
}
void *reallocCounted(void *old, size_t size) {
    void *p = ::realloc(old, size);
    if (p) {
        {
            std::lock_guard<std::mutex> guard(lock);
            live.erase(old);
        }
        note(p, size);
    }
    return p;
}
void freeCounted(void *p) {
    if (p) {
        std::lock_guard<std::mutex> guard(lock);
        live.erase(p);
    }
    ::free(p);
}
size_t held() {
    std::lock_guard<std::mutex> guard(lock);
    return live.size();
}
}  // namespace counted

#define calloc counted::callocCounted
#define realloc counted::reallocCounted
#define free counted::freeCounted
#include "pcm_float.cpp"
#undef calloc
#undef realloc
#undef free

int __android_log_print(int, const char *, const char *format, ...) {
    va_list args;
    va_start(args, format);
    fputs("  log: ", stdout);
    vprintf(format, args);
    fputs("\n", stdout);
    va_end(args);
    return 0;
}

const char *property = "1";  // highresaudio.enable
int __system_property_get(const char *name, char *value) {
    snprintf(value, PROP_VALUE_MAX, "%s", strcmp(name, "highresaudio.enable") ? "" : property);
    return static_cast<int>(strlen(value));
}

int failures = 0;
#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            failures++;                                                      \
        }                                                                    \
    } while (0)

// AudioTrack::set: records each call, fails a float open when floatFails and a 32-bit one when int32Fails, and, as
// Android 9's does, a negative notificationFrames without the fast flag.
struct SetCall {
    uint32_t format, channelMask, flags;
    void *cbf;
    int32_t notificationFrames;
};
std::vector<SetCall> setCalls;
bool floatFails = false, int32Fails = false;
int fakeSet(void *, int, uint32_t, uint32_t format, uint32_t channelMask, size_t, uint32_t flags, void *cbf, void *,
            int32_t notificationFrames, void *const *, bool, int, int, const void *, uint32_t, int,
            const audio_attributes_t *, bool, float, int) {
    setCalls.push_back({format, channelMask, flags, cbf, notificationFrames});
    if (notificationFrames < 0 && !(flags & 0x4)) return -22;
    return (floatFails && format == kFormatPcmFloat) || (int32Fails && format == kFormatPcm32) ? -22 : 0;
}

// Fire OS's AudioTrack constructor: calls set() through libaudioclient's own PLT, which the library hooks (twice
// when setsTwice).
bool setsTwice = false;
void *fakeConstruct(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                    size_t frameCount, uint32_t flags, CallbackFn cbf, void *user, int32_t notificationFrames,
                    int sessionId, int transferType, const void *offloadInfo, uint32_t uid, int pid,
                    const audio_attributes_t *attributes, bool doNotReconnect, float maxRequiredSpeed,
                    int selectedDeviceId) {
    void *noBuffer = nullptr;
    for (int i = 0; i < (setsTwice ? 2 : 1); i++)
        hookedClientSet(self, streamType, sampleRate, format, channelMask, frameCount, flags,
                        reinterpret_cast<void *>(cbf), user, notificationFrames, &noBuffer, false, sessionId,
                        transferType, offloadInfo, uid, pid, attributes, doNotReconnect, maxRequiredSpeed,
                        selectedDeviceId);
    return self;
}

// AudioTrack::write: keeps what it is given, accepting at most `takes` bytes per call (all when 0); a call listed in
// `fail` returns WOULD_BLOCK instead.
std::mutex writeLock;
std::vector<uint8_t> written;
std::vector<size_t> writeSizes;
size_t takes = 0;
size_t failAt = SIZE_MAX;
ssize_t fakeWrite(void *, const void *buffer, size_t size, bool) {
    std::lock_guard<std::mutex> guard(writeLock);
    if (writeSizes.size() == failAt) {
        writeSizes.push_back(size);
        return -11;
    }
    writeSizes.push_back(size);
    size_t take = takes && takes < size ? takes : size;
    const auto *bytes = static_cast<const uint8_t *>(buffer);
    written.insert(written.end(), bytes, bytes + take);
    return static_cast<ssize_t>(take);
}

uint32_t devices = kDeviceOutHdmi;
uint32_t fakeDevices(int) { return devices; }

void resetFakes() {
    setCalls.clear();
    floatFails = int32Fails = usbDirect = false;
    written.clear();
    writeSizes.clear();
    takes = 0;
    failAt = SIZE_MAX;
    devices = kDeviceOutHdmi;
    monoCenter = false;
    property = "1";
}

audio_attributes_t media(uint32_t contentType) {
    audio_attributes_t attributes = {};
    attributes.usage = kUsageMedia;
    attributes.content_type = contentType;
    return attributes;
}

int openTrack(void *track, uint32_t rate, uint32_t format, uint32_t mask, uint32_t contentType = kContentMusic) {
    audio_attributes_t attributes = media(contentType);
    void *noBuffer = nullptr;
    return hookedSet(track, kStreamMusic, rate, format, mask, 0, 0, nullptr, nullptr, 0, &noBuffer, true, 0,
                     kTransferSync, nullptr, 0, 0, &attributes, false, 1.0f, 0);
}

std::vector<float> floats() {
    std::vector<float> out(written.size() / sizeof(float));
    memcpy(out.data(), written.data(), out.size() * sizeof(float));
    return out;
}

void testConversion() {
    puts("conversion is exact for each kind");
    char a, b, c, d;
    resetFakes();
    CHECK(openTrack(&a, 44100, kFormatPcm16, kChannelOutStereo) == 0 && kindOf(&a) == kStereo16);
    int16_t stereo[] = {-32768, 32767, 1, -1};
    CHECK(hookedWrite(&a, stereo, sizeof(stereo), true) == sizeof(stereo));
    std::vector<float> out = floats();
    CHECK(out.size() == 4 && out[0] == -1.0f && out[1] == 32767 / 32768.0f && out[2] == 1 / 32768.0f &&
          out[3] == -1 / 32768.0f);

    resetFakes();
    CHECK(openTrack(&b, 96000, kFormatPcm16, kChannelOutMono) == 0 && kindOf(&b) == kMono16Stereo);
    int16_t mono[] = {123, -456};
    CHECK(hookedWrite(&b, mono, sizeof(mono), true) == sizeof(mono));
    out = floats();
    CHECK(out.size() == 4 && out[0] == 123 / 32768.0f && out[1] == out[0] && out[2] == -456 / 32768.0f &&
          out[3] == out[2]);

    resetFakes();
    monoCenter = true;
    origDevicesForStream = fakeDevices;
    CHECK(openTrack(&c, 48000, kFormatPcmFloat, kChannelOutMono, kContentMovie) == 0 && kindOf(&c) == kMonoFloatCenter);
    CHECK(setCalls.back().channelMask == kChannelOut5Point1 && setCalls.back().format == kFormatPcmFloat);
    float monoFloat[] = {0.25f, -0.5f};
    CHECK(hookedWrite(&c, monoFloat, sizeof(monoFloat), true) == sizeof(monoFloat));
    out = floats();
    CHECK(out.size() == 12 && out[2] == 0.25f && out[8] == -0.5f && out[0] == 0 && out[3] == 0 && out[11] == 0);

    resetFakes();
    property = "0";  // the hi-res path off: tracks are left as they are
    CHECK(openTrack(&d, 44100, kFormatPcm16, kChannelOutStereo) == 0 && kindOf(&d) == kNone);
    CHECK(setCalls.size() == 1 && setCalls[0].format == kFormatPcm16);
    forget(&a);
    forget(&b);
    forget(&c);
}

std::vector<int32_t> ints() {
    std::vector<int32_t> out(written.size() / sizeof(int32_t));
    memcpy(out.data(), written.data(), out.size() * sizeof(int32_t));
    return out;
}

constexpr uint32_t kUsbHeadset = 0x4000000, kUsbDevice = 0x4000;

void testUsbConversion() {
    puts("USB DAC: each kind of track opens as 32-bit stereo, exactly");
    origDevicesForStream = fakeDevices;
    auto usbTrack = [](void *track, uint32_t rate, uint32_t format, uint32_t mask, Kind kind, uint32_t device) {
        resetFakes();
        usbDirect = true;
        devices = device;
        CHECK(openTrack(track, rate, format, mask) == 0 && kindOf(track) == kind);
        CHECK(setCalls.size() == 1 && setCalls[0].format == kFormatPcm32);
        CHECK(setCalls[0].channelMask == kChannelOutStereo && setCalls[0].flags == 0);
    };
    char track;
    // Every 16-bit sample is the top half of the 32-bit one.
    usbTrack(&track, 44100, kFormatPcm16, kChannelOutStereo, kStereo16Usb, kUsbHeadset);
    std::vector<int16_t> all(65536);
    for (int i = 0; i < 65536; i++) all[i] = static_cast<int16_t>(i - 32768);
    CHECK(hookedWrite(&track, all.data(), all.size() * 2, true) == static_cast<ssize_t>(all.size() * 2));
    std::vector<int32_t> out = ints();
    bool exact = out.size() == all.size();
    for (size_t i = 0; exact && i < all.size(); i++) exact = out[i] == all[i] * 65536 && (out[i] >> 16) == all[i];
    CHECK(exact);

    // Above 48 kHz too: the direct output takes no 16-bit.
    for (uint32_t rate : {88200u, 96000u, 176400u, 192000u}) {
        usbTrack(&track, rate, kFormatPcm16, kChannelOutStereo, kStereo16Usb, kUsbHeadset);
        CHECK(hookedWrite(&track, all.data(), 8, true) == 8 && ints().size() == 4 && ints()[3] == all[3] * 65536);
    }

    usbTrack(&track, 48000, kFormatPcm16, kChannelOutMono, kMono16Usb, kUsbDevice);
    int16_t mono[] = {123, -456, -32768};
    CHECK(hookedWrite(&track, mono, sizeof(mono), true) == sizeof(mono));
    out = ints();
    CHECK(out.size() == 6);
    for (size_t i = 0; i < out.size(); i++) CHECK(out[i] == mono[i / 2] * 65536);

    // Float: every 24-bit sample is exact, more than full scale is cut to it, and what is no number is silence.
    usbTrack(&track, 96000, kFormatPcmFloat, kChannelOutStereo, kStereoFloatUsb, kUsbHeadset);
    std::vector<float> samples;
    std::vector<int32_t> expected;
    auto add = [&](float sample, int32_t value) {
        samples.push_back(sample);
        expected.push_back(value);
    };
    for (int32_t v = -8388608; v < 8388608; v += 4097) add(static_cast<float>(v) / 8388608.0f, v * 256);
    add(8388607 / 8388608.0f, 8388607 * 256);
    add(1.0f, INT32_MAX);
    add(1.5f, INT32_MAX);
    add(-1.5f, INT32_MIN);
    add(__builtin_inff(), INT32_MAX);
    add(-__builtin_inff(), INT32_MIN);
    add(__builtin_nanf(""), 0);
    add(-0.0f, 0);
    add(1.0f / 2147483648.0f, 1);
    if (samples.size() % 2) add(0.5f, 1 << 30);
    size_t bytes = samples.size() * sizeof(float);
    CHECK(hookedWrite(&track, samples.data(), bytes, true) == static_cast<ssize_t>(bytes));
    CHECK(ints() == expected);

    usbTrack(&track, 192000, kFormatPcmFloat, kChannelOutMono, kMonoFloatUsb, kUsbHeadset);
    float monoFloat[] = {0.25f, -0.5f, 0.1f};
    CHECK(hookedWrite(&track, monoFloat, sizeof(monoFloat), true) == sizeof(monoFloat));
    out = ints();
    CHECK(out.size() == 6 && out[0] == 1 << 29 && out[1] == out[0] && out[2] == -(1 << 30) && out[3] == out[2] &&
          out[4] / 2147483648.0 == static_cast<double>(0.1f) && out[5] == out[4]);

    // Partial writes count the app's frames of 8 bytes, and a part frame is not written.
    usbTrack(&track, 48000, kFormatPcmFloat, kChannelOutStereo, kStereoFloatUsb, kUsbHeadset);
    takes = 5 * 8;
    CHECK(hookedWrite(&track, samples.data(), 9 * 8 + 7, false) == 5 * 8);
    CHECK(writeSizes.size() == 1 && writeSizes[0] == 9 * 8);
    forget(&track);
}

void testUsbLeftAlone() {
    puts("USB DAC: only with direct USB output on, only while music goes there, and only what qualifies");
    origDevicesForStream = fakeDevices;
    char track;
    auto openedAs = [&track](bool on, uint32_t device, uint32_t rate, uint32_t format, uint32_t mask) {
        resetFakes();
        usbDirect = on;
        devices = device;
        CHECK(openTrack(&track, rate, format, mask) == 0 && setCalls.size() == 1);
        return setCalls[0].format;
    };
    // With it off, or to HDMI, Bluetooth or a USB accessory: as before.
    CHECK(openedAs(false, kUsbHeadset, 44100, kFormatPcm16, kChannelOutStereo) == kFormatPcmFloat);
    CHECK(openedAs(false, kUsbHeadset, 44100, kFormatPcmFloat, kChannelOutStereo) == kFormatPcmFloat);
    CHECK(kindOf(&track) == kNone);
    for (uint32_t other : {kDeviceOutHdmi, 0x80u, 0x2000u}) {
        CHECK(openedAs(true, other, 44100, kFormatPcm16, kChannelOutStereo) == kFormatPcmFloat);
        CHECK(kindOf(&track) == kStereo16);
        CHECK(openedAs(true, other, 44100, kFormatPcmFloat, kChannelOutStereo) == kFormatPcmFloat);
        CHECK(kindOf(&track) == kNone);  // an app's float stereo is not touched
        CHECK(openedAs(true, other, 96000, kFormatPcm16, kChannelOutStereo) == kFormatPcm16);
        CHECK(kindOf(&track) == kNone);  // nor is 16-bit above 48 kHz
    }
    CHECK(openedAs(false, kUsbHeadset, 96000, kFormatPcm16, kChannelOutStereo) == kFormatPcm16);
    // 5.1, odd rates and what the DAC takes as it is.
    CHECK(openedAs(true, kUsbHeadset, 48000, kFormatPcmFloat, kChannelOut5Point1) == kFormatPcmFloat);
    CHECK(openedAs(true, kUsbHeadset, 32000, kFormatPcmFloat, kChannelOutStereo) == kFormatPcmFloat);
    CHECK(openedAs(true, kUsbHeadset, 32000, kFormatPcm16, kChannelOutStereo) == kFormatPcm16);
    CHECK(openedAs(true, kUsbHeadset, 48000, kFormatPcm32, kChannelOutStereo) == kFormatPcm32);
    CHECK(kindOf(&track) == kNone);
    // The hi-res path off.
    resetFakes();
    usbDirect = true;
    devices = kUsbHeadset;
    property = "0";
    CHECK(openTrack(&track, 44100, kFormatPcm16, kChannelOutStereo) == 0 && setCalls[0].format == kFormatPcm16);
    // So Amazon Music, which Fire OS lets on that path without it, stays in the mixer until the audio runtime is ready.
    resetFakes();
    usbDirect = true;
    devices = kUsbHeadset;
    property = "0";
    CHECK(openTrack(&track, 96000, kFormatPcm16, kChannelOutStereo) == 0 && setCalls[0].format == kFormatPcm16);
    CHECK(kindOf(&track) == kNone);
    // A mono movie never goes to a center channel the DAC doesn't have.
    resetFakes();
    usbDirect = monoCenter = true;
    devices = kUsbHeadset;
    CHECK(openTrack(&track, 48000, kFormatPcm16, kChannelOutMono, kContentMovie) == 0 && kindOf(&track) == kMono16Usb);
    // The 32-bit track can't be opened: as the app asked.
    resetFakes();
    usbDirect = int32Fails = true;
    devices = kUsbHeadset;
    CHECK(openTrack(&track, 44100, kFormatPcm16, kChannelOutStereo) == 0 && setCalls.size() == 2);
    CHECK(setCalls[0].format == kFormatPcm32 && setCalls[1].format == kFormatPcm16 && kindOf(&track) == kNone);
    // Where music goes can't be asked: as before.
    resetFakes();
    usbDirect = true;
    origDevicesForStream = nullptr;
    CHECK(openTrack(&track, 44100, kFormatPcm16, kChannelOutStereo) == 0 && kindOf(&track) == kStereo16);
    origDevicesForStream = fakeDevices;
    forget(&track);
}

void testFallback() {
    puts("a failed float open falls back to the app's format and layout");
    char track;
    resetFakes();
    floatFails = true;
    CHECK(openTrack(&track, 48000, kFormatPcm16, kChannelOutMono, kContentMovie) == 0);
    CHECK(setCalls.size() == 2);
    CHECK(setCalls[0].format == kFormatPcmFloat && setCalls[0].channelMask == kChannelOutStereo);
    CHECK(setCalls[1].format == kFormatPcm16 && setCalls[1].channelMask == kChannelOutMono);
    CHECK(kindOf(&track) == kNone);
    int16_t pcm[] = {1, 2, 3};
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), true) == sizeof(pcm));
    CHECK(written.size() == sizeof(pcm) && memcmp(written.data(), pcm, sizeof(pcm)) == 0);
    // Both fail: the app gets the error of its own format.
    resetFakes();
    floatFails = true;
    origSet = [](void *, int, uint32_t, uint32_t, uint32_t, size_t, uint32_t, void *, void *, int32_t, void *const *,
                 bool, int, int, const void *, uint32_t, int, const audio_attributes_t *, bool, float, int) {
        return -19;
    };
    CHECK(openTrack(&track, 44100, kFormatPcm16, kChannelOutStereo) == -19 && kindOf(&track) == kNone);
    origSet = fakeSet;
}

void testThreadBuffers() {
    puts("each writing thread's buffer is freed when the thread exits");
    char track;
    resetFakes();
    CHECK(openTrack(&track, 48000, kFormatPcm16, kChannelOutStereo) == 0);
    size_t before = counted::held();
    std::vector<std::thread> threads;
    for (int i = 0; i < 10; i++)
        threads.emplace_back([&track] {
            int16_t pcm[480 * 2] = {};
            hookedWrite(&track, pcm, sizeof(pcm), true);
        });
    for (auto &thread : threads) thread.join();
    CHECK(counted::held() == before);
    forget(&track);
}

void testPartialWrites() {
    puts("partial and failed writes report the app's bytes, and large writes are passed on in bounded chunks");
    char track;
    resetFakes();
    CHECK(openTrack(&track, 44100, kFormatPcm16, kChannelOutStereo) == 0);
    std::vector<int16_t> pcm(2 * (3 * kChunkFrames + kChunkFrames / 2));
    for (size_t i = 0; i < pcm.size(); i++) pcm[i] = static_cast<int16_t>(i);
    size_t bytes = pcm.size() * sizeof(int16_t);

    // Everything accepted: 3.5 chunks in 4 writes of at most kChunkFrames frames.
    CHECK(hookedWrite(&track, pcm.data(), bytes, true) == static_cast<ssize_t>(bytes));
    CHECK(writeSizes.size() == 4);
    for (size_t size : writeSizes) CHECK(size <= kChunkFrames * 2 * sizeof(float));
    std::vector<float> out = floats();
    bool exact = out.size() == pcm.size();
    for (size_t i = 0; exact && i < out.size(); i++) exact = out[i] == pcm[i] / 32768.0f;
    CHECK(exact);

    // A non-blocking write that takes 100 frames of the first chunk.
    written.clear();
    writeSizes.clear();
    takes = 100 * 2 * sizeof(float);
    CHECK(hookedWrite(&track, pcm.data(), bytes, false) == 100 * 4);
    CHECK(writeSizes.size() == 1);

    // WOULD_BLOCK on the second chunk: the first chunk's bytes; on the first: the error.
    takes = 0;
    writeSizes.clear();
    failAt = 1;
    CHECK(hookedWrite(&track, pcm.data(), bytes, false) == static_cast<ssize_t>(kChunkFrames * 4));
    writeSizes.clear();
    failAt = 0;
    CHECK(hookedWrite(&track, pcm.data(), bytes, false) == -11);

    // A trailing partial frame is not written, as AudioTrack::write does.
    failAt = SIZE_MAX;
    writeSizes.clear();
    CHECK(hookedWrite(&track, pcm.data(), 4 * 10 + 3, true) == 4 * 10);
    CHECK(writeSizes.size() == 1 && writeSizes[0] == 10 * 2 * sizeof(float));

    // A huge write converts one chunk at a time, so the buffer stays bounded.
    writeSizes.clear();
    takes = 8;  // one frame, then stop
    CHECK(hookedWrite(&track, pcm.data(), 0x7ffffff0, false) == 4);
    CHECK(counted::largest <= kChunkFrames * 6 * sizeof(float));
    forget(&track);
}

// libwilhelm's callback: copies the next bytes of `source` into the buffer, at most `give` bytes, and reports what it
// copied, or `reply` bytes when replying is set. Records the event, user and info of each call.
std::mutex appLock;
std::vector<uint8_t> source;
size_t sourceAt = 0;
size_t give = SIZE_MAX;
bool replying = false;
size_t reply = 0;
int lastEvent = -1;
void *lastUser = nullptr, *lastInfo = nullptr;
size_t lastAsked = 0;
void slesApp(int event, void *user, void *info) {
    std::lock_guard<std::mutex> guard(appLock);
    lastEvent = event;
    lastUser = user;
    lastInfo = info;
    if (event != kEventMoreData) return;
    auto *buffer = static_cast<TrackBuffer *>(info);
    lastAsked = buffer->size;
    size_t n = std::min({buffer->size, give, source.size() - sourceAt});
    if (n > 0) memcpy(buffer->raw, source.data() + sourceAt, n);
    sourceAt += n;
    buffer->size = replying ? reply : n;
}
void otherApp(int, void *, void *) {}

template <typename T>
void setSource(const std::vector<T> &samples) {
    source.assign(reinterpret_cast<const uint8_t *>(samples.data()),
                  reinterpret_cast<const uint8_t *>(samples.data() + samples.size()));
    sourceAt = 0;
    give = SIZE_MAX;
    replying = false;
}

// libwilhelm's constructor call as Fire OS makes it: no attributes, transfer default, the player as user, fast and
// raw output flags (performance mode latency, the default), and with the fast flag notificationFrames -4 (minus its
// four buffers), else 0.
void *openSles(void *track, uint32_t rate, uint32_t format, uint32_t mask, uint32_t flags = 0x104,
               CallbackFn cbf = slesApp, int stream = kStreamMusic, const audio_attributes_t *attributes = nullptr,
               int transferType = kTransferDefault) {
    return hookedConstruct(track, stream, rate, format, mask, 0, flags, cbf, track, (flags & 0x4) ? -4 : 0, 0,
                           transferType, nullptr, static_cast<uint32_t>(-1), -1, attributes, false, 1.0f, 0);
}

// AudioTrack's thread asking the last opened track's callback for `frames` frames of `outFrame` bytes: returns the
// size the callback reports, and keeps the buffer in `written`.
size_t pull(void *user, size_t frames, size_t outFrame) {
    written.assign(frames * outFrame, 0xa5);
    TrackBuffer buffer = {frames, frames * outFrame, written.data()};
    reinterpret_cast<CallbackFn>(setCalls.back().cbf)(kEventMoreData, user, &buffer);
    return buffer.size;
}

bool opened(const SetCall &call, uint32_t format, uint32_t mask, uint32_t flags, CallbackFn cbf) {
    return call.format == format && call.channelMask == mask && call.flags == flags &&
           call.cbf == reinterpret_cast<void *>(cbf);
}

void testOpenSl() {
    puts("OpenSL ES: a player's track opens as float, and its callback's buffers are converted exactly");
    char a, b, c;
    resetFakes();
    CHECK(openSles(&a, 44100, kFormatPcm16, kChannelOutStereo) == &a);
    CHECK(setCalls.size() == 1 &&
          opened(setCalls[0], kFormatPcmFloat, kChannelOutStereo, 0, convertingCallback<kStereo16>));
    CHECK(setCalls[0].notificationFrames == 0);  // not -4: no longer a fast track
    CHECK(kindOf(&a) == kNone);  // not a Java track: nothing to forget
    setSource(std::vector<int16_t>{-32768, 32767, 1, -1, 5, 6});
    CHECK(pull(&a, 3, 8) == 24 && lastAsked == 12 && lastUser == &a);
    std::vector<float> out = floats();
    CHECK(out.size() == 6 && out[0] == -1.0f && out[1] == 32767 / 32768.0f && out[2] == 1 / 32768.0f &&
          out[3] == -1 / 32768.0f && out[4] == 5 / 32768.0f && out[5] == 6 / 32768.0f);

    // One and a half frames: one converted, the half kept as part of a frame.
    setSource(std::vector<int16_t>{7, 8, 9, 10});
    give = 6;
    CHECK(pull(&a, 2, 8) == 8 + 2);
    out = floats();
    CHECK(out[0] == 7 / 32768.0f && out[1] == 8 / 32768.0f);
    // Nothing: no data. More than asked: AudioTrack stops the callbacks.
    give = 0;
    CHECK(pull(&a, 2, 8) == 0);
    replying = true;
    reply = 9;
    CHECK(pull(&a, 2, 8) == SIZE_MAX);
    // A large buffer is asked for in chunks.
    setSource(std::vector<int16_t>(4 * kChunkFrames, 3));
    CHECK(pull(&a, 2 * kChunkFrames, 8) == kChunkFrames * 8 && lastAsked == kChunkFrames * 4);
    CHECK(counted::largest <= kChunkFrames * 6 * sizeof(float));
    // Other events pass straight through.
    int marker;
    reinterpret_cast<CallbackFn>(setCalls.back().cbf)(1, &a, &marker);  // EVENT_UNDERRUN
    CHECK(lastEvent == 1 && lastUser == &a && lastInfo == &marker);

    // Float mono at 48 kHz, with performance mode none: float stereo, left and right.
    resetFakes();
    openSles(&b, 48000, kFormatPcmFloat, kChannelOutMono, 0);
    CHECK(opened(setCalls.back(), kFormatPcmFloat, kChannelOutStereo, 0, convertingCallback<kMonoFloatStereo>));
    setSource(std::vector<float>{0.25f, -0.5f});
    CHECK(pull(&b, 2, 8) == 16);
    out = floats();
    CHECK(out[0] == 0.25f && out[1] == 0.25f && out[2] == -0.5f && out[3] == -0.5f);

    // A movie track with attributes, centre on: 16-bit mono to the center of float 5.1.
    resetFakes();
    monoCenter = true;
    origDevicesForStream = fakeDevices;
    audio_attributes_t movie = media(kContentMovie);
    openSles(&c, 48000, kFormatPcm16, kChannelOutMono, 0x8, slesApp, kStreamMusic, &movie);
    CHECK(opened(setCalls.back(), kFormatPcmFloat, kChannelOut5Point1, 0, convertingCallback<kMono16Center>));
    setSource(std::vector<int16_t>{100});
    CHECK(pull(&c, 1, 24) == 24);
    out = floats();
    CHECK(out[2] == 100 / 32768.0f && out[0] == 0 && out[1] == 0 && out[3] == 0 && out[4] == 0 && out[5] == 0);
}

void testOpenSlUsb() {
    puts("OpenSL ES: to a USB DAC a player's track opens as 32-bit, and its callback's buffers are converted exactly");
    origDevicesForStream = fakeDevices;
    char track;
    auto usb = [] {
        resetFakes();
        usbDirect = true;
        devices = kUsbHeadset;
    };
    usb();
    openSles(&track, 44100, kFormatPcm16, kChannelOutStereo);
    CHECK(setCalls.size() == 1 &&
          opened(setCalls[0], kFormatPcm32, kChannelOutStereo, 0, convertingCallback<kStereo16Usb>));
    std::vector<int16_t> pcm(2 * 480);
    for (size_t i = 0; i < pcm.size(); i++) pcm[i] = static_cast<int16_t>(i * 7919);
    setSource(pcm);
    CHECK(pull(&track, 480, 8) == 480 * 8 && lastAsked == 480 * 4);
    std::vector<int32_t> out = ints();
    bool exact = out.size() == pcm.size();
    for (size_t i = 0; exact && i < out.size(); i++) exact = out[i] == pcm[i] * 65536;
    CHECK(exact);

    // Float stereo: twice the bytes per frame, also in the largest callback.
    usb();
    openSles(&track, 48000, kFormatPcmFloat, kChannelOutStereo);
    CHECK(opened(setCalls[0], kFormatPcm32, kChannelOutStereo, 0, convertingCallback<kStereoFloatUsb>));
    std::vector<float> samples(2 * (kChunkFrames + 100));
    for (size_t i = 0; i < samples.size(); i++) samples[i] = (static_cast<int>(i * 7919 % 65536) - 32768) / 32768.0f;
    setSource(samples);
    // On a new thread, whose buffer has to be made large enough for it.
    std::thread([&track] {
        CHECK(pull(&track, kChunkFrames + 100, 8) == kChunkFrames * 8 && lastAsked == kChunkFrames * 8);
    }).join();
    out = ints();
    exact = true;
    for (size_t i = 0; exact && i < 2 * kChunkFrames; i++) exact = out[i] / 2147483648.0 == samples[i];
    CHECK(exact);

    for (uint32_t format : {kFormatPcm16, kFormatPcmFloat}) {
        usb();
        openSles(&track, 48000, format, kChannelOutMono);
        CHECK(opened(setCalls[0], kFormatPcm32, kChannelOutStereo, 0,
                     format == kFormatPcm16 ? convertingCallback<kMono16Usb> : convertingCallback<kMonoFloatUsb>));
        if (format == kFormatPcm16)
            setSource(std::vector<int16_t>{8192, -16384});
        else
            setSource(std::vector<float>{0.25f, -0.5f});
        CHECK(pull(&track, 2, 8) == 2 * 8);
        CHECK((ints() == std::vector<int32_t>{1 << 29, 1 << 29, -(1 << 30), -(1 << 30)}));
    }
    // It can't be opened: as libwilhelm asked.
    usb();
    int32Fails = true;
    openSles(&track, 44100, kFormatPcm16, kChannelOutStereo);
    CHECK(setCalls.size() == 2 && opened(setCalls[1], kFormatPcm16, kChannelOutStereo, 0x104, slesApp));
}

void testOpenSlLeftAlone() {
    puts("OpenSL ES: other tracks, and tracks whose float open fails, open as the app asked");
    char track;
    audio_attributes_t game = media(kContentUnknown);
    game.usage = 14;  // AUDIO_USAGE_GAME
    struct {
        const char *what;
        uint32_t rate, format, mask, flags;
        CallbackFn cbf;
        int stream;
        const audio_attributes_t *attributes;
        int transferType;
        const char *property;
    } cases[] = {
        {"direct flag", 44100, kFormatPcm16, kChannelOutStereo, 0x1, slesApp, kStreamMusic, nullptr, 0, "1"},
        {"system stream", 44100, kFormatPcm16, kChannelOutStereo, 0x104, slesApp, 1, nullptr, 0, "1"},
        {"game usage", 44100, kFormatPcm16, kChannelOutStereo, 0x104, slesApp, kStreamMusic, &game, 0, "1"},
        {"another callback", 44100, kFormatPcm16, kChannelOutStereo, 0x104, otherApp, kStreamMusic, nullptr, 0, "1"},
        {"hi-res path off", 44100, kFormatPcm16, kChannelOutStereo, 0x104, slesApp, kStreamMusic, nullptr, 0, "0"},
        {"16-bit stereo at 96 kHz", 96000, kFormatPcm16, kChannelOutStereo, 0x104, slesApp, kStreamMusic, nullptr, 0,
         "1"},
        {"transfer sync", 44100, kFormatPcm16, kChannelOutStereo, 0, slesApp, kStreamMusic, nullptr, kTransferSync,
         "1"},
    };
    for (const auto &c : cases) {
        resetFakes();
        property = c.property;
        openSles(&track, c.rate, c.format, c.mask, c.flags, c.cbf, c.stream, c.attributes, c.transferType);
        bool asAsked = setCalls.size() == 1 && opened(setCalls[0], c.format, c.mask, c.flags, c.cbf);
        if (!asAsked) printf("  case: %s\n", c.what);
        CHECK(asAsked);
    }

    // A refused float track: opened again as the app asked.
    resetFakes();
    floatFails = true;
    openSles(&track, 44100, kFormatPcm16, kChannelOutStereo);
    CHECK(setCalls.size() == 2);
    CHECK(opened(setCalls[0], kFormatPcmFloat, kChannelOutStereo, 0, convertingCallback<kStereo16>));
    CHECK(opened(setCalls[1], kFormatPcm16, kChannelOutStereo, 0x104, slesApp));

    // Only the set() call inside libwilhelm's constructor call converts: another constructor's passes through.
    resetFakes();
    openSles(&track, 44100, kFormatPcm16, kChannelOutStereo);
    void *noBuffer = nullptr;
    hookedClientSet(&track, kStreamMusic, 44100, kFormatPcm16, kChannelOutStereo, 0, 0x104,
                    reinterpret_cast<void *>(slesApp), nullptr, 0, &noBuffer, false, 0, kTransferDefault, nullptr, 0,
                    0, nullptr, false, 1.0f, 0);
    CHECK(setCalls.size() == 2 && opened(setCalls[1], kFormatPcm16, kChannelOutStereo, 0x104, slesApp));
    // Nor does a second set() call inside it.
    resetFakes();
    setsTwice = true;
    openSles(&track, 44100, kFormatPcm16, kChannelOutStereo);
    setsTwice = false;
    CHECK(setCalls.size() == 2 &&
          opened(setCalls[0], kFormatPcmFloat, kChannelOutStereo, 0, convertingCallback<kStereo16>) &&
          opened(setCalls[1], kFormatPcm16, kChannelOutStereo, 0x104, slesApp));
}

void testOpenSlThreadBuffers() {
    puts("OpenSL ES: each callback thread's buffer is freed when the thread exits");
    char track;
    resetFakes();
    openSles(&track, 48000, kFormatPcm16, kChannelOutMono);
    auto callback = reinterpret_cast<CallbackFn>(setCalls.back().cbf);
    setSource(std::vector<int16_t>(480 * 10, 1));
    size_t before = counted::held();
    std::vector<std::thread> threads;
    for (int i = 0; i < 10; i++)
        threads.emplace_back([callback, &track] {
            std::vector<float> out(480 * 2);
            TrackBuffer buffer = {480, out.size() * sizeof(float), out.data()};
            callback(kEventMoreData, &track, &buffer);
        });
    for (auto &thread : threads) thread.join();
    CHECK(counted::held() == before);
}

// ---- Giving up the hi-res output ----
// Fire OS's outputs, as far as the library sees them: the mixer, and one hi-res output at a time, which closes when no
// track uses it.
constexpr int kMixer = 13;
constexpr int kOtherMixer = 7;  // not the one music goes to
int hiResOutput = 0, hiResUsers = 0, nextOutput = 100;
uint32_t hiResRateOpen = 0;
bool otherAppPlays = false;  // another app's track has the hi-res output: ours go to the mixer
int streamOutput = kMixer;   // what AudioSystem::getOutput says, 0 when it can't be asked

// An android::AudioTrack: its state, its output, and its reference counts.
struct FakeTrack {
    uint32_t rate = 44100;
    bool active = false, invalid = false;
    int output = 0, device = 0, strong = 1, weak = 0, rebuilds = 0, starts = 0;
};
FakeTrack *fake(const void *track) { return static_cast<FakeTrack *>(const_cast<void *>(track)); }

void leaveOutput(FakeTrack *track) {
    if (track->output != 0 && track->output != kMixer && --hiResUsers == 0) hiResOutput = 0;
    track->output = 0;
}
// createTrack_l: asks Fire OS's check, through libaudioclient's PLT.
void enterOutput(FakeTrack *track) {
    leaveOutput(track);
    if (hookedCheck(nullptr, 0, 0) && !otherAppPlays && (hiResOutput == 0 || hiResRateOpen == track->rate)) {
        if (hiResOutput == 0) hiResOutput = nextOutput++;
        hiResRateOpen = track->rate;
        hiResUsers++;
        track->output = hiResOutput;
    } else {
        track->output = kMixer;
    }
}
int fakeGetPosition(void *track, uint32_t *position) {
    if (fake(track)->invalid) {
        fake(track)->invalid = false;
        fake(track)->rebuilds++;
        enterOutput(fake(track));
    }
    *position = 0;
    return 0;
}
int fakeSetOutputDevice(void *track, int device) {
    if (fake(track)->device != device) {
        fake(track)->device = device;
        fake(track)->invalid = true;
    }
    return 0;
}
int fakeSamplingRate(int output, uint32_t *rate) {
    *rate = output == kMixer || output == kOtherMixer ? 48000 : output == hiResOutput ? hiResRateOpen : 0;
    return *rate != 0 ? 0 : -22;
}
int fakeStart(void *track) {
    fake(track)->active = true;
    fake(track)->starts++;
    return 0;
}
void fakeStop(void *track) { fake(track)->active = false; }
void pauseTrack(FakeTrack &track) { track.active = false; }  // not hooked: the library asks stopped()

void setUpFakeTracks() {
    origStart = fakeStart;
    origStop = fakeStop;
    origFlush = [](void *) {};
    origCheck = [](void *, int, int) { return true; };
    origDevicesForStream = fakeDevices;
    calls.stopped = [](const void *track) { return !fake(track)->active; };
    calls.getOutput = [](const void *track) { return fake(track)->output; };
    calls.getOutputDevice = [](void *track) { return fake(track)->device; };
    calls.setOutputDevice = fakeSetOutputDevice;
    calls.getPosition = fakeGetPosition;
    calls.getSamplingRate = fakeSamplingRate;
    calls.getStreamOutput = [](int stream) { return stream == kStreamMusic ? streamOutput : 0; };
    calls.createWeak = [](const void *track, const void *) -> void * {
        fake(track)->weak++;
        return const_cast<void *>(track);
    };
    calls.attemptIncStrong = [](void *track, const void *) {
        if (fake(track)->strong == 0) return false;
        fake(track)->strong++;
        return true;
    };
    calls.decWeak = [](void *track, const void *) { fake(track)->weak--; };
    calls.decStrong = [](const void *track, const void *) { fake(track)->strong--; };
}

// Opens a track through the Java hook (or libwilhelm's), and puts it on the output Fire OS would.
void open(FakeTrack &track, uint32_t format = kFormatPcm16, uint32_t mask = kChannelOutStereo, bool sles = false) {
    if (sles)
        openSles(&track, track.rate, format, mask);
    else
        CHECK(openTrack(&track, track.rate, format, mask) == 0);
    enterOutput(&track);
}
void close(FakeTrack &track) {
    forgetJavaTrack(&track);
    leaveOutput(&track);
    CHECK(track.weak == 0 && track.strong == 1);
}
bool held(FakeTrack &track) { return holderOf(&track) != nullptr; }

void testGiveUp() {
    puts("a paused app gives up the hi-res output, and takes it back when it plays");
    for (bool sles : {false, true}) {
        resetFakes();
        FakeTrack track;
        open(track, kFormatPcm16, kChannelOutStereo, sles);
        CHECK(held(track) && track.output == hiResOutput);
        giveUpHiRes();  // just opened: perhaps still being made
        CHECK(track.rebuilds == 0);
        hookedStart(&track);
        giveUpHiRes();  // playing
        CHECK(track.rebuilds == 0 && givenUp == 0);
        pauseTrack(track);
        int before = track.output;
        giveUpHiRes();
        CHECK(track.output == kMixer && hiResOutput == 0 && track.device == 0 && givenUp == 1 && !denying);
        giveUpHiRes();  // once is enough
        CHECK(track.rebuilds == 1 && track.strong == 1);
        fakeSetOutputDevice(&track, 7);  // the app chooses a device: kept
        CHECK(hookedStart(&track) == 0);
        CHECK(track.active && track.starts == 2 && track.rebuilds == 2 && track.device == 7);
        CHECK(track.output == hiResOutput && track.output != before && givenUp == 0);
        hookedStart(&track);  // nothing left to take back
        CHECK(track.rebuilds == 2);
        close(track);
    }
}

void testGiveUpUnplayed() {
    puts("an app that opened a track and never used it gives up the hi-res output");
    for (bool sles : {false, true}) {
        resetFakes();
        FakeTrack track;
        open(track, kFormatPcm16, kChannelOutStereo, sles);
        CHECK(emptyTracks == 1);
        holderOf(&track)->stoppedAt -= kOpenMs - 1000;
        giveUpHiRes();  // it may play in a moment
        CHECK(track.rebuilds == 0 && track.strong == 1);
        holderOf(&track)->stoppedAt -= 1000;
        giveUpHiRes();
        CHECK(track.output == kMixer && hiResOutput == 0 && givenUp == 1 && track.rebuilds == 1 && track.strong == 1);
        giveUpHiRes();
        CHECK(track.rebuilds == 1);
        hookedStart(&track);
        CHECK(track.active && track.output == hiResOutput && hiResOutput != 0 && track.rebuilds == 2);
        CHECK(givenUp == 0 && emptyTracks == 0);
        close(track);
    }
    // Another app plays: the mixer for now, and the hi-res output the next time.
    resetFakes();
    FakeTrack track;
    open(track);
    holderOf(&track)->stoppedAt -= kOpenMs;
    giveUpHiRes();
    otherAppPlays = true;
    hookedStart(&track);
    CHECK(track.active && track.output == kMixer && givenUp == 1);
    pauseTrack(track);
    otherAppPlays = false;
    hookedStart(&track);
    CHECK(track.output == hiResOutput && givenUp == 0);
    close(track);
    // A track that is released unused isn't counted any more, nor one that is opened again.
    open(track);
    CHECK(emptyTracks == 1);
    open(track);
    CHECK(emptyTracks == 1);
    close(track);
    CHECK(emptyTracks == 0);
}

void testUnplayedWithAudio() {
    puts("a track that was written to and never played keeps the output, and loses nothing");
    resetFakes();
    FakeTrack track;
    int16_t pcm[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    open(track);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm) && emptyTracks == 0);
    holderOf(&track)->stoppedAt -= kOpenMs;
    giveUpHiRes();
    CHECK(track.rebuilds == 0 && track.output == hiResOutput);
    hookedStop(&track);  // it isn't playing: the audio stays in it
    holderOf(&track)->stoppedAt -= kOpenMs;
    giveUpHiRes();
    CHECK(track.rebuilds == 0);
    hookedFlush(&track);  // now it's empty, but the app may write and play in a moment
    CHECK(emptyTracks == 1);
    giveUpHiRes();
    CHECK(track.rebuilds == 0);
    holderOf(&track)->stoppedAt -= kOpenMs;
    giveUpHiRes();
    CHECK(track.output == kMixer && givenUp == 1);
    // The app writes before it plays: back before the first write, which then stays.
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
    CHECK(track.output == hiResOutput && track.rebuilds == 2 && givenUp == 0 && emptyTracks == 0);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
    holderOf(&track)->stoppedAt -= kOpenMs;
    giveUpHiRes();
    hookedStart(&track);
    CHECK(track.active && track.rebuilds == 2);
    close(track);

    // Another app plays at that first write: the writes stay on the mixer, also when the output is free by the start.
    FakeTrack late;
    open(late);
    holderOf(&late)->stoppedAt -= kOpenMs;
    giveUpHiRes();
    otherAppPlays = true;
    for (int i = 0; i < 3; i++) CHECK(hookedWrite(&late, pcm, sizeof(pcm), false) == sizeof(pcm));
    CHECK(late.output == kMixer && late.rebuilds == 2);
    otherAppPlays = false;
    hookedStart(&late);
    CHECK(late.active && late.output == kMixer && late.rebuilds == 2 && givenUp == 1);
    pauseTrack(late);
    hookedStart(&late);
    CHECK(late.output == hiResOutput && late.rebuilds == 3 && givenUp == 0);
    close(late);
    CHECK(emptyTracks == 0);
}

void testGiveUpWhilePlaying() {
    puts("an app that plays, or that stopped a moment ago, keeps the output");
    resetFakes();
    FakeTrack one, two;
    open(one);
    open(two, kFormatPcm16, kChannelOutStereo, true);
    hookedStart(&one);
    hookedStart(&two);
    pauseTrack(one);  // two still plays
    giveUpHiRes();
    CHECK(one.rebuilds == 0 && two.rebuilds == 0);
    hookedFlush(&two);  // does nothing while playing
    CHECK(holderOf(&two)->lastCall == kStarted);
    hookedStop(&two);  // may still play out its buffer
    giveUpHiRes();
    CHECK(one.rebuilds == 0 && two.rebuilds == 0);
    holderOf(&two)->stoppedAt -= kDrainMs;
    giveUpHiRes();
    CHECK(one.output == kMixer && two.output == kMixer && hiResOutput == 0 && givenUp == 2);
    // A track inside start() isn't touched.
    hookedStart(&one);
    pauseTrack(one);
    holderOf(&one)->lastCall = kStarting;
    giveUpHiRes();
    CHECK(one.output == hiResOutput);
    // A track the app has released isn't either, and is forgotten.
    holderOf(&one)->lastCall = kStarted;
    one.strong = 0;
    giveUpHiRes();
    CHECK(!held(one) && one.weak == 0 && one.rebuilds == 2);
    one.strong = 1;
    close(one);
    close(two);
    CHECK(givenUp == 0);
}

void testTakeBackLater() {
    puts("a track stays on the mixer while another app plays, and when it doesn't play to HDMI");
    resetFakes();
    FakeTrack track;
    open(track);
    hookedStart(&track);
    pauseTrack(track);
    giveUpHiRes();
    otherAppPlays = true;
    hookedStart(&track);
    CHECK(track.active && track.output == kMixer && track.rebuilds == 2 && givenUp == 1);
    pauseTrack(track);
    otherAppPlays = false;
    devices = 0x80;  // Bluetooth: no rebuild, nothing lost
    hookedStart(&track);
    CHECK(track.active && track.output == kMixer && track.rebuilds == 2 && givenUp == 1);
    pauseTrack(track);
    devices = kDeviceOutHdmi;
    hookedStart(&track);
    CHECK(track.active && track.output == hiResOutput && track.rebuilds == 3 && givenUp == 0);
    close(track);
}

void testTakeBackOnUsb() {
    puts("a track goes back to a USB DAC's hi-res output only with direct USB output on");
    resetFakes();
    usbDirect = true;
    devices = kUsbHeadset;
    FakeTrack track;
    open(track);
    CHECK(kindOf(&track) == kStereo16Usb && held(track));
    hookedStart(&track);
    pauseTrack(track);
    giveUpHiRes();
    CHECK(track.output == kMixer && givenUp == 1);
    usbDirect = false;
    hookedStart(&track);
    CHECK(track.output == kMixer && track.rebuilds == 1 && givenUp == 1);
    pauseTrack(track);
    usbDirect = true;
    hookedStart(&track);
    CHECK(track.active && track.output == hiResOutput && track.rebuilds == 2 && givenUp == 0);
    close(track);
}

void testWritesAfterGivingUp() {
    puts("writes to a track that gave up the output aren't lost when it goes back");
    resetFakes();
    FakeTrack track;
    open(track);
    int16_t pcm[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    hookedStart(&track);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
    pauseTrack(track);
    giveUpHiRes();
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == kWouldBlock && writeSizes.size() == 1);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), true) == sizeof(pcm) && writeSizes.size() == 2);
    FakeTrack other;  // not given up: writes as ever
    CHECK(hookedWrite(&other, pcm, sizeof(pcm), false) == sizeof(pcm));
    // After a flush the app writes first, then plays.
    hookedFlush(&track);
    CHECK(holderOf(&track)->lastCall == kStopped && track.output == kMixer && emptyTracks == 1);
    holderOf(&track)->stoppedAt -= kDrainMs;
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
    CHECK(track.output == hiResOutput && givenUp == 0 && emptyTracks == 0 && track.rebuilds == 2);
    giveUpHiRes();  // not between that write and start(), however long the app waits
    holderOf(&track)->stoppedAt -= kDrainMs + 1;
    giveUpHiRes();
    CHECK(track.rebuilds == 2 && track.output == hiResOutput);
    hookedStart(&track);
    CHECK(track.rebuilds == 2 && track.active);
    close(track);
}

void testWritesBeforePlaying() {
    puts("audio written after a flush or a stop keeps its output until it plays or is flushed");
    int16_t pcm[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    for (bool flush : {true, false}) {
        resetFakes();
        FakeTrack track;
        open(track);
        hookedStart(&track);
        CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
        if (flush) {  // a seek while paused: the player fills the buffer again and waits. It never gave the output up
            pauseTrack(track);
            hookedFlush(&track);
        } else {
            hookedStop(&track);
        }
        CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
        holderOf(&track)->stoppedAt -= kDrainMs + 1;
        giveUpHiRes();
        CHECK(track.rebuilds == 0 && track.output == hiResOutput && track.strong == 1);
        hookedStop(&track);  // already stopped: the buffer stays
        holderOf(&track)->stoppedAt -= kDrainMs + 1;
        giveUpHiRes();
        CHECK(track.rebuilds == 0 && track.output == hiResOutput);
        // Once it has played, it gives the output up like any paused track.
        hookedStart(&track);
        CHECK(track.active && track.rebuilds == 0 && track.output == hiResOutput);
        pauseTrack(track);
        giveUpHiRes();
        CHECK(track.output == kMixer && track.rebuilds == 1 && givenUp == 1);
        hookedStart(&track);
        CHECK(track.output == hiResOutput && track.rebuilds == 2);
        // Or once a flush has dropped the audio.
        pauseTrack(track);
        hookedFlush(&track);
        CHECK(hookedWrite(&track, pcm, sizeof(pcm), true) == sizeof(pcm));
        hookedFlush(&track);
        holderOf(&track)->stoppedAt -= kDrainMs + 1;
        giveUpHiRes();
        CHECK(track.output == kMixer && track.rebuilds == 3);
        close(track);
    }
    // Only that track stays: the app's other paused one moves.
    resetFakes();
    FakeTrack waiting, paused;
    open(waiting);
    open(paused);
    hookedStart(&waiting);
    hookedStart(&paused);
    pauseTrack(waiting);
    pauseTrack(paused);
    hookedFlush(&waiting);
    CHECK(hookedWrite(&waiting, pcm, sizeof(pcm), false) == sizeof(pcm));
    holderOf(&waiting)->stoppedAt -= kDrainMs + 1;
    giveUpHiRes();
    CHECK(waiting.rebuilds == 0 && waiting.output == hiResOutput && paused.output == kMixer);
    close(waiting);
    close(paused);
}

// Makes a track empty in one of three ways: opened, flushed while paused, or stopped.
enum Emptied { kOpened, kFlushed, kStoppedPlaying };
void openEmpty(FakeTrack &track, Emptied how) {
    open(track);
    if (how == kOpened) return;
    hookedStart(&track);
    if (how == kStoppedPlaying) {
        hookedStop(&track);
        return;
    }
    pauseTrack(track);
    hookedFlush(&track);
}
// Another app wants the output, long after the track was opened, stopped or flushed.
void askLater(FakeTrack &track) {
    holderOf(&track)->stoppedAt -= kOpenMs + kDrainMs;
    giveUpHiRes();
}

void testWritesThatTakeNothing() {
    puts("a write the track took nothing from doesn't keep the output");
    int16_t pcm[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    for (Emptied how : {kOpened, kFlushed, kStoppedPlaying}) {
        for (size_t size : {size_t{0}, size_t{3}, sizeof(pcm)}) {  // nothing, less than a frame, and a full buffer
            resetFakes();
            FakeTrack track;
            openEmpty(track, how);
            if (size == sizeof(pcm)) failAt = 0;
            CHECK(hookedWrite(&track, pcm, size, false) <= 0 && written.empty());
            CHECK(track.rebuilds == 0 && track.output == hiResOutput);
            askLater(track);
            CHECK(track.output == kMixer && track.rebuilds == 1 && givenUp == 1 && emptyTracks == 1);
            // The first write that it takes goes back to the output, and stays.
            failAt = SIZE_MAX;
            CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
            CHECK(track.output == hiResOutput && track.rebuilds == 2 && givenUp == 0 && emptyTracks == 0);
            askLater(track);
            hookedStart(&track);
            CHECK(track.active && track.output == hiResOutput && track.rebuilds == 2);
            close(track);
        }
        // Once it has taken some, if only a part of a write, later ones that it takes nothing from change nothing.
        resetFakes();
        FakeTrack track;
        openEmpty(track, how);
        takes = 2 * sizeof(float);
        CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == 2 * sizeof(int16_t));
        failAt = 1;
        CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == kWouldBlock);
        CHECK(hookedWrite(&track, pcm, 0, false) == 0);
        askLater(track);
        CHECK(track.output == hiResOutput && track.rebuilds == 0);
        close(track);
    }
}

void testRetriesWhileNothingIsTaken() {
    puts("an empty track tries to go back once, not at each write it takes nothing from");
    resetFakes();
    FakeTrack track;
    int16_t pcm[8] = {};
    openEmpty(track, kFlushed);
    askLater(track);
    CHECK(track.output == kMixer && track.rebuilds == 1);
    CHECK(hookedWrite(&track, pcm, 0, false) == 0 && track.rebuilds == 1);  // nothing to write: no try
    otherAppPlays = true;
    origWrite = [](void *, const void *, size_t, bool) -> ssize_t { return kWouldBlock; };
    for (int i = 0; i < 3; i++) CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == kWouldBlock);
    CHECK(track.output == kMixer && track.rebuilds == 2);
    otherAppPlays = false;
    hookedFlush(&track);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == kWouldBlock);
    CHECK(track.output == hiResOutput && track.rebuilds == 3 && givenUp == 0);
    askLater(track);  // given up again: a new try
    CHECK(track.output == kMixer && track.rebuilds == 4);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == kWouldBlock);
    CHECK(track.output == hiResOutput && track.rebuilds == 5);
    askLater(track);
    otherAppPlays = true;
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == kWouldBlock);
    CHECK(track.output == kMixer && track.rebuilds == 7);
    otherAppPlays = false;  // nothing to lose: start() tries again
    hookedStart(&track);
    CHECK(track.active && track.output == hiResOutput && track.rebuilds == 8);
    origWrite = fakeWrite;
    close(track);
}

void testCallsDuringWrite() {
    puts("a write in progress keeps the output, and counts for the track and the start it was made for");
    static FakeTrack *current;
    static void (*during)();
    static ssize_t result;
    int16_t pcm[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const ssize_t all = sizeof(pcm), allFloat = 8 * sizeof(float);
    auto write = [&](FakeTrack &track, void (*call)(), ssize_t returns) {
        current = &track;
        during = call;
        result = returns;
        origWrite = [](void *, const void *, size_t, bool) {
            during();
            return result;
        };
        ssize_t status = hookedWrite(&track, pcm, sizeof(pcm), true);
        origWrite = fakeWrite;
        return status;
    };
    for (Emptied how : {kOpened, kFlushed, kStoppedPlaying}) {
        for (bool accepted : {true, false}) {
            resetFakes();
            FakeTrack track;
            openEmpty(track, how);
            CHECK(write(track, [] { askLater(*current); }, accepted ? allFloat : kWouldBlock) ==
                  (accepted ? all : kWouldBlock));
            CHECK(track.rebuilds == 0 && track.output == hiResOutput);
            askLater(track);
            CHECK(track.rebuilds == (accepted ? 0 : 1) && (track.output == kMixer) == !accepted);
            close(track);
        }
    }
    // Flushed meanwhile: what the write still puts in stays.
    resetFakes();
    FakeTrack flushed;
    openEmpty(flushed, kOpened);
    write(flushed, [] { hookedFlush(current); }, allFloat);
    askLater(flushed);
    CHECK(flushed.rebuilds == 0 && emptyTracks == 0);
    close(flushed);
    // Started and paused meanwhile: a paused track, which gives the output up also while the write waits for room.
    FakeTrack paused;
    openEmpty(paused, kOpened);
    write(paused, [] {
        hookedStart(current);
        pauseTrack(*current);
        giveUpHiRes();
    }, allFloat);
    CHECK(paused.output == kMixer && paused.rebuilds == 1);
    close(paused);
    // Started and stopped meanwhile: what it took has played out.
    FakeTrack stopped;
    openEmpty(stopped, kOpened);
    write(stopped, [] {
        hookedStart(current);
        hookedStop(current);
    }, allFloat);
    CHECK(emptyTracks == 1);
    askLater(stopped);
    CHECK(stopped.output == kMixer);
    close(stopped);
    // Released meanwhile, and another track opened in its place: the write isn't that one's.
    FakeTrack reopened;
    openEmpty(reopened, kOpened);
    write(reopened, [] {
        close(*current);
        open(*current);
    }, allFloat);
    CHECK(emptyTracks == 1);
    askLater(reopened);
    CHECK(reopened.output == kMixer);
    close(reopened);
    CHECK(emptyTracks == 0 && givenUp == 0);
}

void testOtherThreadsDuringStart() {
    puts("a write, a stop or a flush from another thread during start() doesn't move the track");
    static int16_t pcm[8] = {};
    for (void (*during)(void *) : {+[](void *track) { hookedWrite(track, pcm, sizeof(pcm), true); }, hookedStop,
                                   hookedFlush}) {
        resetFakes();
        static void (*call)(void *);
        call = during;
        FakeTrack track;
        open(track);
        holderOf(&track)->stoppedAt -= kOpenMs;
        giveUpHiRes();
        otherAppPlays = true;
        origStart = [](void *started) {
            call(started);
            return fakeStart(started);
        };
        hookedStart(&track);
        CHECK(track.active && track.rebuilds == 2 && emptyTracks == 0);
        otherAppPlays = false;
        CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm) && track.rebuilds == 2);
        origStart = fakeStart;
        close(track);
    }
}

void testBusyOutputAfterFlush() {
    puts("a flushed track keeps the audio it takes before start() while another app plays");
    resetFakes();
    FakeTrack track;
    open(track);
    hookedStart(&track);
    pauseTrack(track);
    giveUpHiRes();
    hookedFlush(&track);
    otherAppPlays = true;
    int16_t pcm[8] = {};
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
    const int afterFirstWrite = track.rebuilds;
    for (int i = 0; i < 3; i++) CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm));
    hookedStart(&track);
    CHECK(track.active && track.output == kMixer);
    CHECK(track.rebuilds == afterFirstWrite);  // another rebuild would lose what the app has written
    otherAppPlays = false;
    close(track);
}

void testRetryAtMixerRate() {
    puts("a 48 kHz track tries again once the hi-res output is free");
    for (bool sles : {false, true}) {
        resetFakes();
        FakeTrack track;
        track.rate = 48000;
        open(track, kFormatPcm16, kChannelOutStereo, sles);
        hookedStart(&track);
        pauseTrack(track);
        giveUpHiRes();
        CHECK(track.output == kMixer);
        otherAppPlays = true;
        hookedStart(&track);
        CHECK(track.active && track.output == kMixer);
        pauseTrack(track);
        otherAppPlays = false;
        hookedStart(&track);
        CHECK(track.active && track.output == hiResOutput && hiResOutput != 0);
        close(track);
    }
}

void testRetryAfterWrites() {
    puts("a track that kept its writes on the mixer tries again after a flush, and the next time it's played");
    resetFakes();
    FakeTrack track;
    open(track);
    hookedStart(&track);
    pauseTrack(track);
    giveUpHiRes();
    hookedFlush(&track);
    otherAppPlays = true;
    int16_t pcm[8] = {};
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm) && track.rebuilds == 2);
    hookedStop(&track);  // already stopped: the buffer stays
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), true) == sizeof(pcm) && track.rebuilds == 2);
    hookedFlush(&track);  // nothing left to lose
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm) && track.rebuilds == 3);
    otherAppPlays = false;  // free by now, but the writes stay
    hookedStart(&track);
    CHECK(track.active && track.output == kMixer && track.rebuilds == 3 && givenUp == 1);
    pauseTrack(track);
    hookedStart(&track);
    CHECK(track.output == hiResOutput && track.rebuilds == 4 && givenUp == 0);
    // The writes went to the hi-res output, and the app doesn't play for a while: they stay there when another app
    // asks, until a flush drops them. The next start then takes the output back.
    pauseTrack(track);
    giveUpHiRes();
    hookedFlush(&track);
    CHECK(hookedWrite(&track, pcm, sizeof(pcm), false) == sizeof(pcm) && track.output == hiResOutput);
    holderOf(&track)->stoppedAt -= kDrainMs;
    giveUpHiRes();
    CHECK(track.output == hiResOutput && track.rebuilds == 6 && givenUp == 0);
    hookedFlush(&track);
    holderOf(&track)->stoppedAt -= kDrainMs;
    giveUpHiRes();
    CHECK(track.output == kMixer && givenUp == 1);
    hookedStart(&track);
    CHECK(track.output == hiResOutput && givenUp == 0);
    close(track);
}

void testUncertainOutput() {
    puts("a track isn't moved when its output can't be told from a mixer");
    resetFakes();
    FakeTrack track, chosen;
    open(track);
    chosen.device = 7;  // a device the app chose: perhaps on that device's mixer
    open(chosen);
    hookedStart(&track);
    hookedStart(&chosen);
    pauseTrack(track);
    pauseTrack(chosen);
    streamOutput = 0;
    giveUpHiRes();
    CHECK(track.rebuilds == 0 && chosen.rebuilds == 0);
    streamOutput = kMixer;
    giveUpHiRes();
    CHECK(track.output == kMixer && chosen.rebuilds == 0 && chosen.output == hiResOutput);
    close(track);
    close(chosen);
    // An output at another rate than the track's mixes, also if it isn't the one music goes to.
    FakeTrack mixed;
    open(mixed);
    leaveOutput(&mixed);
    mixed.output = kOtherMixer;
    hookedStart(&mixed);
    pauseTrack(mixed);
    giveUpHiRes();
    CHECK(mixed.rebuilds == 0 && givenUp == 0);
    mixed.output = 0;
    close(mixed);
}

void testMixerOnlyAt48k() {
    puts("a paused track that is on the 48 kHz mixer already is left alone");
    for (bool sles : {false, true}) {
        resetFakes();
        FakeTrack track;
        track.rate = 48000;
        otherAppPlays = true;
        open(track, kFormatPcm16, kChannelOutStereo, sles);
        hookedStart(&track);
        CHECK(track.output == kMixer);
        pauseTrack(track);
        giveUpHiRes();
        CHECK(track.rebuilds == 0);
        otherAppPlays = false;
        close(track);
    }
}

void testWhichTracksAreHeld() {
    puts("only stereo hi-res tracks from Java and OpenSL ES can give the output up");
    CHECK(hiResLayout(44100, kFormatPcmFloat, 0x3) && hiResLayout(48000, 0x6, 0x3) && hiResLayout(96000, 0x1, 0x3));
    CHECK(hiResLayout(48000, 0x1, 0x3f) && hiResLayout(48000, 0x1, 0x63f));
    CHECK(!hiResLayout(48000, 0x1, 0x3) && !hiResLayout(48000, kFormatPcmFloat, 0x1));
    CHECK(!hiResLayout(48000, 0x0a000001, 0x3f) && !hiResLayout(192000, 0x0d000000, 0x63f));  // Dolby, IEC 61937
    auto opens = [](uint32_t format, uint32_t mask, bool sles, bool expected) {
        resetFakes();
        FakeTrack track;
        uint32_t asked = shared->requests;
        open(track, format, mask, sles);
        CHECK(held(track) == expected);
        bool asks = shared->requests != asked;
        close(track);
        return asks;
    };
    CHECK(opens(kFormatPcmFloat, kChannelOutStereo, false, true));   // the app's own float track
    CHECK(opens(kFormatPcmFloat, kChannelOutStereo, true, true));
    CHECK(opens(kFormatPcm16, kChannelOutMono, false, true));        // opened as float stereo
    CHECK(opens(kFormatPcm16, kChannelOut5Point1, false, false));    // asks, but can't be moved to the mixer
    CHECK(!opens(0x0a000001, kChannelOut5Point1, false, false));     // E-AC-3: another output
    // Another library's track (AAudio): asks, but its start() isn't hooked.
    resetFakes();
    FakeTrack track;
    void *noBuffer = nullptr;
    uint32_t asked = shared->requests;
    hookedClientSet(&track, kStreamMusic, 44100, kFormatPcmFloat, kChannelOutStereo, 0, 0,
                    reinterpret_cast<void *>(otherApp), nullptr, 0, &noBuffer, false, 0, kTransferCallback, nullptr, 0,
                    0, nullptr, false, 1.0f, 0);
    CHECK(!held(track) && shared->requests == asked + 1);
    // With the hi-res path off, nothing asks.
    property = "0";
    hookedClientSet(&track, kStreamMusic, 44100, kFormatPcmFloat, kChannelOutStereo, 0, 0,
                    reinterpret_cast<void *>(otherApp), nullptr, 0, &noBuffer, false, 0, kTransferCallback, nullptr, 0,
                    0, nullptr, false, 1.0f, 0);
    CHECK(shared->requests == asked + 1);
}

void testCompanion() {
    puts("the companion process gives every app the same page");
    Shared *pages[2] = {};
    for (auto &page : pages) {
        int ends[2];
        CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, ends) == 0);
        shareWithApp(ends[0]);
        ::close(ends[0]);
        page = receiveShared(ends[1]);
        ::close(ends[1]);
        CHECK(page != nullptr);
    }
    if (pages[0] == nullptr || pages[1] == nullptr) return;
    CHECK(pages[0] != pages[1]);
    pages[0]->requests = 5;
    CHECK(pages[1]->requests == 5);
    munmap(pages[0], kSharedSize);
    munmap(pages[1], kSharedSize);
    int ends[2];  // a companion that sends nothing
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, ends) == 0);
    ::close(ends[0]);
    CHECK(receiveShared(ends[1]) == nullptr);
    ::close(ends[1]);
}

// The module as Zygisk runs it in an app, with the given config.sh and Fire OS's libraries mapped: counts its requests
// for the companion process and collects the functions it hooks.
int companionAsked = 0;
std::vector<std::string> hooked;
char moduleDir[] = "/tmp/pcm-float-XXXXXX";
void runModule(const char *config) {
    companionAsked = 0;
    hooked.clear();
    handoff = monoCenter = usbDirect = false;
    FILE *file = fopen((std::string(moduleDir) + "/config.sh").c_str(), "w");
    CHECK(file != nullptr && fputs(config, file) >= 0 && fclose(file) == 0);
    JNINativeInterface functions = {};
    functions.FindClass = [](JNIEnv *, const char *) -> jclass { return nullptr; };
    functions.ExceptionCheck = [](JNIEnv *) -> jboolean { return JNI_FALSE; };
    JNIEnv env = {};
    env.functions = &functions;
    zygisk::internal::api_table table = {};
    table.getModuleDir = [](void *) { return ::open(moduleDir, O_RDONLY | O_DIRECTORY | O_CLOEXEC); };
    table.connectCompanion = [](void *) {
        companionAsked++;
        int ends[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0) return -1;
        shareWithApp(ends[0]);
        ::close(ends[0]);
        return ends[1];
    };
    table.hookJniNativeMethods = [](JNIEnv *, const char *, JNINativeMethod *methods, int count) {
        for (int i = 0; i < count; i++) hooked.push_back(methods[i].name);
    };
    table.pltHookRegister = [](dev_t, ino_t, const char *symbol, void *, void **) { hooked.push_back(symbol); };
    table.pltHookCommit = [] { return true; };
    zygisk::Api api;
    api.tbl = &table;
    jint number = 0;
    jintArray numbers = nullptr;
    jobjectArray objects = nullptr;
    jstring string = nullptr;
    zygisk::AppSpecializeArgs args = {number, number, numbers, number, objects, number, string, string, string, string};
    nativeTrackField = reinterpret_cast<jfieldID>(&env);
    PcmFloatModule module;
    module.onLoad(&api, &env);
    module.preAppSpecialize(&args);
    module.postAppSpecialize(&args);
    nativeTrackField = nullptr;
}

void testSettings() {
    puts("config.sh: both settings are off unless it says 1, and without the handoff nothing of it is hooked or asked");
    CHECK(!handoff && !monoCenter);  // as the library starts, so also without a config.sh
    CHECK(mkdtemp(moduleDir) != nullptr);
    std::vector<std::string> files;
    for (const char *name : {"active", "libandroid_runtime.so", "libwilhelm.so", "libaudioclient.so"}) {
        files.push_back(std::string(moduleDir) + "/" + name);
        int fd = ::open(files.back().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        CHECK(fd >= 0 && ftruncate(fd, 4096) == 0 &&
              mmap(nullptr, 4096, PROT_READ, MAP_SHARED, fd, 0) != MAP_FAILED);  // stays mapped
        ::close(fd);
    }
    const std::vector<std::string> conversion = {"native_release", "native_finalize", kSetSymbol, kWriteSymbol,
                                                 kDevicesSymbol, kSetSymbol, kConstructSymbol};
    for (const char *config : {"", "HIRES_HANDOFF=0\n", "#HIRES_HANDOFF=1\nHIRES_HANDOFF=10\nHIRES_HANDOFF= 1\n"}) {
        runModule(config);
        CHECK(!handoff && !monoCenter && companionAsked == 0 && shared == nullptr && hooked == conversion);
    }
    runModule("MONO_MOVIE_CENTER=1\nHIRES_HANDOFF=0\n");
    CHECK(monoCenter && !handoff && companionAsked == 0);
    runModule("MONO_MOVIE_CENTER=0\nHIRES_HANDOFF=1\n");
    CHECK(handoff && !monoCenter && companionAsked == 1 && shared != nullptr);
    auto times = [](const char *symbol) { return std::count(hooked.begin(), hooked.end(), symbol); };
    for (const char *symbol : {kStartSymbol, kStopSymbol, kFlushSymbol}) CHECK(times(symbol) == 2);
    CHECK(times(kCheckSymbol) == 1 && hooked.size() == conversion.size() + 7);
    CHECK(!canGiveUp);  // Android's own functions aren't here
    // Direct USB output: the marker the module's post-fs-data.sh leaves at boot.
    CHECK(!usbDirect);
    if (shared != nullptr) munmap(shared, kSharedSize);
    shared = nullptr;
    std::string marker = std::string(moduleDir) + "/usb-direct";
    int made = ::open(marker.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    CHECK(made >= 0 && ::close(made) == 0);
    runModule("");
    CHECK(usbDirect && !handoff);
    unlink(marker.c_str());
    runModule("");
    CHECK(!usbDirect);
    if (shared != nullptr) munmap(shared, kSharedSize);
    shared = nullptr;
    // The config.sh the module ships.
    int shipped = ::open("modules/native-pcm", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    handoff = monoCenter = false;
    CHECK(shipped >= 0);
    readConfig(shipped);
    ::close(shipped);
    CHECK(!handoff && !monoCenter);
    files.push_back(std::string(moduleDir) + "/config.sh");
    for (const auto &file : files) unlink(file.c_str());
    CHECK(rmdir(moduleDir) == 0);
}

// Another app, in its own process: holds a paused hi-res track, reports its output when told to, and exits.
void testOtherProcess() {
    puts("an app's request reaches a paused app in another process, and never waits long");
    int64_t start = nowMs();
    askForHiRes();  // nobody watches
    CHECK(nowMs() - start < 50);

    int up[2], down[2];
    CHECK(pipe(up) == 0 && pipe(down) == 0);
    pid_t child = fork();
    if (child == 0) {
        FakeTrack track;
        open(track);
        hookedStart(&track);
        pauseTrack(track);
        usleep(100000);  // its watcher waits
        char byte = 'r';
        if (::write(up[1], &byte, 1) != 1 || ::read(down[0], &byte, 1) != 1) _exit(2);
        byte = track.output == kMixer ? 'm' : 'h';
        _exit(::write(up[1], &byte, 1) == 1 ? 0 : 2);
    }
    char byte = 0;
    CHECK(::read(up[0], &byte, 1) == 1 && byte == 'r');
    uint32_t answers = shared->answers;
    start = nowMs();
    askForHiRes();
    CHECK(nowMs() - start < kAnswerMs && shared->answers == answers + 1);
    // A stopped app isn't waiting any more, so it isn't waited for.
    int status = -1;
    kill(child, SIGSTOP);
    CHECK(waitpid(child, &status, WUNTRACED) == child && WIFSTOPPED(status));
    start = nowMs();
    askForHiRes();
    CHECK(nowMs() - start < 50);
    kill(child, SIGCONT);
    CHECK(::write(down[1], &byte, 1) == 1 && ::read(up[0], &byte, 1) == 1 && byte == 'm');
    CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    for (int fd : {up[0], up[1], down[0], down[1]}) ::close(fd);

    // An app that is told but doesn't answer is waited for until the limit, not longer.
    std::thread silent([] { futexWait(&shared->requests, shared->requests, -1); });
    usleep(100000);  // it waits
    start = nowMs();
    askForHiRes();
    int64_t waited = nowMs() - start;
    CHECK(waited >= kAnswerMs - 5 && waited < kAnswerMs + 200);
    silent.join();
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps what was printed
    origSet = fakeSet;
    origWrite = fakeWrite;
    origClientSet = fakeSet;
    origConstruct = fakeConstruct;
    testSettings();
    if (pthread_key_create(&scratchKey, freeScratch) != 0 || pthread_key_create(&slesKey, nullptr) != 0) return 2;
    // Without the shared page, all of this runs as it does when the companion process can't be reached.
    testConversion();
    testUsbConversion();
    testUsbLeftAlone();
    testFallback();
    testThreadBuffers();
    testPartialWrites();
    testOpenSl();
    testOpenSlUsb();
    testOpenSlLeftAlone();
    testOpenSlThreadBuffers();
    CHECK(holderOf(nullptr) == &holders[0] && !watching);
    testCompanion();
    void *page = mmap(nullptr, kSharedSize, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED) return 2;
    shared = static_cast<Shared *>(page);
    setUpFakeTracks();
    canGiveUp = true;
    testOtherProcess();  // first: it forks, so before this process has a watcher thread
    testGiveUp();
    testGiveUpUnplayed();
    testUnplayedWithAudio();
    testGiveUpWhilePlaying();
    testTakeBackLater();
    testTakeBackOnUsb();
    testWritesAfterGivingUp();
    testWritesBeforePlaying();
    testWritesThatTakeNothing();
    testRetriesWhileNothingIsTaken();
    testCallsDuringWrite();
    testOtherThreadsDuringStart();
    testBusyOutputAfterFlush();
    testRetryAfterWrites();
    testRetryAtMixerRate();
    testMixerOnlyAt48k();
    testUncertainOutput();
    testWhichTracksAreHeld();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    puts("PASS: native-rate PCM library host tests");
    return 0;
}
