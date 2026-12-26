#!/bin/sh
# Checks the Dolby Vision levels code (src/dvlevels) on the PC.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "$out"' EXIT
sed '/^#include/d' src/dvlevels/ftav_dvlevels.c > "$out/helper.inc"
for test in dv-levels_test dv-levels-app_test; do
    "${CC:-cc}" -std=gnu11 -O1 -g -fwrapv -Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined \
        -fno-sanitize-recover=all -I"$out" "tests/$test.c" -o "$out/$test"
    "$out/$test"
done
