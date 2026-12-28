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
// A USB DAC takes no float. With direct USB output on in Fire TV AV, while music plays to a USB DAC, these tracks open
// as 32-bit instead, and so does an app's own 16-bit or float stereo at 44.1 to 192 kHz: a 16-bit sample is the top half
// of a 32-bit one, and a float sample is exact down to 32 bits. With it off they open as float there too, for
// Android's mixer.
// Only while the property is set: a track opened without it is left as it is. If the converted track can't be opened,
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
//
// Fire OS opens one hi-res output at a time, and a paused track keeps it: other apps' tracks then go through the
// mixer. With HIRES_HANDOFF=1 in config.sh (off by default), a paused app gives the output up when another app wants
// it. An app about to open a track for the hi-res output asks through a page of memory all apps share, which the
// module's Zygisk companion process hands out. An app whose Java or OpenSL ES hi-res tracks are all paused, or opened
// and never used, then has Android rebuild them (setOutputDevice() marks a track invalid, and the next call that needs
// it opens it again, as after an HDMI change) while the hook on Fire OS's hi-res check answers no, which puts them on
// the mixer. Playing such a track has it rebuilt on the hi-res output. A rebuilt track loses what it had buffered but
// not played. Without the companion process, or if a call this needs is missing, a paused track keeps the output and
// everything else works the same. With the setting off, none of this is hooked and the companion process isn't asked.

#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <jni.h>
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <sys/sysmacros.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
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
constexpr uint32_t kFormatPcm32 = 0x3;
constexpr uint32_t kFormatPcmFloat = 0x5;
constexpr uint32_t kChannelOutMono = 0x1, kChannelOutStereo = 0x3, kChannelOut5Point1 = 0x3f;
constexpr int kStreamMusic = 3;
constexpr uint32_t kDeviceOutHdmi = 0x400;
// Outputs Android's audio policy prefers over HDMI when they are connected: wired headset and headphones,
// Bluetooth A2DP, USB accessory, device and headset, hearing aid.
constexpr uint32_t kDeviceOutPersonal = 0x4 | 0x8 | 0x80 | 0x100 | 0x200 | 0x2000 | 0x4000 | 0x4000000 | 0x8000000;
constexpr uint32_t kDeviceOutUsbDac = 0x4000 | 0x4000000;  // USB device and headset (a DAC with a microphone input)
constexpr uint32_t kUsageMedia = 1;
constexpr uint32_t kContentUnknown = 0, kContentMusic = 2, kContentMovie = 3;
constexpr uint32_t kAttrFlagHwAvSync = 0x10, kAttrFlagLowLatency = 0x100;
constexpr int kTransferDefault = 0, kTransferCallback = 1, kTransferSync = 3;  // AudioTrack::transfer_type
constexpr int kEventMoreData = 0;                                             // AudioTrack::EVENT_MORE_DATA
constexpr ssize_t kWouldBlock = -11;  // what AudioTrack::write returns when a non-blocking write finds no room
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
using StartFn = int (*)(void *self);
using VoidFn = void (*)(void *self);
using CheckFn = bool (*)(void *self, int uid, int kind);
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
constexpr const char *kStartSymbol = "_ZN7android10AudioTrack5startEv";
constexpr const char *kStopSymbol = "_ZN7android10AudioTrack4stopEv";
constexpr const char *kFlushSymbol = "_ZN7android10AudioTrack5flushEv";
// android::AppPermissionsManager::checkAndAllowAudioTrackCreation(int, PermissionQueryKind): Fire OS's check whether a
// track may use the hi-res output, made by libaudioclient each time it opens or rebuilds one.
constexpr const char *kCheckSymbol =
    "_ZN7android21AppPermissionsManager31checkAndAllowAudioTrackCreationEiNS_19PermissionQueryKindE";
constexpr const char *kMonoCenterOn = "MONO_MOVIE_CENTER=1";
constexpr const char *kHandoffOn = "HIRES_HANDOFF=1";

SetFn origSet = nullptr;
WriteFn origWrite = nullptr;
DevicesForStreamFn origDevicesForStream = nullptr;
SetFn origClientSet = nullptr;  // set() as libaudioclient's own constructors call it
ConstructFn origConstruct = nullptr;
StartFn origStart = nullptr;  // AudioTrack::start, stop and flush, the same for Java's and libwilhelm's calls
VoidFn origStop = nullptr;
VoidFn origFlush = nullptr;
CheckFn origCheck = nullptr;
JniVoidFn origRelease = nullptr;
JniVoidFn origFinalize = nullptr;
jfieldID nativeTrackField = nullptr;
char processName[128] = "?";
bool monoCenter = false;  // MONO_MOVIE_CENTER, read when the app starts
bool handoff = false;     // HIRES_HANDOFF, the same
bool usbDirect = false;   // direct USB output, on in Fire TV AV at boot

// How a converted track's writes are turned into the float or, for a USB DAC, 32-bit track that was opened.
enum Kind : uint8_t {
    kNone = 0,
    kStereo16,         // 16-bit stereo -> float stereo
    kMono16Stereo,     // 16-bit mono -> float stereo, same sample left and right
    kMonoFloatStereo,  // float mono -> float stereo, same sample left and right
    kMono16Center,     // 16-bit mono -> float 5.1, center only
    kMonoFloatCenter,  // float mono -> float 5.1, center only
    kStereo16Usb,      // 16-bit stereo -> 32-bit stereo
    kMono16Usb,        // 16-bit mono -> 32-bit stereo, same sample left and right
    kMonoFloatUsb,     // float mono -> 32-bit stereo, same sample left and right
    kStereoFloatUsb,   // float stereo -> 32-bit stereo
};

size_t inFrameBytes(Kind kind) {
    switch (kind) {
        case kMono16Stereo:
        case kMono16Center:
        case kMono16Usb: return 2;
        case kStereoFloatUsb: return 8;
        default: return 4;
    }
}
int outChannels(Kind kind) { return kind == kMono16Center || kind == kMonoFloatCenter ? 6 : 2; }
uint32_t outFormat(Kind kind) { return kind >= kStereo16Usb ? kFormatPcm32 : kFormatPcmFloat; }
constexpr size_t kOutSampleBytes = 4;  // float and 32-bit

// The native AudioTracks this process opened converted, with their kind. A track is added by set() and removed by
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
// MONO_MOVIE_CENTER=1, and a paused app gives up the hi-res output only when it has the line HIRES_HANDOFF=1.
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
        if (isLine(line, lineLength, kHandoffOn)) handoff = true;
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

// True when music plays to a USB DAC that direct USB output serves.
bool musicOnUsbDac() {
    return usbDirect && origDevicesForStream != nullptr && (origDevicesForStream(kStreamMusic) & kDeviceOutUsbDac);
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
    bool stereo = channelMask == kChannelOutStereo && (format == kFormatPcm16 || format == kFormatPcmFloat) &&
                  hiResRate(sampleRate);
    // Float stereo and 16-bit above 48 kHz take the hi-res path to HDMI by themselves. A USB DAC's takes neither.
    bool byItself = stereo && (format == kFormatPcmFloat || sampleRate > 48000);
    if ((!mono && !stereo) || !hiResEnabled()) return kNone;
    if (musicOnUsbDac()) {
        if (mono) return format == kFormatPcm16 ? kMono16Usb : kMonoFloatUsb;
        return format == kFormatPcm16 ? kStereo16Usb : kStereoFloatUsb;
    }
    if (byItself) return kNone;
    if (stereo) return kStereo16;
    bool center = monoCenter && movie && musicOnHdmi();
    if (format == kFormatPcm16) return center ? kMono16Center : kMono16Stereo;
    return center ? kMonoFloatCenter : kMonoFloatStereo;
}

// ---- With HIRES_HANDOFF=1, a paused app gives up the hi-res output when another app wants it ----

// The page all apps share. Any app could write to it, so it carries only a request to give the output up: an app
// answers one only for tracks it has paused, and nothing waits on it without a time limit.
struct Shared {
    std::atomic<uint32_t> requests;   // counts requests for the output; watchers wait on it
    std::atomic<uint32_t> requester;  // the last request's process id
    std::atomic<uint32_t> answers;    // counts watchers done with a request; requesters wait on it
};
constexpr size_t kSharedSize = 4096;
constexpr int64_t kAnswerMs = 250;  // the longest an app waits for the others before it opens a track
constexpr int64_t kCloseMs = 150;   // the longest a watcher waits for the output it gave up to close
constexpr int64_t kDrainMs = 5000;  // a stopped track still plays what it has buffered: not given up before this
constexpr int64_t kOpenMs = 5000;   // a new track usually plays in a moment: not given up before this

Shared *shared = nullptr;
bool canGiveUp = false;  // the page, the hooks and the calls below are all there

// Exported functions of libaudioclient and libutils. AudioTrack's RefBase is at its start on Android 9.
struct TrackCalls {
    bool (*stopped)(const void *track);
    int (*getOutput)(const void *track);
    int (*getOutputDevice)(void *track);
    int (*setOutputDevice)(void *track, int device);
    int (*getPosition)(void *track, uint32_t *position);
    int (*getStreamOutput)(int stream);  // AudioSystem::getOutput: the mixer a stream's sound goes to now
    int (*getSamplingRate)(int output, uint32_t *sampleRate);
    void *(*createWeak)(const void *refBase, const void *id);  // returns a RefBase::weakref_type
    bool (*attemptIncStrong)(void *weak, const void *id);
    void (*decWeak)(void *weak, const void *id);
    void (*decStrong)(const void *refBase, const void *id);
} calls = {};

template <typename Fn>
bool findCall(void *library, const char *symbol, Fn *call) {
    *call = library != nullptr ? reinterpret_cast<Fn>(dlsym(library, symbol)) : nullptr;
    if (*call == nullptr) LOGW("%s: %s not found", processName, symbol);
    return *call != nullptr;
}

bool findTrackCalls() {
    void *client = dlopen("libaudioclient.so", RTLD_NOW | RTLD_NOLOAD);
    void *utils = dlopen("libutils.so", RTLD_NOW | RTLD_NOLOAD);
    return findCall(client, "_ZNK7android10AudioTrack7stoppedEv", &calls.stopped) &&
           findCall(client, "_ZNK7android10AudioTrack9getOutputEv", &calls.getOutput) &&
           findCall(client, "_ZN7android10AudioTrack15getOutputDeviceEv", &calls.getOutputDevice) &&
           findCall(client, "_ZN7android10AudioTrack15setOutputDeviceEi", &calls.setOutputDevice) &&
           findCall(client, "_ZN7android10AudioTrack11getPositionEPj", &calls.getPosition) &&
           findCall(client, "_ZN7android11AudioSystem9getOutputE19audio_stream_type_t", &calls.getStreamOutput) &&
           findCall(client, "_ZN7android11AudioSystem15getSamplingRateEiPj", &calls.getSamplingRate) &&
           findCall(utils, "_ZNK7android7RefBase10createWeakEPKv", &calls.createWeak) &&
           findCall(utils, "_ZN7android7RefBase12weakref_type16attemptIncStrongEPKv", &calls.attemptIncStrong) &&
           findCall(utils, "_ZN7android7RefBase12weakref_type7decWeakEPKv", &calls.decWeak) &&
           findCall(utils, "_ZNK7android7RefBase9decStrongEPKv", &calls.decStrong);
}

int64_t nowMs() {
    timespec t = {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<int64_t>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

// Waits while *word is `value`, at most ms milliseconds (-1: no limit). The page is shared, so these aren't private.
void futexWait(std::atomic<uint32_t> *word, uint32_t value, int64_t ms) {
    timespec limit = {};
    if (ms > 0) limit = {static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000) * 1000000};
    syscall(SYS_futex, reinterpret_cast<uint32_t *>(word), FUTEX_WAIT, value, ms < 0 ? nullptr : &limit, nullptr, 0);
}
int futexWakeAll(std::atomic<uint32_t> *word) {
    return static_cast<int>(
        syscall(SYS_futex, reinterpret_cast<uint32_t *>(word), FUTEX_WAKE, INT_MAX, nullptr, nullptr, 0));
}

// The companion's side, as root in the module's own process: sends each app the same page.
void shareWithApp(int client) {
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static int page = -1;
    pthread_mutex_lock(&lock);
    if (page < 0) {
        int fd = static_cast<int>(syscall(SYS_memfd_create, "firetvav-pcm", 1U /* MFD_CLOEXEC */));
        if (fd >= 0 && ftruncate(fd, kSharedSize) != 0) {
            close(fd);
            fd = -1;
        }
        page = fd;
    }
    int fd = page;
    pthread_mutex_unlock(&lock);
    if (fd < 0) return;  // the app sees the socket close
    char byte = 0;
    iovec data = {&byte, 1};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr message = {};
    message.msg_iov = &data;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(header), &fd, sizeof(fd));
    sendmsg(client, &message, MSG_NOSIGNAL);
}

// The app's side, before it loses root: maps the page, or returns null.
Shared *receiveShared(int companion) {
    timeval limit = {1, 0};
    setsockopt(companion, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
    char byte;
    iovec data = {&byte, 1};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
    msghdr message = {};
    message.msg_iov = &data;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    if (recvmsg(companion, &message, MSG_CMSG_CLOEXEC) <= 0) return nullptr;
    cmsghdr *header = CMSG_FIRSTHDR(&message);
    if (header == nullptr || header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
        header->cmsg_len != CMSG_LEN(sizeof(int)))
        return nullptr;
    int fd;
    memcpy(&fd, CMSG_DATA(header), sizeof(fd));
    void *page = mmap(nullptr, kSharedSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return page != MAP_FAILED ? static_cast<Shared *>(page) : nullptr;
}

// Whether Fire OS plays a PCM track in this layout on the hi-res output: float, 24- or 32-bit stereo, stereo above
// 48 kHz, and 5.1 or 7.1.
bool hiResLayout(uint32_t sampleRate, uint32_t format, uint32_t channelMask) {
    if (format < kFormatPcm16 || format > 0x6) return false;  // PCM: 16, 8 and 32-bit, 8.24, float, 24-bit packed
    int channels = __builtin_popcount(channelMask);
    if (channels == 2) return sampleRate > 48000 || format >= 0x3;
    return channels == 6 || channels == 8;
}

// This app's stereo hi-res tracks from Java and libwilhelm. 5.1 and 7.1 aren't kept: Fire OS plays them on the hi-res
// output whatever its check answers, so they can't be moved off it.
enum Call : uint8_t {
    kNeverStarted,
    kStarting,  // inside start()
    kStarted,   // playing, or paused when AudioTrack::stopped() says so
    kStopped,   // stopped, or flushed while paused
};
struct Holder {
    void *track;  // null: a free slot
    void *weak;   // a weak reference, so that a track the app has released is never touched
    uint32_t sampleRate;
    Call lastCall;
    bool gaveUp;        // moved to the mixer
    bool empty;         // has taken no audio since it was opened, stopped or flushed, and not started since
    bool triedBack;     // tried to go back since it became empty or gave the output up
    int writing;        // writes in progress that began in this round while it was empty
    uint64_t round;     // a new one each time it is opened or started: a write from an earlier round doesn't count
    int64_t stoppedAt;  // when it was opened, stopped or flushed
};
constexpr int kHolders = 64;
Holder holders[kHolders] = {};
pthread_mutex_t holderLock = PTHREAD_MUTEX_INITIALIZER;
std::atomic<int> givenUp{0};      // holders with gaveUp set, and with empty set: write() looks for its track only when
std::atomic<int> emptyTracks{0};  // there are any
uint64_t rounds = 0;
bool watching = false;
std::atomic<bool> denying{false};  // Fire OS's hi-res check answers no while this app moves its tracks to the mixer
const char kRefId = 0;             // the id of this library's references

// These take the lock as held.
Holder *holderOf(void *track) {
    for (auto &holder : holders)
        if (holder.track == track) return &holder;
    return nullptr;
}
void setGaveUp(Holder *holder, bool gaveUp) {
    if (holder->gaveUp != gaveUp) givenUp.fetch_add(gaveUp ? 1 : -1, std::memory_order_acq_rel);
    holder->gaveUp = gaveUp;
}
void setEmpty(Holder *holder, bool empty) {
    if (holder->empty != empty) emptyTracks.fetch_add(empty ? 1 : -1, std::memory_order_acq_rel);
    holder->empty = empty;
}
// Whether the track holds audio the app wrote to play from its next start(), or is being written to. Only start() or a
// flush ends that: a rebuild before then would lose the audio, and the app wouldn't know.
bool hasWaitingAudio(const Holder *holder) {
    return (holder->lastCall == kNeverStarted || holder->lastCall == kStopped) &&
           (!holder->empty || holder->writing > 0);
}
void noteStart(Holder *holder, Call call) {
    holder->lastCall = call;
    setEmpty(holder, false);
    holder->writing = 0;
    holder->round = ++rounds;
}
void clearHolder(Holder *holder) {
    setGaveUp(holder, false);
    setEmpty(holder, false);
    calls.decWeak(holder->weak, &kRefId);
    *holder = {};
}

void dropHolder(void *track) {
    if (!canGiveUp || track == nullptr) return;
    pthread_mutex_lock(&holderLock);
    if (Holder *holder = holderOf(track)) clearHolder(holder);
    pthread_mutex_unlock(&holderLock);
}

bool hookedCheck(void *self, int uid, int kind) {
    bool allowed = origCheck(self, uid, kind);
    return allowed && !denying.load(std::memory_order_acquire);
}

// Has Android open the track again. Both setOutputDevice() calls are needed: one marks the track invalid only when the
// device changes. -1 and -2 are no device's id, and Android ignores an id it doesn't know.
void rebuild(void *track) {
    int device = calls.getOutputDevice(track);
    calls.setOutputDevice(track, device == -1 ? -2 : -1);
    calls.setOutputDevice(track, device);
    uint32_t position;
    calls.getPosition(track, &position);
}

// Whether the track plays through the hi-res output: one at the track's own rate that isn't the mixer. The mixer runs
// at 48 kHz, so for a 48 kHz track the rate alone doesn't tell. Android is asked for the mixer each time: it opens
// another one after an HDMI change. False if it can't tell.
bool onHiRes(void *track, uint32_t sampleRate) {
    int output = calls.getOutput(track);
    uint32_t outputRate = 0;
    if (calls.getSamplingRate(output, &outputRate) != 0 || outputRate != sampleRate) return false;
    int mixer = calls.getStreamOutput(kStreamMusic);
    return mixer != 0 && output != mixer;
}

// Moves this app's tracks to the mixer if none of them is playing, and waits for their outputs to close.
void giveUpHiRes() {
    void *kept[kHolders] = {};  // the tracks, each with a strong reference while it is used
    int outputs[kHolders];
    int count = 0;
    bool playing = false;
    int64_t start = nowMs();
    pthread_mutex_lock(&holderLock);
    for (int i = 0; i < kHolders; i++) {
        Holder *holder = &holders[i];
        if (holder->track == nullptr) continue;
        if (holder->lastCall == kStarting) {  // start() may have it locked, waiting for other apps
            playing = true;
            continue;
        }
        // A new track is perhaps still in its constructor, without a reference.
        if (holder->lastCall == kNeverStarted && start - holder->stoppedAt < kOpenMs) continue;
        if (!calls.attemptIncStrong(holder->weak, &kRefId)) {
            clearHolder(holder);
            continue;
        }
        kept[i] = holder->track;
        if (!calls.stopped(holder->track) || (holder->lastCall == kStopped && start - holder->stoppedAt < kDrainMs))
            playing = true;
    }
    for (int i = 0; i < kHolders && !playing; i++) {
        Holder *holder = &holders[i];
        if (kept[i] == nullptr || holder->gaveUp || hasWaitingAudio(holder)) continue;
        // Only a track that has the hi-res output. One for a device the app chose could be on that device's mixer.
        if (calls.getOutputDevice(holder->track) != 0 || !onHiRes(holder->track, holder->sampleRate)) continue;
        int output = calls.getOutput(holder->track);
        denying.store(true, std::memory_order_release);
        rebuild(holder->track);
        denying.store(false, std::memory_order_release);
        if (calls.getOutput(holder->track) == output) {
            LOGW("%s: a paused %u Hz track stayed on its output", processName, holder->sampleRate);
            continue;
        }
        setGaveUp(holder, true);
        holder->triedBack = false;
        outputs[count++] = output;
        LOGI("%s: %s %u Hz track gave up the hi-res output for another app", processName,
             holder->lastCall == kNeverStarted ? "unplayed" : "paused", holder->sampleRate);
    }
    pthread_mutex_unlock(&holderLock);
    for (void *track : kept)  // the last reference deletes the track: not under the lock
        if (track != nullptr) calls.decStrong(track, &kRefId);
    // An output closes once Android has dropped the old track. From then on it has no rate.
    for (int i = 0; i < count; i++) {
        uint32_t rate;
        while (calls.getSamplingRate(outputs[i], &rate) == 0 && nowMs() - start < kCloseMs) usleep(5000);
    }
}

// The thread that answers other apps' requests, started with the app's first hi-res track.
void *watchRequests(void *) {
    uint32_t seen = shared->requests.load(std::memory_order_acquire);
    for (;;) {
        futexWait(&shared->requests, seen, -1);
        uint32_t requests = shared->requests.load(std::memory_order_acquire);
        if (requests == seen) continue;
        seen = requests;
        if (shared->requester.load(std::memory_order_acquire) != static_cast<uint32_t>(getpid())) giveUpHiRes();
        shared->answers.fetch_add(1, std::memory_order_acq_rel);
        futexWakeAll(&shared->answers);
    }
    return nullptr;
}

// Asks other apps for the hi-res output, and waits until each app that watches has answered.
void askForHiRes() {
    if (!canGiveUp) return;
    uint32_t before = shared->answers.load(std::memory_order_acquire);
    shared->requester.store(static_cast<uint32_t>(getpid()), std::memory_order_release);
    shared->requests.fetch_add(1, std::memory_order_acq_rel);
    int watchers = futexWakeAll(&shared->requests);
    int64_t end = nowMs() + kAnswerMs;
    for (;;) {
        uint32_t answers = shared->answers.load(std::memory_order_acquire);
        int64_t left = end - nowMs();
        if (static_cast<int>(answers - before) >= watchers || left <= 0) return;
        futexWait(&shared->answers, answers, left);
    }
}

void addHolder(void *track, uint32_t sampleRate, uint32_t channelMask) {
    if (!canGiveUp || channelMask != kChannelOutStereo) return;
    pthread_mutex_lock(&holderLock);
    Holder *slot = holderOf(track);
    if (slot != nullptr) clearHolder(slot);
    slot = holderOf(nullptr);
    if (slot != nullptr) {
        *slot = {track, calls.createWeak(track, &kRefId), sampleRate, kNeverStarted, false, false, false, 0, ++rounds,
                 nowMs()};
        setEmpty(slot, true);
        pthread_t thread;
        if (!watching && pthread_create(&thread, nullptr, watchRequests, nullptr) == 0) {
            pthread_setname_np(thread, "FireTVAV-pcm");
            pthread_detach(thread);
            watching = true;
        }
    }
    pthread_mutex_unlock(&holderLock);
}

// Opens a track that gave up the hi-res output on it again. If another app is playing there it stays on the mixer, and
// tries again the next time it is played.
void takeBackHiRes(void *track, uint32_t sampleRate) {
    askForHiRes();
    rebuild(track);
    bool back = onHiRes(track, sampleRate);
    pthread_mutex_lock(&holderLock);
    if (Holder *holder = holderOf(track)) setGaveUp(holder, !back);
    pthread_mutex_unlock(&holderLock);
    LOGI("%s: %u Hz track played again, %s", processName, sampleRate,
         back ? "back on the hi-res output" : "still on the mixer");
}

bool canTakeBack() { return hiResEnabled() && (musicOnHdmi() || musicOnUsbDac()); }

int hookedStart(void *self) {
    uint32_t takeBack = 0;
    bool held = false;
    if (canGiveUp) {
        pthread_mutex_lock(&holderLock);
        if (Holder *holder = holderOf(self)) {
            held = true;
            if (holder->gaveUp && !hasWaitingAudio(holder)) takeBack = holder->sampleRate;
            noteStart(holder, kStarting);
        }
        pthread_mutex_unlock(&holderLock);
    }
    if (takeBack != 0 && canTakeBack()) takeBackHiRes(self, takeBack);
    int status = origStart(self);
    if (held) {
        pthread_mutex_lock(&holderLock);
        if (Holder *holder = holderOf(self)) noteStart(holder, kStarted);  // whatever was called meanwhile
        pthread_mutex_unlock(&holderLock);
    }
    return status;
}

// Notes a stop, or with ifStopped a flush: that does nothing to a playing track.
void noteStopped(void *track, bool ifStopped) {
    if (!canGiveUp) return;
    pthread_mutex_lock(&holderLock);
    Holder *holder = holderOf(track);
    if (holder != nullptr && (!ifStopped || calls.stopped(track))) {
        // A flush empties the buffer, and a stop lets it play out. A stop does nothing to a track that isn't started.
        if (ifStopped || !hasWaitingAudio(holder)) {
            setEmpty(holder, true);
            holder->triedBack = false;
        }
        if (holder->lastCall != kNeverStarted) holder->lastCall = kStopped;
        holder->stoppedAt = nowMs();
    }
    pthread_mutex_unlock(&holderLock);
}
void hookedStop(void *self) {
    noteStopped(self, false);  // first, so that it isn't taken for paused while it plays out
    origStop(self);
}
void hookedFlush(void *self) {
    origFlush(self);
    noteStopped(self, true);
}

// Before a write to a track that may have given up the hi-res output, or that is empty; returns false when the write is
// to report a full buffer instead. What is written while the track is on the mixer is lost when it goes back, so a
// paused track takes no non-blocking writes, as when its buffer is full (a player keeps that full while paused). With a
// new track, and after a stop or a flush, an app writes first and plays then, so the track tries to go back before the
// first such write. Whether or not that works, it then stays where it is until it has played or is flushed (see
// hasWaitingAudio), unless it took nothing. For a write to an empty track, *round is what afterWrite() needs.
bool beforeWrite(void *track, bool blocking, uint64_t *round) {
    uint32_t takeBack = 0;
    bool full = false;
    pthread_mutex_lock(&holderLock);
    Holder *holder = holderOf(track);
    if (holder != nullptr && holder->empty) {
        if (holder->gaveUp && !holder->triedBack) {
            takeBack = holder->sampleRate;
            holder->triedBack = true;
        }
        holder->writing++;
        *round = holder->round;
    } else if (holder != nullptr && holder->gaveUp && holder->lastCall == kStarted) {
        full = !blocking && calls.stopped(track);
    }
    pthread_mutex_unlock(&holderLock);
    if (takeBack != 0 && canTakeBack()) takeBackHiRes(track, takeBack);
    return !full;
}

// After a write to a track that was empty. If the track took none of it, it is as empty as before.
void afterWrite(void *track, uint64_t round, bool accepted) {
    pthread_mutex_lock(&holderLock);
    Holder *holder = holderOf(track);
    if (holder != nullptr && holder->round == round) {
        holder->writing--;
        if (accepted) setEmpty(holder, false);
    }
    pthread_mutex_unlock(&holderLock);
}

Kind qualifies(uint32_t sampleRate, uint32_t format, uint32_t channelMask, uint32_t flags,
               void *const *sharedBuffer, int transferType, const audio_attributes_t *attributes) {
    if (flags != 0 || transferType != kTransferSync) return kNone;
    if (sharedBuffer != nullptr && *sharedBuffer != nullptr) return kNone;
    if (!mediaAttributes(attributes)) return kNone;
    // Never open a converted track unless its writes will be converted.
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
        case kStereo16Usb: return "16-bit stereo media track opened as 32-bit";
        case kMono16Usb: return "16-bit mono media track opened as 32-bit stereo (left and right)";
        case kMonoFloatUsb: return "float mono media track opened as 32-bit stereo (left and right)";
        case kStereoFloatUsb: return "float stereo media track opened as 32-bit";
        default: return "?";
    }
}

int hookedSet(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
              size_t frameCount, uint32_t flags, void *cbf, void *user, int32_t notificationFrames,
              void *const *sharedBuffer, bool threadCanCallJava, int sessionId, int transferType,
              const void *offloadInfo, uint32_t uid, int pid, const audio_attributes_t *attributes,
              bool doNotReconnect, float maxRequiredSpeed, int selectedDeviceId) {
    forget(self);
    dropHolder(self);
    std::atomic<void *> *slot = nullptr;
    Kind kind = qualifies(sampleRate, format, channelMask, flags, sharedBuffer, transferType, attributes);
    if (kind != kNone) {
        slot = reserveSlot(self, kind);
        if (slot == nullptr) LOGW("%s: too many open tracks, leaving a track as it is", processName);
    }
    uint32_t mask = slot == nullptr ? channelMask : outChannels(kind) == 6 ? kChannelOut5Point1 : kChannelOutStereo;
    bool hiRes = hiResLayout(sampleRate, slot == nullptr ? format : outFormat(kind), mask) &&
                 (flags & ~kPerformanceFlags) == 0 && mediaAttributes(attributes) && hiResEnabled();
    bool canRebuild = transferType == kTransferSync && !doNotReconnect;
    if (hiRes) askForHiRes();
    if (slot != nullptr) {
        // frameCount and notificationFrames count frames, which stay the same.
        int status = origSet(self, streamType, sampleRate, outFormat(kind), mask, frameCount, flags, cbf, user,
                             notificationFrames, sharedBuffer, threadCanCallJava, sessionId, transferType, offloadInfo,
                             uid, pid, attributes, doNotReconnect, maxRequiredSpeed, selectedDeviceId);
        if (status == 0) {
            LOGI("%s: %u Hz %s for the hi-res path", processName, sampleRate, describe(kind));
            if (hiRes && canRebuild) addHolder(self, sampleRate, mask);
            return status;
        }
        slot->store(nullptr, std::memory_order_release);
        LOGW("%s: opening a %u Hz converted track failed (%d), opening it as the app asked", processName, sampleRate,
             status);
        // set() keeps no track when it fails (AudioTrack's mAudioTrack stays null), so it can run again.
        hiRes = false;
    }
    int status = origSet(self, streamType, sampleRate, format, channelMask, frameCount, flags, cbf, user,
                         notificationFrames, sharedBuffer, threadCanCallJava, sessionId, transferType, offloadInfo,
                         uid, pid, attributes, doNotReconnect, maxRequiredSpeed, selectedDeviceId);
    if (status == 0 && hiRes && canRebuild) addHolder(self, sampleRate, mask);
    return status;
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

// Exact for every sample of up to 24 bits and for every float of 2^-8 and above; smaller ones lose what is below the
// last of the 32 bits. A sample past full scale is cut to it, as Android's mixer does.
int32_t to32Bit(float sample) {
    if (sample >= 1.0f) return INT32_MAX;
    if (sample <= -1.0f) return INT32_MIN;
    return sample == sample ? static_cast<int32_t>(sample * 2147483648.0f) : 0;  // not a number: silence
}
int32_t to32Bit(int16_t sample) { return sample * 65536; }

void convert(Kind kind, const void *buffer, size_t frames, void *converted) {
    const auto *in16 = static_cast<const int16_t *>(buffer);
    const auto *inFloat = static_cast<const float *>(buffer);
    auto *out = static_cast<float *>(converted);
    auto *out32 = static_cast<int32_t *>(converted);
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
        case kStereo16Usb:
            for (size_t i = 0; i < 2 * frames; i++) out32[i] = to32Bit(in16[i]);
            break;
        case kMono16Usb:
            for (size_t f = 0; f < frames; f++) out32[2 * f] = out32[2 * f + 1] = to32Bit(in16[f]);
            break;
        case kMonoFloatUsb:
            for (size_t f = 0; f < frames; f++) out32[2 * f] = out32[2 * f + 1] = to32Bit(inFloat[f]);
            break;
        case kStereoFloatUsb:
            for (size_t i = 0; i < 2 * frames; i++) out32[i] = to32Bit(inFloat[i]);
            break;
        default:
            break;
    }
}

// Returns the app's bytes written, as AudioTrack::write does: whole frames only, fewer than asked when a non-blocking
// write fills the buffer or the track stops, and an error only when nothing was written.
ssize_t convertAndWrite(void *self, const void *buffer, size_t userSize, bool blocking) {
    Kind kind = buffer == nullptr || static_cast<ssize_t>(userSize) <= 0 ? kNone : kindOf(self);
    if (kind == kNone) return origWrite(self, buffer, userSize, blocking);
    size_t inFrame = inFrameBytes(kind);
    size_t outFrame = outChannels(kind) * kOutSampleBytes;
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

ssize_t hookedWrite(void *self, const void *buffer, size_t userSize, bool blocking) {
    uint64_t round = 0;
    if (buffer != nullptr && static_cast<ssize_t>(userSize) > 0 &&
        givenUp.load(std::memory_order_acquire) + emptyTracks.load(std::memory_order_acquire) > 0 &&
        !beforeWrite(self, blocking, &round))
        return kWouldBlock;
    ssize_t written = convertAndWrite(self, buffer, userSize, blocking);
    if (round != 0) afterWrite(self, round, written > 0);
    return written;
}

// OpenSL ES. libwilhelm's callback, which the converting callbacks call: libwilhelm has one for all its players.
std::atomic<CallbackFn> slesCallback{nullptr};
// Each thread's note for the set() call that libwilhelm's constructor call is making, a Kind * with the track's
// conversion or kNone: hookedConstruct leaves it and hookedClientSet takes it.
pthread_key_t slesKey;

// A buffer queue player's track to convert: media, by its attributes or, without them, the music stream (set() then
// gives it usage media and content music); libwilhelm's callback; and no output flags but those of an OpenSL ES
// performance mode.
Kind slesQualifies(int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask, uint32_t flags,
                   CallbackFn cbf, int transferType, const audio_attributes_t *attributes) {
    if (cbf == nullptr || (transferType != kTransferDefault && transferType != kTransferCallback)) return kNone;
    if ((flags & ~kPerformanceFlags) != 0) return kNone;
    if (attributes != nullptr ? !mediaAttributes(attributes) : streamType != kStreamMusic) return kNone;
    // Never open a converted track unless its callback will be converted.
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

// Fills a converted track's buffer: libwilhelm's callback fills a buffer in the player's format, at most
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
    const size_t inFrame = inFrameBytes(kind), outFrame = outChannels(kind) * kOutSampleBytes;
    size_t frames = buffer->size / outFrame;
    if (frames > kChunkFrames) frames = kChunkFrames;
    void *in = scratchFor((frames > 0 ? frames : 1) * (inFrame + 3) / 4);  // counted in samples of 4 bytes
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
    convert(kind, in, done, buffer->raw);
    buffer->size = done * outFrame + app.size % inFrame;
}

CallbackFn callbackFor(Kind kind) {
    switch (kind) {
        case kStereo16: return convertingCallback<kStereo16>;
        case kMono16Stereo: return convertingCallback<kMono16Stereo>;
        case kMonoFloatStereo: return convertingCallback<kMonoFloatStereo>;
        case kMono16Center: return convertingCallback<kMono16Center>;
        case kMonoFloatCenter: return convertingCallback<kMonoFloatCenter>;
        case kStereo16Usb: return convertingCallback<kStereo16Usb>;
        case kMono16Usb: return convertingCallback<kMono16Usb>;
        case kMonoFloatUsb: return convertingCallback<kMonoFloatUsb>;
        case kStereoFloatUsb: return convertingCallback<kStereoFloatUsb>;
        default: return nullptr;
    }
}

void *hookedConstruct(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                      size_t frameCount, uint32_t flags, CallbackFn cbf, void *user, int32_t notificationFrames,
                      int sessionId, int transferType, const void *offloadInfo, uint32_t uid, int pid,
                      const audio_attributes_t *attributes, bool doNotReconnect, float maxRequiredSpeed,
                      int selectedDeviceId) {
    Kind kind = slesQualifies(streamType, sampleRate, format, channelMask, flags, cbf, transferType, attributes);
    bool noted = pthread_setspecific(slesKey, &kind) == 0;
    void *track = origConstruct(self, streamType, sampleRate, format, channelMask, frameCount, flags, cbf, user,
                                notificationFrames, sessionId, transferType, offloadInfo, uid, pid, attributes,
                                doNotReconnect, maxRequiredSpeed, selectedDeviceId);
    if (noted) pthread_setspecific(slesKey, nullptr);  // in case the constructor didn't call set() through the hook
    return track;
}

// set() as libaudioclient's constructors call it: opens the track libwilhelm's constructor call is making converted.
// Every other track opens as it was asked for.
int hookedClientSet(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
                    size_t frameCount, uint32_t flags, void *cbf, void *user, int32_t notificationFrames,
                    void *const *sharedBuffer, bool threadCanCallJava, int sessionId, int transferType,
                    const void *offloadInfo, uint32_t uid, int pid, const audio_attributes_t *attributes,
                    bool doNotReconnect, float maxRequiredSpeed, int selectedDeviceId) {
    dropHolder(self);
    auto *note = static_cast<Kind *>(pthread_getspecific(slesKey));
    if (note != nullptr) pthread_setspecific(slesKey, nullptr);
    Kind kind = note != nullptr ? *note : kNone;
    uint32_t mask = kind == kNone ? channelMask : outChannels(kind) == 6 ? kChannelOut5Point1 : kChannelOutStereo;
    bool media = attributes != nullptr ? mediaAttributes(attributes) : streamType == kStreamMusic;
    bool hiRes = hiResLayout(sampleRate, kind == kNone ? format : outFormat(kind), mask) &&
                 (flags & ~kPerformanceFlags) == 0 && media && hiResEnabled();
    // Only libwilhelm's tracks: other libraries' start() calls aren't hooked, so theirs couldn't go back.
    bool canRebuild = note != nullptr && cbf != nullptr && !doNotReconnect;
    if (hiRes) askForHiRes();
    if (kind != kNone) {
        // Opened as libwilhelm opens a player in performance mode none: output flags 0, and notificationFrames 0 in
        // place of a negative count (sub-buffers per buffer, which set() takes only for a fast track). frameCount and
        // a positive notificationFrames count frames, which stay the same.
        int32_t notification = notificationFrames < 0 ? 0 : notificationFrames;
        int status = origClientSet(self, streamType, sampleRate, outFormat(kind), mask, frameCount, 0,
                                   reinterpret_cast<void *>(callbackFor(kind)), user, notification, sharedBuffer,
                                   threadCanCallJava, sessionId, transferType, offloadInfo, uid, pid, attributes,
                                   doNotReconnect, maxRequiredSpeed, selectedDeviceId);
        if (status == 0) {
            LOGI("%s: OpenSL ES %u Hz %s for the hi-res path (asked for output flags 0x%x)", processName, sampleRate,
                 describe(kind), flags);
            if (hiRes && canRebuild) addHolder(self, sampleRate, mask);
            return status;
        }
        LOGW("%s: opening an OpenSL ES %u Hz converted track failed (%d), opening it as the app asked", processName,
             sampleRate, status);
        hiRes = false;
    }
    int status = origClientSet(self, streamType, sampleRate, format, channelMask, frameCount, flags, cbf, user,
                               notificationFrames, sharedBuffer, threadCanCallJava, sessionId, transferType,
                               offloadInfo, uid, pid, attributes, doNotReconnect, maxRequiredSpeed, selectedDeviceId);
    if (status == 0 && hiRes && canRebuild) addHolder(self, sampleRate, mask);
    return status;
}

uint32_t hookedDevicesForStream(int stream) { return origDevicesForStream ? origDevicesForStream(stream) : 0; }

void *nativeTrack(JNIEnv *env, jobject thiz) {
    if (nativeTrackField == nullptr) return nullptr;
    return reinterpret_cast<void *>(static_cast<intptr_t>(env->GetLongField(thiz, nativeTrackField)));
}

void forgetJavaTrack(void *track) {
    forget(track);
    dropHolder(track);
}

void hookedRelease(JNIEnv *env, jobject thiz) {
    forgetJavaTrack(nativeTrack(env, thiz));
    origRelease(env, thiz);
}

void hookedFinalize(JNIEnv *env, jobject thiz) {
    forgetJavaTrack(nativeTrack(env, thiz));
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
        usbDirect = active && faccessat(moduleDir, "usb-direct", F_OK, 0) == 0;
        if (moduleDir >= 0) close(moduleDir);
        if (!active || nativeTrackField == nullptr) {
            skip_ = true;
            api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            return;
        }
        int companion = handoff ? api_->connectCompanion() : -1;
        if (companion >= 0) {
            shared = receiveShared(companion);
            close(companion);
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
        canGiveUp = shared != nullptr && origStart != nullptr && origStop != nullptr && origFlush != nullptr &&
                    origCheck != nullptr && origDevicesForStream != nullptr && findTrackCalls();
        if (handoff && !canGiveUp)
            LOGW("%s: a paused track will keep the hi-res output (page %d, start %p, stop %p, flush %p, check %p)",
                 processName, shared != nullptr, origStart, origStop, origFlush, origCheck);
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
        registerPlayHooks(dev, inode);
        return true;
    }

    // start(), stop() and flush() through the PLT of a library whose tracks can give up the hi-res output.
    void registerPlayHooks(dev_t dev, ino_t inode) {
        if (shared == nullptr) return;
        api_->pltHookRegister(dev, inode, kStartSymbol, reinterpret_cast<void *>(hookedStart),
                              reinterpret_cast<void **>(&origStart));
        api_->pltHookRegister(dev, inode, kStopSymbol, reinterpret_cast<void *>(hookedStop),
                              reinterpret_cast<void **>(&origStop));
        api_->pltHookRegister(dev, inode, kFlushSymbol, reinterpret_cast<void *>(hookedFlush),
                              reinterpret_cast<void **>(&origFlush));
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
        if (shared != nullptr)
            api_->pltHookRegister(clientDev, clientInode, kCheckSymbol, reinterpret_cast<void *>(hookedCheck),
                                  reinterpret_cast<void **>(&origCheck));
        registerPlayHooks(slesDev, slesInode);
        return true;
    }

    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    bool skip_ = false;
};

}  // namespace

REGISTER_ZYGISK_MODULE(PcmFloatModule)
REGISTER_ZYGISK_COMPANION(shareWithApp)
