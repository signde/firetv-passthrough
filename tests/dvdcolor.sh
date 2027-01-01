#!/bin/sh
# Runs the DVD color helper's own code on the PC against a small model of the video driver, and checks the script that
# loads it.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "${out:?}"' EXIT
sed '/^#include/d' src/dvdcolor/ftav_dvdcolor.c > "$out/helper.inc"
"${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I"$out" tests/dvdcolor_test.c -o "$out/test" -lm
ASAN_OPTIONS=detect_leaks=0 "$out/test"

mkdir "$out/bin"
printf '#!/bin/sh\necho "$*" >> "%s/loaded"\n' "$out" > "$out/bin/insmod"
chmod +x "$out/bin/insmod"
# load EXIT_CODE LOADED SETTING KNOWN_BUILD MARK NAME: a module folder of its own, and what the script does with it
count=0
load() {
    count=$((count + 1))
    module=$out/module$count
    mkdir -p "$module/video/dvdcolor/test"
    echo "ENABLE_DVD_COLOR=$3" > "$module/config.sh"
    echo "verify_video_device() { FEL_PROFILE=test; return $4; }" > "$module/video/verify-device.sh"
    [ "$5" = no-helper ] || touch "$module/video/dvdcolor/test/ftav_dvdcolor.ko" "$module/$5"
    : > "$out/loaded"
    code=0
    PATH="$out/bin:$PATH" sh modules/main/scripts/dvdcolor.sh "$module" > /dev/null 2>&1 || code=$?
    loaded=$(cat "$out/loaded")
    if [ "$code" != "$1" ] || [ "$loaded" != "${2:+$module/video/dvdcolor/test/ftav_dvdcolor.ko}" ]; then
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
