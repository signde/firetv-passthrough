// Bit-exact PCM on Fire TV Cube 3 (Zygisk module library, Fire OS 7 / Android 9, 32-bit ARM).
//
// Fire OS has a hi-res PCM path: with highresaudio.enable set, an app's float, 32-bit or above-48 kHz track goes to
// a direct output and Amazon's hires renderer, which writes it to HDMI at its own rate, unchanged. Multichannel PCM
// of any format already takes that renderer. 16-bit stereo at 44.1 or 48 kHz never does: it goes through Android's
// mixer, which resamples 44.1 kHz to 48 kHz.
//
// In each app process this hooks the two calls Java's AudioTrack makes into libaudioclient, through
// libandroid_runtime's PLT: set() opens a qualifying 16-bit stereo media track as float instead, and write()
// converts each buffer (sample / 32768, exact). Java's AudioTrack still sees a 16-bit track. JNI release and
// finalize forget the track. Every other track passes through untouched. It only runs when ENABLE_BITEXACT_PCM=1
// in the module's config.sh; otherwise the library unloads itself from the app before anything is hooked.

#include <android/log.h>
#include <fcntl.h>
#include <jni.h>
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
constexpr uint32_t kChannelOutStereo = 0x3;
constexpr uint32_t kUsageMedia = 1;
constexpr uint32_t kContentUnknown = 0, kContentMusic = 2, kContentMovie = 3;
constexpr uint32_t kAttrFlagHwAvSync = 0x10, kAttrFlagLowLatency = 0x100;
constexpr int kTransferSync = 3;  // AudioTrack::TRANSFER_SYNC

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
using JniVoidFn = void (*)(JNIEnv *, jobject);

constexpr const char *kSetSymbol =
    "_ZN7android10AudioTrack3setE19audio_stream_type_tj14audio_format_tjj20audio_output_flags_tPFviPvS4_ES4_"
    "iRKNS_2spINS_7IMemoryEEEb15audio_session_tNS0_13transfer_typeEPK20audio_offload_info_tjiPK18audio_"
    "attributes_tbfi";
constexpr const char *kWriteSymbol = "_ZN7android10AudioTrack5writeEPKvjb";
constexpr const char *kConfigKey = "ENABLE_BITEXACT_PCM=1";

SetFn origSet = nullptr;
WriteFn origWrite = nullptr;
JniVoidFn origRelease = nullptr;
JniVoidFn origFinalize = nullptr;
jfieldID nativeTrackField = nullptr;
char processName[128] = "?";

// The native AudioTracks this process opened as float. A track is added by set() and removed by JNI release or
// finalize; set() also clears a reused address. When the table is full, new tracks are left as they are.
constexpr int kSlots = 256;
std::atomic<void *> converted[kSlots];

bool isConverted(void *track) {
    for (auto &slot : converted)
        if (slot.load(std::memory_order_acquire) == track) return true;
    return false;
}

void forget(void *track) {
    if (track == nullptr) return;
    for (auto &slot : converted) {
        void *expected = track;
        slot.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    }
}

std::atomic<void *> *reserveSlot(void *track) {
    for (auto &slot : converted) {
        void *expected = nullptr;
        if (slot.compare_exchange_strong(expected, track, std::memory_order_acq_rel)) return &slot;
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

// True when config.sh in the module folder has the line ENABLE_BITEXACT_PCM=1.
bool configEnabled(int moduleDir) {
    if (moduleDir < 0) return false;
    int fd = openat(moduleDir, "config.sh", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char text[8192];
    ssize_t length = read(fd, text, sizeof(text) - 1);
    close(fd);
    if (length <= 0) return false;
    text[length] = '\0';
    size_t keyLength = strlen(kConfigKey);
    for (const char *line = text; *line != '\0';) {
        const char *end = strchr(line, '\n');
        size_t lineLength = end ? static_cast<size_t>(end - line) : strlen(line);
        if (lineLength == keyLength && !strncmp(line, kConfigKey, keyLength)) return true;
        if (end == nullptr) break;
        line = end + 1;
    }
    return false;
}

bool qualifies(uint32_t sampleRate, uint32_t format, uint32_t channelMask, uint32_t flags,
               void *const *sharedBuffer, int transferType, const audio_attributes_t *attributes) {
    if (format != kFormatPcm16 || channelMask != kChannelOutStereo) return false;
    if (sampleRate != 44100 && sampleRate != 48000) return false;
    if (flags != 0 || transferType != kTransferSync) return false;
    if (sharedBuffer != nullptr && *sharedBuffer != nullptr) return false;
    if (attributes == nullptr || attributes->usage != kUsageMedia) return false;
    if (attributes->content_type != kContentUnknown && attributes->content_type != kContentMusic &&
        attributes->content_type != kContentMovie)
        return false;
    if (attributes->flags & (kAttrFlagHwAvSync | kAttrFlagLowLatency)) return false;
    // Never open a float track unless its writes will be converted, and only while the hi-res path is on.
    return origWrite != nullptr && hiResEnabled();
}

int hookedSet(void *self, int streamType, uint32_t sampleRate, uint32_t format, uint32_t channelMask,
              size_t frameCount, uint32_t flags, void *cbf, void *user, int32_t notificationFrames,
              void *const *sharedBuffer, bool threadCanCallJava, int sessionId, int transferType,
              const void *offloadInfo, uint32_t uid, int pid, const audio_attributes_t *attributes,
              bool doNotReconnect, float maxRequiredSpeed, int selectedDeviceId) {
    forget(self);
    std::atomic<void *> *slot = nullptr;
    if (qualifies(sampleRate, format, channelMask, flags, sharedBuffer, transferType, attributes)) {
        slot = reserveSlot(self);
        if (slot == nullptr) LOGW("%s: too many open tracks, leaving a 16-bit track as it is", processName);
    }
    int status = origSet(self, streamType, sampleRate, slot ? kFormatPcmFloat : format, channelMask, frameCount,
                         flags, cbf, user, notificationFrames, sharedBuffer, threadCanCallJava, sessionId,
                         transferType, offloadInfo, uid, pid, attributes, doNotReconnect, maxRequiredSpeed,
                         selectedDeviceId);
    if (slot != nullptr) {
        if (status == 0) {
            LOGI("%s: 16-bit stereo %u Hz media track opened as float for the hi-res path", processName,
                 sampleRate);
        } else {
            slot->store(nullptr, std::memory_order_release);
            LOGW("%s: opening a %u Hz float track failed (%d)", processName, sampleRate, status);
        }
    }
    return status;
}

thread_local float *scratch = nullptr;
thread_local size_t scratchSamples = 0;

ssize_t hookedWrite(void *self, const void *buffer, size_t userSize, bool blocking) {
    if (buffer == nullptr || static_cast<ssize_t>(userSize) <= 0 || !isConverted(self))
        return origWrite(self, buffer, userSize, blocking);
    size_t samples = userSize / sizeof(int16_t);
    if (samples > scratchSamples) {
        auto *grown = static_cast<float *>(realloc(scratch, samples * sizeof(float)));
        if (grown == nullptr) return -12;  // NO_MEMORY
        scratch = grown;
        scratchSamples = samples;
    }
    const auto *in = static_cast<const int16_t *>(buffer);
    for (size_t i = 0; i < samples; i++) scratch[i] = static_cast<float>(in[i]) * (1.0f / 32768.0f);
    ssize_t written = origWrite(self, scratch, samples * sizeof(float), blocking);
    return written > 0 ? written / 2 : written;  // bytes of float back to bytes of 16-bit
}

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
        // Switched off, or the hi-res path off: unload from this app before anything is hooked.
        int moduleDir = api_->getModuleDir();
        bool enabled = configEnabled(moduleDir);
        if (moduleDir >= 0) close(moduleDir);
        if (!enabled || !hiResEnabled() || nativeTrackField == nullptr) {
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
        dev_t dev;
        ino_t inode;
        if (!findLibrary("/libandroid_runtime.so", &dev, &inode)) {
            LOGW("%s: libandroid_runtime.so not mapped, not hooking", processName);
            return;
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
            LOGW("%s: AudioTrack JNI methods not found, not hooking", processName);
            return;  // whichever was hooked passes through to the original
        }
        api_->pltHookRegister(dev, inode, kSetSymbol, reinterpret_cast<void *>(hookedSet),
                              reinterpret_cast<void **>(&origSet));
        api_->pltHookRegister(dev, inode, kWriteSymbol, reinterpret_cast<void *>(hookedWrite),
                              reinterpret_cast<void **>(&origWrite));
        if (!api_->pltHookCommit() || origSet == nullptr || origWrite == nullptr)
            LOGW("%s: AudioTrack PLT hooks failed (set %p, write %p)", processName, origSet, origWrite);
    }

private:
    zygisk::Api *api_ = nullptr;
    JNIEnv *env_ = nullptr;
    bool skip_ = false;
};

}  // namespace

REGISTER_ZYGISK_MODULE(PcmFloatModule)
