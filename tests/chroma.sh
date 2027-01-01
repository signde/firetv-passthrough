#!/bin/sh
# Runs the chroma helper's own code on the PC with stand-ins for the kernel.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -r "$out"' EXIT
sed '/^#include/d' src/chroma/ftav_chroma.c > "$out/helper.inc"
"${CC:-cc}" -std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-unused-parameter -fsanitize=address,undefined \
    -fno-sanitize-recover=all -pthread -I"$out" tests/chroma_test.c -o "$out/test"
"$out/test"
