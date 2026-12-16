// Host tests for the native-rate PCM library (src/pcm-float/pcm_float.cpp): run tests/pcm-float.sh.
// The library is compiled into this file with fake AudioTrack::set and write, and with its allocations counted.
#include <android/log.h>
#include <fcntl.h>
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysmacros.h>
#include <sys/system_properties.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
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

// AudioTrack::set: records each call, fails a float open when floatFails, and, as Android 9's does, a negative
// notificationFrames without the fast flag.
struct SetCall {
    uint32_t format, channelMask, flags;
    void *cbf;
    int32_t notificationFrames;
};
std::vector<SetCall> setCalls;
bool floatFails = false;
int fakeSet(void *, int, uint32_t, uint32_t format, uint32_t channelMask, size_t, uint32_t flags, void *cbf, void *,
            int32_t notificationFrames, void *const *, bool, int, int, const void *, uint32_t, int,
            const audio_attributes_t *, bool, float, int) {
    setCalls.push_back({format, channelMask, flags, cbf, notificationFrames});
    if (notificationFrames < 0 && !(flags & 0x4)) return -22;
    return floatFails && format == kFormatPcmFloat ? -22 : 0;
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

// AudioTrack::write: keeps what it is given, accepting at most `accept` bytes per call (all when 0); a call listed in
// `fail` returns WOULD_BLOCK instead.
std::mutex writeLock;
std::vector<uint8_t> written;
std::vector<size_t> writeSizes;
size_t accept = 0;
size_t failAt = SIZE_MAX;
ssize_t fakeWrite(void *, const void *buffer, size_t size, bool) {
    std::lock_guard<std::mutex> guard(writeLock);
    if (writeSizes.size() == failAt) {
        writeSizes.push_back(size);
        return -11;
    }
    writeSizes.push_back(size);
    size_t take = accept && accept < size ? accept : size;
    const auto *bytes = static_cast<const uint8_t *>(buffer);
    written.insert(written.end(), bytes, bytes + take);
    return static_cast<ssize_t>(take);
}

uint32_t devices = kDeviceOutHdmi;
uint32_t fakeDevices(int) { return devices; }

void resetFakes() {
    setCalls.clear();
    floatFails = false;
    written.clear();
    writeSizes.clear();
    accept = 0;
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
    accept = 100 * 2 * sizeof(float);
    CHECK(hookedWrite(&track, pcm.data(), bytes, false) == 100 * 4);
    CHECK(writeSizes.size() == 1);

    // WOULD_BLOCK on the second chunk: the first chunk's bytes; on the first: the error.
    accept = 0;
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
    accept = 8;  // one frame, then stop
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

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps what was printed
    origSet = fakeSet;
    origWrite = fakeWrite;
    origClientSet = fakeSet;
    origConstruct = fakeConstruct;
    if (pthread_key_create(&scratchKey, freeScratch) != 0 || pthread_key_create(&slesKey, nullptr) != 0) return 2;
    testConversion();
    testFallback();
    testThreadBuffers();
    testPartialWrites();
    testOpenSl();
    testOpenSlLeftAlone();
    testOpenSlThreadBuffers();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    puts("PASS: native-rate PCM library host tests");
    return 0;
}
