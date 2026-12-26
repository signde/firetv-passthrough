#!/bin/sh
# Runs the HDR10 bit depth helper's own code on the PC against a small model of the HDMI driver, and checks the pixel script.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "$out"' EXIT
sed '/^#include/d' src/hdr10/ftav_hdr10.c > "$out/helper.inc"
"${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I"$out" tests/hdr10_test.c -o "$out/test"
"$out/test"
PYTHONDONTWRITEBYTECODE=1 "${PYTHON:-python3}" tests/hdr10-pixels/test_read_pixcap.py
