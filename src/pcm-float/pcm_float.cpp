// Native-rate PCM for Java AudioTrack and OpenSL ES apps on Fire TV Cube 3: the Zygisk companion module's library
// (Fire OS 7 / Android 9, 32-bit ARM).
//
// Fire OS has a hi-res PCM path: with highresaudio.enable set, an app's float, 32-bit or above-48 kHz track goes to
// a direct output and Amazon's hires renderer, which writes it to HDMI at its own rate, unchanged. Multichannel PCM
// of any format already takes that renderer. 16-bit stereo at 44.1 or 48 kHz never does: it goes through Android's
// mixer, which resamples 44.1 kHz to 48 kHz. Neither does mono at any rate: the renderer has no 1-channel layout.
// Fire TV AV sets the property (ENABLE_NATIVE_RATE_PCM=1) once its hi-res port guard is in the audio HAL.
//
// In each app process this hooks the two calls Java's AudioTrack makes into libaudioclient, through
// libandroid_runtime's PLT: set() opens a qualifying media track as float in a layout the renderer takes, and
// write() converts each buffer, exactly (a 16-bit sample becomes sample / 32768; a float sample is copied):
// - 16-bit stereo at 44.1 or 48 kHz: float stereo.
// - Mono, 16-bit or float, at 44.1 to 192 kHz: float stereo with the same samples left and right. With
//   MONO_MOVIE_CENTER=1 in the module's config.sh, a movie track (content type movie) while music plays to HDMI goes
//   to the center channel of float 5.1 instead, the other channels silent, as a receiver plays a 1.0 film track.
// Only while the property is set: a track opened without it is left as it is. If the float track can't be opened,
// the track is opened as the app asked. Java's AudioTrack still sees the track it asked for. JNI release and
// finalize forget the track. Every other track passes through untouched. The library unloads itself from each app
// before anything is hooked unless the module's post-fs-data.sh found Native-rate PCM on in Fire TV AV at boot.
//
// OpenSL ES buffer queue players get the same conversion. libwilhelm creates a player's AudioTrack with the
// constructor hooked here (through libwilhelm's PLT), and the constructor calls set() through libaudioclient's own
// PLT. That set() call opens a qualifying track as float, as a player in performance mode none, with output flags 0
// like a Java track (the Cube's HDMI output has no fast mixer, so a fast request was denied anyway), and with a
// callback around libwilhelm's: libwilhelm fills a buffer in the player's format, which is converted into the
// track's. libwilhelm still sees the track it asked for. AAudio is left alone: its legacy path reads the format and
// channel count back from its AudioTrack and reports them to the app, and its default format, float, takes the
// hi-res path already.

#include <android/log.h>
#include <fcntl.h>
#include <jni.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>

#include "zygisk.hpp"

#define TAG "FireTVAV-pcm"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, TAG, __VA_ARGS__)

namespace {

// system/audio.h (Android 9)
constexpr uint32_t kFormatPcm16 = 0x1;
constexpr uint32_t kFormatPcmFloat = 0x5;
constexpr uint32_t kChannelOutMono = 0x1, kChannelOutStereo = 0x3, kChannelOut5Point1 = 0x3f;
constexpr int kStreamMusic = 3;
constexpr uint32_t kDeviceOutHdmi = 0x400;
// Outputs Android's audio policy prefers over HDMI when they are connected: wired headset and headphones,
// Bluetooth A2DP, USB accessory, device and headset, hearing aid.
constexpr uint32_t kDeviceOutPersonal = 0x4 | 0x8 | 0x80 | 0x100 | 0x200 | 0x2000 | 0x4000 | 0x4000000 | 0x8000000;
constexpr uint32_t kUsageMedia = 1;
constexpr uint32_t kContentUnknown = 0, kContentMusic = 2, kContentMovie = 3;
constexpr uint32_t kAttrFlagHwAvSync = 0x10, kAttrFlagLowLatency = 0x100;
constexpr int kTransferDefault = 0, kTransferCallback = 1, kTransferSync = 3;  // AudioTrack::transfer_type
constexpr int kEventMoreData = 0;                                             // AudioTrack::EVENT_MORE_DATA
// The output flags an OpenSL ES performance mode asks for: fast, deep buffer, raw.
constexpr uint32_t kPerformanceFlags = 0x4 | 0x8 | 0x100;

struct audio_attributes_t {
    uint32_t content_type;
    uint32_t usage;
    uint32_t source;
    uint32_t flags;
    char tags[256];
};

// android::AudioTrack::set(...) on Android 9, with `this` first. sharedBuffer is a const sp<IMemory>&.
using SetFn = int (*)(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                      size_t frameCount, uint32_t flags, void *cbf, void *user, int32_t notificationFrames,
                      void *const *sharedBuffer, bool threadCanCallJava, int sessionId, int transferType,
                      const void *offloadInfo, uint32_t uid, int pid, const audio_attributes_t *attributes,
                      bool doNotReconnect, float maxRequiredSpeed, int selectedDeviceId);
using WriteFn = ssize_t (*)(void *self, const void *buffer, size_t userSize, bool blocking);
using DevicesForStreamFn = uint32_t (*)(int stream);
using JniVoidFn = void (*)(JNIEnv *, jobject);
// AudioTrack's callback, and the AudioTrack::Buffer that EVENT_MORE_DATA passes it on Android 9.
using CallbackFn = void (*)(int event, void *user, void *info);
struct TrackBuffer {
    size_t frameCount;
    size_t size;
    void *raw;
};
// The android::AudioTrack constructor libwilhelm calls (C1), with `this` first. It returns `this`.
using ConstructFn = void *(*)(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                              size_t frameCount, uint32_t flags, CallbackFn cbf, void *user, int32_t notificationFrames,
                              int sessionId, int transferType, const void *offloadInfo, uint32_t uid, int pid,
                              const audio_attributes_t *attributes, bool doNotReconnect, float maxRequiredSpeed,
                              int selectedDeviceId);

constexpr const char *kSetSymbol =
    "_ZN7android10AudioTrack3setE19audio_stream_type_tj14audio_format_tjj20audio_output_flags_tPFviPvS4_ES4_"
    "iRKNS_2spINS_7IMemoryEEEb15audio_session_tNS0_13transfer_typeEPK20audio_offload_info_tjiPK18audio_"
    "attributes_tbfi";
constexpr const char *kWriteSymbol = "_ZN7android10AudioTrack5writeEPKvjb";
constexpr const char *kDevicesSymbol = "_ZN7android11AudioSystem19getDevicesForStreamE19audio_stream_type_t";
constexpr const char *kConstructSymbol =
    "_ZN7android10AudioTrackC1E19audio_stream_type_tj14audio_format_tjj20audio_output_flags_tPFviPvS4_ES4_i15audio_"
    "session_tNS0_13transfer_typeEPK20audio_offload_info_tjiPK18audio_attributes_tbfi";
constexpr const char *kMonoCenterOn = "MONO_MOVIE_CENTER=1";

SetFn origSet = nullptr;
WriteFn origWrite = nullptr;
DevicesForStreamFn origDevicesForStream = nullptr;
SetFn origClientSet = nullptr;  // set() as libaudioclient's own constructors call it
ConstructFn origConstruct = nullptr;
JniVoidFn origRelease = nullptr;
JniVoidFn origFinalize = nullptr;
jfieldID nativeTrackField = nullptr;
char processName[128] = "?";
bool monoCenter = false;  // MONO_MOVIE_CENTER, read when the app starts

// How a converted track's writes are turned into the float track that was opened.
enum Kind : uint8_t {
    kNone = 0,
    kStereo16,         // 16-bit stereo -> float stereo
    kMono16Stereo,     // 16-bit mono -> float stereo, same sample left and right
    kMonoFloatStereo,  // float mono -> float stereo, same sample left and right
    kMono16Center,     // 16-bit mono -> float 5.1, center only
    kMonoFloatCenter,  // float mono -> float 5.1, center only
};

size_t inFrameBytes(Kind kind) {
    return kind == kStereo16 || kind == kMonoFloatStereo || kind == kMonoFloatCenter ? 4 : 2;
}
int outChannels(Kind kind) { return kind == kMono16Center || kind == kMonoFloatCenter ? 6 : 2; }

// The native AudioTracks this process opened as float, with their kind. A track is added by set() and removed by
// JNI release or finalize; set() also clears a reused address. When the table is full, new tracks are left as they
// are.
constexpr int kSlots = 256;
std::atomic<void *> converted[kSlots];
std::atomic<uint8_t> kinds[kSlots];

Kind kindOf(void *track) {
    for (int i = 0; i < kSlots; i++)
        if (converted[i].load(std::memory_order_acquire) == track)
            return static_cast<Kind>(kinds[i].load(std::memory_order_acquire));
    return kNone;
}

void forget(void *track) {
    if (track == nullptr) return;
    for (auto &slot : converted) {
        void *expected = track;
        slot.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    }
}

std::atomic<void *> *reserveSlot(void *track, Kind kind) {
    for (int i = 0; i < kSlots; i++) {
        void *expected = nullptr;
        if (converted[i].compare_exchange_strong(expected, track, std::memory_order_acq_rel)) {
            kinds[i].store(kind, std::memory_order_release);  // before set() returns, so before any write
            return &converted[i];
        }
    }
    return nullptr;
}

bool hiResEnabled() {
    // Mirrors property_get_bool(), which Fire OS uses for this property.
    char value[PROP_VALUE_MAX] = {};
    __system_property_get("highresaudio.enable", value);
    return !strcmp(value, "1") || !strcmp(value, "true") || !strcmp(value, "y") || !strcmp(value, "yes") ||
           !strcmp(value, "on");
}

bool isLine(const char *line, size_t lineLength, const char *key) {
    return lineLength == strlen(key) && !strncmp(line, key, lineLength);
}

// Reads config.sh in the module folder: mono movie tracks go to the center channel only when it has the line
// MONO_MOVIE_CENTER=1.
void readConfig(int moduleDir) {
    int fd = openat(moduleDir, "config.sh", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    char text[8192];
    ssize_t length = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (length <= 0) return;
    text[length] = '\0';
    for (const char *line = text; *line != '\0';) {
        const char *end = strchr(line, '\n');
        size_t lineLength = end ? static_cast<size_t>(end - line) : strlen(line);
        if (isLine(line, lineLength, kMonoCenterOn)) monoCenter = true;
        if (end == nullptr) break;
        line = end + 1;
    }
}

bool hiResRate(uint32_t sampleRate) {
    return sampleRate == 44100 || sampleRate == 48000 || sampleRate == 88200 || sampleRate == 96000 ||
           sampleRate == 176400 || sampleRate == 192000;
}

// True when music plays to HDMI and to no personal output (where a 5.1 track would be mixed down).
bool musicOnHdmi() {
    if (origDevicesForStream == nullptr) return false;
    uint32_t devices = origDevicesForStream(kStreamMusic);
    return (devices & kDeviceOutHdmi) && !(devices & kDeviceOutPersonal);
}

// A media track: usage media, content unknown, music or movie, and no hardware A/V sync or low latency asked for.
bool mediaAttributes(const audio_attributes_t *attributes) {
    if (attributes == nullptr || attributes->usage != kUsageMedia) return false;
    if (attributes->content_type != kContentUnknown && attributes->content_type != kContentMusic &&
        attributes->content_type != kContentMovie)
        return false;
    return !(attributes->flags & (kAttrFlagHwAvSync | kAttrFlagLowLatency));
}

// How a track in this format is converted, only while the hi-res path is on.
Kind formatKind(uint32_t sampleRate, uint32_t format, uint32_t channelMask, bool movie) {
    bool mono = channelMask == kChannelOutMono && (format == kFormatPcm16 || format == kFormatPcmFloat) &&
                hiResRate(sampleRate);
    bool stereo = channelMask == kChannelOutStereo && format == kFormatPcm16 &&
                  (sampleRate == 44100 || sampleRate == 48000);
    if ((!mono && !stereo) || !hiResEnabled()) return kNone;
    if (stereo) return kStereo16;
    bool center = monoCenter && movie && musicOnHdmi();
    if (format == kFormatPcm16) return center ? kMono16Center : kMono16Stereo;
    return center ? kMonoFloatCenter : kMonoFloatStereo;
}

Kind qualifies(uint32_t sampleRate, uint32_t format, uint32_t channelMask, uint32_t flags,
               void *const *sharedBuffer, int transferType, const audio_attributes_t *attributes) {
    if (flags != 0 || transferType != kTransferSync) return kNone;
    if (sharedBuffer != nullptr && *sharedBuffer != nullptr) return kNone;
    if (!mediaAttributes(attributes)) return kNone;
    // Never open a float track unless its writes will be converted.
    if (origWrite == nullptr) return kNone;
    return formatKind(sampleRate, format, channelMask, attributes->content_type == kContentMovie);
}

const char *describe(Kind kind) {
    switch (kind) {
        case kStereo16: return "16-bit stereo media track opened as float";
        case kMono16Stereo: return "16-bit mono media track opened as float stereo (left and right)";
        case kMonoFloatStereo: return "float mono media track opened as float stereo (left and right)";
        case kMono16Center: return "16-bit mono movie track opened as float 5.1 (center)";
        case kMonoFloatCenter: return "float mono movie track opened as float 5.1 (center)";
        default: return "?";
    }
}

int hookedSet(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
              size_t frameCount, uint32_t flags, void *cbf, void *user, int32_t notificationFrames,
              void *const *sharedBuffer, bool threadCanCallJava, int sessionId, int transferType,
              const void *offloadInfo, uint32_t uid, int pid, const audio_attributes_t *attributes,
              bool doNotReconnect, float maxRequiredSpeed, int selectedDeviceId) {
    forget(self);
    std::atomic<void *> *slot = nullptr;
    Kind kind = qualifies(sampleRate, format, channelMask, flags, sharedBuffer, transferType, attributes);
    if (kind != kNone) {
        slot = reserveSlot(self, kind);
        if (slot == nullptr) LOGW("%s: too many open tracks, leaving a track as it is", processName);
    }
    if (slot != nullptr) {
        uint32_t mask = outChannels(kind) == 6 ? kChannelOut5Point1 : kChannelOutStereo;
        // frameCount and notificationFrames count frames, which stay the same.
        int status = origSet(self, streamType, sampleRate, kFormatPcmFloat, mask, frameCount, flags, cbf, user,
                             notificationFrames, sharedBuffer, threadCanCallJava, sessionId, transferType, offloadInfo,
                             uid, pid, attributes, doNotReconnect, maxRequiredSpeed, selectedDeviceId);
        if (status == 0) {
            LOGI("%s: %u Hz %s for the hi-res path", processName, sampleRate, describe(kind));
            return status;
        }
        slot->store(nullptr, std::memory_order_release);
        LOGW("%s: opening a %u Hz float track failed (%d), opening it as the app asked", processName, sampleRate,
             status);
        // set() keeps no track when it fails (AudioTrack's mAudioTrack stays null), so it can run again.
    }
    return origSet(self, streamType, sampleRate, format, channelMask, frameCount, flags, cbf, user, notificationFrames,
                   sharedBuffer, threadCanCallJava, sessionId, transferType, offloadInfo, uid, pid, attributes,
                   doNotReconnect, maxRequiredSpeed, selectedDeviceId);
}

// Each writing thread's conversion buffer, freed by the key's destructor when the thread exits.
struct Scratch {
    float *data;
    size_t samples;
};
pthread_key_t scratchKey;

void freeScratch(void *value) {
    auto *scratch = static_cast<Scratch *>(value);
    free(scratch->data);
    free(scratch);
}

// A write is converted and passed on at most this many frames at a time, so a buffer never grows past
// kChunkFrames * 6 floats (96 KiB), whatever size the app writes.
constexpr size_t kChunkFrames = 4096;

float *scratchFor(size_t samples) {
    auto *scratch = static_cast<Scratch *>(pthread_getspecific(scratchKey));
    if (scratch == nullptr) {
        scratch = static_cast<Scratch *>(calloc(1, sizeof(Scratch)));
        if (scratch == nullptr) return nullptr;
        if (pthread_setspecific(scratchKey, scratch) != 0) {
            free(scratch);
            return nullptr;
        }
    }
    if (samples > scratch->samples) {
        auto *grown = static_cast<float *>(realloc(scratch->data, samples * sizeof(float)));
        if (grown == nullptr) return nullptr;
        scratch->data = grown;
        scratch->samples = samples;
    }
    return scratch->data;
}

void convert(Kind kind, const void *buffer, size_t frames, float *out) {
    const auto *in16 = static_cast<const int16_t *>(buffer);
    const auto *inFloat = static_cast<const float *>(buffer);
    constexpr float kScale = 1.0f / 32768.0f;
    switch (kind) {
        case kStereo16:
            for (size_t i = 0; i < 2 * frames; i++) out[i] = static_cast<float>(in16[i]) * kScale;
            break;
        case kMono16Stereo:
            for (size_t f = 0; f < frames; f++) out[2 * f] = out[2 * f + 1] = static_cast<float>(in16[f]) * kScale;
            break;
        case kMonoFloatStereo:
            for (size_t f = 0; f < frames; f++) out[2 * f] = out[2 * f + 1] = inFloat[f];
            break;
        case kMono16Center:
        case kMonoFloatCenter:
            memset(out, 0, frames * 6 * sizeof(float));
            for (size_t f = 0; f < frames; f++)  // 5.1: FL FR FC LFE BL BR
                out[6 * f + 2] = kind == kMono16Center ? static_cast<float>(in16[f]) * kScale : inFloat[f];
            break;
        default:
            break;
    }
}

// Returns the app's bytes written, as AudioTrack::write does: whole frames only, fewer than asked when a non-blocking
// write fills the buffer or the track stops, and an error only when nothing was written.
ssize_t hookedWrite(void *self, const void *buffer, size_t userSize, bool blocking) {
    Kind kind = buffer == nullptr || static_cast<ssize_t>(userSize) <= 0 ? kNone : kindOf(self);
    if (kind == kNone) return origWrite(self, buffer, userSize, blocking);
    size_t inFrame = inFrameBytes(kind);
    size_t outFrame = outChannels(kind) * sizeof(float);
    size_t frames = userSize / inFrame;
    if (frames == 0) return origWrite(self, buffer, 0, blocking);
    float *out = scratchFor((frames < kChunkFrames ? frames : kChunkFrames) * outChannels(kind));
    if (out == nullptr) return -12;  // NO_MEMORY
    const auto *in = static_cast<const uint8_t *>(buffer);
    size_t done = 0;
    while (done < frames) {
        size_t chunk = frames - done < kChunkFrames ? frames - done : kChunkFrames;
        convert(kind, in + done * inFrame, chunk, out);
        ssize_t written = origWrite(self, out, chunk * outFrame, blocking);
        if (written < 0) return done > 0 ? static_cast<ssize_t>(done * inFrame) : written;
        size_t writtenFrames = static_cast<size_t>(written) / outFrame;
        done += writtenFrames;
        if (writtenFrames < chunk) break;
    }
    return static_cast<ssize_t>(done * inFrame);
}

// OpenSL ES. libwilhelm's callback, which the converting callbacks call: libwilhelm has one for all its players.
std::atomic<CallbackFn> slesCallback{nullptr};
// Each thread's conversion for the set() call that libwilhelm's constructor call is making: hookedConstruct sets it
// and hookedClientSet takes it.
pthread_key_t slesKey;

// A buffer queue player's track to convert: media, by its attributes or, without them, the music stream (set() then
// gives it usage media and content music); libwilhelm's callback; and no output flags but those of an OpenSL ES
// performance mode.
Kind slesQualifies(int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask, uint32_t flags,
                   CallbackFn cbf, int transferType, const audio_attributes_t *attributes) {
    if (cbf == nullptr || (transferType != kTransferDefault && transferType != kTransferCallback)) return kNone;
    if ((flags & ~kPerformanceFlags) != 0) return kNone;
    if (attributes != nullptr ? !mediaAttributes(attributes) : streamType != kStreamMusic) return kNone;
    // Never open a float track unless its callback will be converted.
    if (origClientSet == nullptr) return kNone;
    Kind kind = formatKind(sampleRate, format, channelMask,
                           attributes != nullptr && attributes->content_type == kContentMovie);
    if (kind == kNone) return kNone;
    CallbackFn expected = nullptr;
    if (!slesCallback.compare_exchange_strong(expected, cbf, std::memory_order_acq_rel) && expected != cbf) {
        LOGW("%s: a second OpenSL ES callback, leaving its track as it is", processName);
        return kNone;
    }
    return kind;
}

// Fills a converted track's float buffer: libwilhelm's callback fills a buffer in the player's format, at most
// kChunkFrames frames, which is converted into it. Other events pass straight through. A size past what was asked
// stops the callbacks, as AudioTrack does for the app. A trailing part frame stays a part frame: AudioTrack releases
// whole frames only, and reads a size of 0 as no data.
template <Kind kind>
void convertingCallback(int event, void *user, void *info) {
    CallbackFn callback = slesCallback.load(std::memory_order_acquire);
    if (event != kEventMoreData || info == nullptr) {
        callback(event, user, info);
        return;
    }
    auto *buffer = static_cast<TrackBuffer *>(info);
    const size_t inFrame = inFrameBytes(kind), outFrame = outChannels(kind) * sizeof(float);
    size_t frames = buffer->size / outFrame;
    if (frames > kChunkFrames) frames = kChunkFrames;
    void *in = scratchFor(frames > 0 ? frames : 1);  // a frame in the player's format fits in one float
    if (in == nullptr) {
        buffer->size = 0;  // nothing this time: AudioTrack asks again
        return;
    }
    TrackBuffer app = {frames, frames * inFrame, in};
    callback(event, user, &app);
    if (app.size > frames * inFrame) {
        buffer->size = SIZE_MAX;
        return;
    }
    size_t done = app.size / inFrame;
    convert(kind, in, done, static_cast<float *>(buffer->raw));
    buffer->size = done * outFrame + app.size % inFrame;
}

CallbackFn callbackFor(Kind kind) {
    switch (kind) {
        case kStereo16: return convertingCallback<kStereo16>;
        case kMono16Stereo: return convertingCallback<kMono16Stereo>;
        case kMonoFloatStereo: return convertingCallback<kMonoFloatStereo>;
        case kMono16Center: return convertingCallback<kMono16Center>;
        case kMonoFloatCenter: return convertingCallback<kMonoFloatCenter>;
        default: return nullptr;
    }
}

void *hookedConstruct(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                      size_t frameCount, uint32_t flags, CallbackFn cbf, void *user, int32_t notificationFrames,
                      int sessionId, int transferType, const void *offloadInfo, uint32_t uid, int pid,
                      const audio_attributes_t *attributes, bool doNotReconnect, float maxRequiredSpeed,
                      int selectedDeviceId) {
    Kind kind = slesQualifies(streamType, sampleRate, format, channelMask, flags, cbf, transferType, attributes);
    bool pending = kind != kNone &&
                   pthread_setspecific(slesKey, reinterpret_cast<void *>(static_cast<uintptr_t>(kind))) == 0;
    void *track = origConstruct(self, streamType, sampleRate, format, channelMask, frameCount, flags, cbf, user,
                                notificationFrames, sessionId, transferType, offloadInfo, uid, pid, attributes,
                                doNotReconnect, maxRequiredSpeed, selectedDeviceId);
    if (pending) pthread_setspecific(slesKey, nullptr);  // in case the constructor didn't call set() through the hook
    return track;
}

// set() as libaudioclient's constructors call it: opens the track libwilhelm's constructor call is making as float.
// Every other call passes through.
int hookedClientSet(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                    size_t frameCount, uint32_t flags, void *cbf, void *user, int32_t notificationFrames,
                    void *const *sharedBuffer, bool threadCanCallJava, int sessionId, int transferType,
                    const void *offloadInfo, uint32_t uid, int pid, const audio_attributes_t *attributes,
                    bool doNotReconnect, float maxRequiredSpeed, int selectedDeviceId) {
    auto kind = static_cast<Kind>(reinterpret_cast<uintptr_t>(pthread_getspecific(slesKey)));
    if (kind != kNone) {
        pthread_setspecific(slesKey, nullptr);
        uint32_t mask = outChannels(kind) == 6 ? kChannelOut5Point1 : kChannelOutStereo;
        // Opened as libwilhelm opens a player in performance mode none: output flags 0, and notificationFrames 0 in
        // place of a negative count (sub-buffers per buffer, which set() takes only for a fast track). frameCount and
        // a positive notificationFrames count frames, which stay the same.
        int32_t notification = notificationFrames < 0 ? 0 : notificationFrames;
        int status = origClientSet(self, streamType, sampleRate, kFormatPcmFloat, mask, frameCount, 0,
                                   reinterpret_cast<void *>(callbackFor(kind)), user, notification, sharedBuffer,
                                   threadCanCallJava, sessionId, transferType, offloadInfo, uid, pid, attributes,
                                   doNotReconnect, maxRequiredSpeed, selectedDeviceId);
        if (status == 0) {
            LOGI("%s: OpenSL ES %u Hz %s for the hi-res path (asked for output flags 0x%x)", processName, sampleRate,
                 describe(kind), flags);
            return status;
        }
        LOGW("%s: opening an OpenSL ES %u Hz float track failed (%d), opening it as the app asked", processName,
             sampleRate, status);
    }
    return origClientSet(self, streamType, sampleRate, format, channelMask, frameCount, flags, cbf, user,
                         notificationFrames, sharedBuffer, threadCanCallJava, sessionId, transferType, offloadInfo,
                         uid, pid, attributes, doNotReconnect, maxRequiredSpeed, selectedDeviceId);
}

uint32_t hookedDevicesForStream(int stream) { return origDevicesForStream ? origDevicesForStream(stream) : 0; }

void *nativeTrack(JNIEnv *env, jobject thiz) {
    if (nativeTrackField == nullptr) return nullptr;
    return reinterpret_cast<void *>(static_cast<intptr_t>(env->GetLongField(thiz, nativeTrackField)));
}

void hookedRelease(JNIEnv *env, jobject thiz) {
    forget(nativeTrack(env, thiz));
    origRelease(env, thiz);
}

void hookedFinalize(JNIEnv *env, jobject thiz) {
    forget(nativeTrack(env, thiz));
    origFinalize(env, thiz);
}

bool findLibrary(const char *suffix, dev_t *dev, ino_t *inode) {
    FILE *maps = fopen("/proc/self/maps", "re");
    if (maps == nullptr) return false;
    char line[512];
    bool found = false;
    size_t suffixLength = strlen(suffix);
    while (!found && fgets(line, sizeof(line), maps) != nullptr) {
        unsigned int major, minor;
        unsigned long node;
        char path[256] = {};
        if (sscanf(line, "%*x-%*x %*s %*x %x:%x %lu %255s", &major, &minor, &node, path) != 4) continue;
        size_t length = strlen(path);
        if (length >= suffixLength && !strcmp(path + length - suffixLength, suffix)) {
            *dev = makedev(major, minor);
            *inode = static_cast<ino_t>(node);
            found = true;
        }
    }
    fclose(maps);
    return found;
}

class PcmFloatModule : public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api *api, JNIEnv *env) override {
        api_ = api;
        env_ = env;
        jclass audioTrack = env->FindClass("android/media/AudioTrack");
        if (audioTrack != nullptr) {
            nativeTrackField = env->GetFieldID(audioTrack, "mNativeTrackInJavaObj", "J");
            env->DeleteLocalRef(audioTrack);
        }
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            nativeTrackField = nullptr;
        }
    }

    void preAppSpecialize(zygisk::AppSpecializeArgs *args) override {
        // Native-rate PCM off in Fire TV AV at boot: unload from this app before anything is hooked.
        int moduleDir = api_->getModuleDir();
        bool active = moduleDir >= 0 && faccessat(moduleDir, "active", F_OK, 0) == 0;
        if (active) readConfig(moduleDir);
        if (moduleDir >= 0) close(moduleDir);
        if (!active || nativeTrackField == nullptr) {
            skip_ = true;
            api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        if (args->nice_name != nullptr) {
            const char *name = env_->GetStringUTFChars(args->nice_name, nullptr);
            if (name != nullptr) {
                snprintf(processName, sizeof(processName), "%s", name);
                env_->ReleaseStringUTFChars(args->nice_name, name);
            }
        }
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs *) override {
        if (skip_) return;
        if (pthread_key_create(&scratchKey, freeScratch) != 0) {
            LOGW("%s: no thread key for conversion buffers, not hooking", processName);
            return;
        }
        bool java = registerJavaHooks();
        bool sles = registerOpenSlHooks();
        if (!java && !sles) return;
        bool committed = api_->pltHookCommit();
        if (java && (!committed || origSet == nullptr || origWrite == nullptr))
            LOGW("%s: AudioTrack PLT hooks failed (set %p, write %p)", processName, origSet, origWrite);
        if (java && origDevicesForStream == nullptr)
            LOGW("%s: AudioSystem::getDevicesForStream not found, mono goes left and right", processName);
        if (sles && (!committed || origConstruct == nullptr || origClientSet == nullptr))
            LOGW("%s: OpenSL ES PLT hooks failed (constructor %p, set %p)", processName, origConstruct,
                 origClientSet);
    }

private:
    // Java's AudioTrack: JNI release and finalize, then set(), write() and getDevicesForStream through
    // libandroid_runtime's PLT.
    bool registerJavaHooks() {
        dev_t dev;
        ino_t inode;
        if (!findLibrary("/libandroid_runtime.so", &dev, &inode)) {
            LOGW("%s: libandroid_runtime.so not mapped, not hooking AudioTrack", processName);
            return false;
        }
        // Release and finalize first: without them a converted track could never be forgotten.
        JNINativeMethod methods[] = {
            {"native_release", "()V", reinterpret_cast<void *>(hookedRelease)},
            {"native_finalize", "()V", reinterpret_cast<void *>(hookedFinalize)},
        };
        api_->tbl->hookJniNativeMethods(env_, "android/media/AudioTrack", methods, 2);
        origRelease = reinterpret_cast<JniVoidFn>(methods[0].fnPtr);
        origFinalize = reinterpret_cast<JniVoidFn>(methods[1].fnPtr);
        if (origRelease == nullptr || origFinalize == nullptr) {
            LOGW("%s: AudioTrack JNI methods not found, not hooking AudioTrack", processName);
            return false;  // whichever was hooked passes through to the original
        }
        api_->pltHookRegister(dev, inode, kSetSymbol, reinterpret_cast<void *>(hookedSet),
                              reinterpret_cast<void **>(&origSet));
        api_->pltHookRegister(dev, inode, kWriteSymbol, reinterpret_cast<void *>(hookedWrite),
                              reinterpret_cast<void **>(&origWrite));
        // Only to learn where AudioSystem::getDevicesForStream is: the hook passes every call through.
        api_->pltHookRegister(dev, inode, kDevicesSymbol, reinterpret_cast<void *>(hookedDevicesForStream),
                              reinterpret_cast<void **>(&origDevicesForStream));
        return true;
    }

    // OpenSL ES: the constructor through libwilhelm's PLT, and the set() call it makes through libaudioclient's.
    bool registerOpenSlHooks() {
        dev_t slesDev, clientDev;
        ino_t slesInode, clientInode;
        if (!findLibrary("/libwilhelm.so", &slesDev, &slesInode) ||
            !findLibrary("/libaudioclient.so", &clientDev, &clientInode)) {
            LOGW("%s: libwilhelm.so or libaudioclient.so not mapped, not hooking OpenSL ES", processName);
            return false;
        }
        if (pthread_key_create(&slesKey, nullptr) != 0) {
            LOGW("%s: no thread key for OpenSL ES tracks, not hooking OpenSL ES", processName);
            return false;
        }
        api_->pltHookRegister(clientDev, clientInode, kSetSymbol, reinterpret_cast<void *>(hookedClientSet),
                              reinterpret_cast<void **>(&origClientSet));
        api_->pltHookRegister(slesDev, slesInode, kConstructSymbol, reinterpret_cast<void *>(hookedConstruct),
                              reinterpret_cast<void **>(&origConstruct));
        return true;
    }

    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    bool skip_ = false;
};

}  // namespace

REGISTER_ZYGISK_MODULE(PcmFloatModule)
