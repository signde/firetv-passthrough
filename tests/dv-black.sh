#!/bin/sh
# Checks the Dolby Vision brightness correction (src/dvblack) on the PC.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "$out"' EXIT
sed '/^#include/d' src/dvblack/ftav_dvblack.c > "$out/helper.inc"
for test in dv-black_test dv-black-driver_test; do
    "${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I"$out" "tests/$test.c" -o "$out/$test"
    "$out/$test"
done
# The amounts measured on the Cube 3.
for amount in 'luma = 3' 'off1 = 0x802' 'off2 = 0x800'; do
    grep -qx "static uint $amount;" src/dvblack/ftav_dvblack.c
done
