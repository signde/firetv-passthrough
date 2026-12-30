#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to the Android NDK directory}"
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/armv7a-linux-androideabi28-clang++
"$1" -std=c++17 -O2 -Wall -Wextra -Werror -fPIC -shared -fno-exceptions -fno-rtti -fvisibility=hidden \
    -static-libstdc++ -Wl,--no-undefined -Wl,-z,relro,-z,now -Wl,--gc-sections -Wl,--exclude-libs,ALL \
    -Wl,-soname,libfiretvav_pcmfloat.so -Wl,-s src/pcm-float/pcm_float.cpp -llog \
    -o modules/native-pcm/zygisk/armeabi-v7a.so
python3 - <<'PYTHON'
from hashlib import sha256
from pathlib import Path
sources = sorted(Path('src/pcm-float').glob('*.[ch]pp'))
files = sources + [Path('modules/native-pcm/zygisk/armeabi-v7a.so'), Path('tools/build-pcm-float.sh')]
Path('src/pcm-float/build.sha256').write_text(''.join(
    f'{sha256(path.read_bytes()).hexdigest()}  {path}\n' for path in files))
PYTHON
