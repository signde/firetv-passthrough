#!/bin/sh
# Builds the kernel helper against the prepared PS7718 kernel. See ../BUILDING.md for GAZELLE_WORK.
# That kbuild needs a complete Module.symvers: Fire OS refuses a module with an unversioned import.
set -eu
cd "$(dirname "$0")/.."
: "${GAZELLE_WORK:?Set GAZELLE_WORK to the prepared Gazelle kernel work directory}"
docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
  make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
  O=/workspace/gazelle-fel-7718/kbuild ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
  CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/hdcp-guard/src modules
cd hdcp-guard
cp src/hdcp_guard.ko hdcp_guard.ko
mkdir -p ../.build
shasum -a 256 src/hdcp_guard.c src/Makefile hdcp_guard.ko > ../.build/hdcp-guard-kernel.sha256
