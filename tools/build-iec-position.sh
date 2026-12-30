#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to the Android NDK directory}"
set -- "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin/armv7a-linux-androideabi28-clang
"$1" -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -fvisibility=hidden -Wl,--no-undefined \
    -Wl,-soname,libfiretvav_iecpos.so -Wl,-s src/iec-position/stream.c src/iec-position/iecpos.c \
    -ldl -llog -o modules/main/bin/libfiretvav_iecpos.so
python3 - <<'PYTHON'
from hashlib import sha256
from pathlib import Path
sources = sorted(Path('src/iec-position').glob('*.[ch]'))
files = sources + [Path('modules/main/bin/libfiretvav_iecpos.so'), Path('tools/build-iec-position.sh')]
Path('src/iec-position/build.sha256').write_text(''.join(
    f'{sha256(path.read_bytes()).hexdigest()}  {path}\n' for path in files))
PYTHON
