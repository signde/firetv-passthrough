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

// AudioTrack::set: records each call, fails a float open when floatFails.
struct SetCall {
    uint32_t format, channelMask;
};
std::vector<SetCall> setCalls;
bool floatFails = false;
int fakeSet(void *, int, uint32_t, uint32_t format, uint32_t channelMask, size_t, uint32_t, void *, void *, int32_t,
            void *const *, bool, int, int, const void *, uint32_t, int, const audio_attributes_t *, bool, float, int) {
    setCalls.push_back({format, channelMask});
    return floatFails && format == kFormatPcmFloat ? -22 : 0;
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

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps what was printed
    origSet = fakeSet;
    origWrite = fakeWrite;
    if (pthread_key_create(&scratchKey, freeScratch) != 0) return 2;
    testConversion();
    testFallback();
    testThreadBuffers();
    testPartialWrites();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    puts("PASS: native-rate PCM library host tests");
    return 0;
}
