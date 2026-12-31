#!/bin/sh
# Runs the AV1 bit depth helper's own code on the PC against a small model of the decoder driver, and checks the script that
# loads it.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "${out:?}"' EXIT
sed '/^#include/d' src/av1/ftav_av1.c > "$out/helper.inc"
"${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I"$out" tests/av1_test.c -o "$out/test"
ASAN_OPTIONS=detect_leaks=0 "$out/test"

mkdir "$out/bin"
printf '#!/bin/sh\necho "$*" >> "%s/loaded"\n' "$out" > "$out/bin/insmod"
chmod +x "$out/bin/insmod"
# load EXIT_CODE LOADED SETTING KNOWN_BUILD MARK NAME: a module folder of its own, and what the script does with it
count=0
load() {
    count=$((count + 1))
    module=$out/module$count
    mkdir -p "$module/video/av1/test"
    echo "ENABLE_FULL_AV1_DEPTH=$3" > "$module/config.sh"
    echo "verify_video_device() { FEL_PROFILE=test; return $4; }" > "$module/video/verify-device.sh"
    [ "$5" = no-helper ] || touch "$module/video/av1/test/ftav_av1.ko" "$module/$5"
    : > "$out/loaded"
    code=0
    PATH="$out/bin:$PATH" sh modules/main/scripts/av1.sh "$module" > /dev/null 2>&1 || code=$?
    loaded=$(cat "$out/loaded")
    if [ "$code" != "$1" ] || [ "$loaded" != "${2:+$module/video/av1/test/ftav_av1.ko}" ]; then
        echo "FAIL $6: exit $code, loaded '$loaded'"
        exit 1
    fi
    echo "ok $6"
}
load 0 yes 1 0 any       "option on"
load 0 ""  0 0 any       "option off"
load 1 ""  1 1 any       "unknown Fire OS build"
load 1 ""  1 0 no-helper "no helper for this build"
load 1 ""  1 0 disable   "module switched off"
load 1 ""  1 0 remove    "module being removed"
