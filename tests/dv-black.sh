#!/bin/sh
# Checks the Dolby Vision brightness correction (src/dvblack/dv_black.h) on the PC.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "$out"' EXIT
"${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    tests/dv-black_test.c -o "$out/test"
"$out/test"
# The amounts measured on the Cube 3.
for amount in 'luma = 3' 'off1 = 0x802' 'off2 = 0x800'; do
    grep -qx "static uint $amount;" src/dvblack/ftav_dvblack.c
done
