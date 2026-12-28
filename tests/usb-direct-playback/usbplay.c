// usbplay FILE RATE BITS CHANNELS [PAUSE_AT PAUSE_FOR]: plays a raw file through OpenSL ES, the way an app does, then exits.
// BITS: 16, 24 (packed), 32, or f (float). With the last two (ms), it pauses once.
// Prints when it starts and ends. Test tool, not part of the module.
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <SLES/OpenSLES_AndroidConfiguration.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#define COUNT 4
static char *data; static long size, at; static int chunk; static volatile int left;
#define TRY(x) do { SLresult r = (x); if (r != SL_RESULT_SUCCESS) { printf("failed: %s = %u\n", #x, (unsigned)r); return 1; } } while (0)

static void next(SLAndroidSimpleBufferQueueItf q, void *c) {
    (void)c;
    long n = size - at < chunk ? size - at : chunk;
    if (n <= 0) { __sync_sub_and_fetch(&left, 1); return; }
    (*q)->Enqueue(q, data + at, (SLuint32)n);
    at += n;
}

int main(int argc, char **argv) {
    if (argc != 5 && argc != 7) { fprintf(stderr, "usbplay FILE RATE 16|24|32|f CHANNELS [PAUSE_AT PAUSE_FOR]\n"); return 2; }
    int rate = atoi(argv[2]), isfloat = argv[3][0] == 'f', bits = isfloat ? 32 : atoi(argv[3]), ch = atoi(argv[4]);
    int frame = bits / 8 * ch;
    chunk = 1024 * frame;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); size = ftell(f); rewind(f);
    data = malloc(size);
    if (!data || fread(data, 1, size, f) != (size_t)size) { fprintf(stderr, "cannot read\n"); return 1; }
    fclose(f); size -= size % frame;

    SLObjectItf eng, mix, play; SLEngineItf e; SLPlayItf p; SLAndroidSimpleBufferQueueItf q; SLAndroidConfigurationItf cfg;
    TRY(slCreateEngine(&eng, 0, NULL, 0, NULL, NULL));
    TRY((*eng)->Realize(eng, SL_BOOLEAN_FALSE));
    TRY((*eng)->GetInterface(eng, SL_IID_ENGINE, &e));
    TRY((*e)->CreateOutputMix(e, &mix, 0, NULL, NULL));
    TRY((*mix)->Realize(mix, SL_BOOLEAN_FALSE));
    SLDataLocator_AndroidSimpleBufferQueue loc = {SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, COUNT};
    SLAndroidDataFormat_PCM_EX fmt = {SL_ANDROID_DATAFORMAT_PCM_EX, ch, rate * 1000u, bits, bits,
        ch == 2 ? SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT : SL_SPEAKER_FRONT_CENTER, SL_BYTEORDER_LITTLEENDIAN,
        isfloat ? SL_ANDROID_PCM_REPRESENTATION_FLOAT : SL_ANDROID_PCM_REPRESENTATION_SIGNED_INT};
    SLDataSource src = {&loc, &fmt};
    SLDataLocator_OutputMix out = {SL_DATALOCATOR_OUTPUTMIX, mix};
    SLDataSink sink = {&out, NULL};
    const SLInterfaceID ids[] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE, SL_IID_ANDROIDCONFIGURATION};
    const SLboolean req[] = {SL_BOOLEAN_TRUE, SL_BOOLEAN_TRUE};
    TRY((*e)->CreateAudioPlayer(e, &play, &src, &sink, 2, ids, req));
    TRY((*play)->GetInterface(play, SL_IID_ANDROIDCONFIGURATION, &cfg));
    SLuint32 none = SL_ANDROID_PERFORMANCE_NONE;   // no low-latency flag: it asks for the mixer's fast path
    TRY((*cfg)->SetConfiguration(cfg, SL_ANDROID_KEY_PERFORMANCE_MODE, &none, sizeof none));
    TRY((*play)->Realize(play, SL_BOOLEAN_FALSE));
    TRY((*play)->GetInterface(play, SL_IID_PLAY, &p));
    TRY((*play)->GetInterface(play, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &q));
    TRY((*q)->RegisterCallback(q, next, NULL));
    left = COUNT;
    for (int i = 0; i < COUNT; i++) next(q, NULL);
    TRY((*p)->SetPlayState(p, SL_PLAYSTATE_PLAYING));
    double want = (double)size / frame / rate; struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    printf("playing %s: %d Hz %s-bit %d ch, %.2f s\n", argv[1], rate, argv[3], ch, want); fflush(stdout);
    int waits = 0;
    if (argc == 7) {
        usleep(atoi(argv[5]) * 1000); TRY((*p)->SetPlayState(p, SL_PLAYSTATE_PAUSED));
        usleep(atoi(argv[6]) * 1000); TRY((*p)->SetPlayState(p, SL_PLAYSTATE_PLAYING));
        printf("paused at %s ms for %s ms\n", argv[5], argv[6]); fflush(stdout);
    }
    while (left > 0 && waits++ < (int)(want * 20) + 100) usleep(50000);
    clock_gettime(CLOCK_MONOTONIC, &b);
    SLmillisecond ms = 0; (*p)->GetPosition(p, &ms);
    printf("%s after %.2f s, position %u ms\n", left > 0 ? "GAVE UP" : "done",
           b.tv_sec - a.tv_sec + (b.tv_nsec - a.tv_nsec) / 1e9, (unsigned)ms);
    usleep(300000);
    (*p)->SetPlayState(p, SL_PLAYSTATE_STOPPED);
    (*play)->Destroy(play); (*mix)->Destroy(mix); (*eng)->Destroy(eng);
    fflush(stdout);
    _exit(left > 0);   // no clean-up of Android's audio library: its callbacks may still come in, and then it aborts
}
