// Host stand-in for the NDK's android/log.h: tests/pcm_float_test.cpp defines the function.
#pragma once
enum { ANDROID_LOG_INFO = 4, ANDROID_LOG_WARN = 5 };
int __android_log_print(int priority, const char *tag, const char *format, ...);
