#!/bin/sh
# Builds the Android HDMI audio helper. Needs Android SDK 34 and a JDK.
set -eu
cd "$(dirname "$0")"
: "${ANDROID_HOME:?Set ANDROID_HOME to the Android SDK}"
jar="$ANDROID_HOME/platforms/android-34/android.jar"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
javac -source 8 -target 8 -cp "$jar" -d "$out" src/HdmiAudio.java
"$ANDROID_HOME/build-tools/34.0.0/d8" --min-api 28 --lib "$jar" --output "$out" "$out/HdmiAudio.class"
cp "$out/classes.dex" hdmi-audio.dex
shasum -a 256 src/HdmiAudio.java hdmi-audio.dex build-hdmi-audio.sh > hdmi-audio.sha256
