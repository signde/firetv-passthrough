#!/bin/sh
# Builds and runs the host test of the direct USB output's volume (tests/usb_volume_test.c).
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
    tests/usb_volume_test.c -o "$out/test" -lm
"$out/test"
