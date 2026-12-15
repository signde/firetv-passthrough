#!/bin/sh
# Builds and runs the native-rate PCM library's host tests (tests/pcm_float_test.cpp) with the host C++ compiler.
# jni.h comes from the Android NDK, as for tools/build-pcm-float.sh.
set -eu
cd "$(dirname "$0")/.."
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to the Android NDK directory}"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir "$out/include"
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/sysroot/usr/include/jni.h
cp "$1" "$out/include/"
"${CXX:-c++}" -std=c++17 -O1 -g -Wall -Wextra -Werror -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    -Itests/pcm-float-stubs -I"$out/include" -Isrc/pcm-float tests/pcm_float_test.cpp -o "$out/test"
"$out/test"
