#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${GAZELLE_WORK:?Set GAZELLE_WORK to the prepared Gazelle kernel work directory}"
for profile in ps7702 ps7711 ps7712 ps7713 ps7714_5503 ps7714_5506 ps7714_5507 ps7715 ps7717 ps7717_5746 ps7718; do
    case "$profile" in ps7702) build=gazelle-fel-7702;; ps7711) build=gazelle-fel-7711;; ps7712) build=gazelle-fel-7712;; ps7713) build=gazelle-fel-7713;; ps7714_5503) build=gazelle-fel-7714-5503;; ps7714_5506) build=gazelle-fel-7714-5506;; ps7714_5507) build=gazelle-fel-7714-5507;; ps7715) build=gazelle-fel-7715;; ps7717) build=gazelle-fel-7717;; ps7717_5746) build=gazelle-fel-7717-5746;; ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M="/module-src/src/fel/$profile" modules
    mkdir -p "modules/main/video/fel/$profile"
    cp "src/fel/$profile/dvfel.ko" "modules/main/video/fel/$profile/"
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/chroma clean modules
    mkdir -p "modules/main/video/chroma/$profile"
    cp src/chroma/ftav_chroma.ko "modules/main/video/chroma/$profile/"
done
# MVC 3D frame packing helper (PS7718 so far), against the same prepared PS7718 kbuild
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M="/module-src/src/mvc3d/$profile" modules
    mkdir -p "modules/main/video/mvc3d/$profile"
    cp "src/mvc3d/$profile/mvc3d.ko" "modules/main/video/mvc3d/$profile/"
done
# Horizontal chroma helper (checked against the PS7718 video driver only)
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/hchroma modules
    mkdir -p "modules/main/video/hchroma/$profile"
    cp src/hchroma/ftav_hchroma.ko "modules/main/video/hchroma/$profile/"
done
# DVD color helper (checked against the PS7718 video driver only)
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/dvdcolor modules
    mkdir -p "modules/main/video/dvdcolor/$profile"
    cp src/dvdcolor/ftav_dvdcolor.ko "modules/main/video/dvdcolor/$profile/"
done
# HDR10 bit depth helper (checked against the PS7718 HDMI driver only)
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/hdr10 modules
    mkdir -p "modules/main/video/hdr10/$profile"
    cp src/hdr10/ftav_hdr10.ko "modules/main/video/hdr10/$profile/"
done
# AV1 bit depth helper (checked against the PS7718 decoder drivers only)
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/av1 modules
    mkdir -p "modules/main/video/av1/$profile"
    cp src/av1/ftav_av1.ko "modules/main/video/av1/$profile/"
done
# Dolby Vision brightness helper (checked against the PS7718 Dolby library only)
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/dvblack modules
    mkdir -p "modules/main/video/dvblack/$profile"
    cp src/dvblack/ftav_dvblack.ko "modules/main/video/dvblack/$profile/"
done
# Dolby Vision levels helper (checked against the PS7718 Dolby library only)
for profile in ps7718; do
    case "$profile" in ps7718) build=gazelle-fel-7718;; esac
    docker run --rm -v "$GAZELLE_WORK:/workspace" -v "$PWD:/module-src" gazelle-fel-builder:local \
      make -C /workspace/gazelle-fel-7702/source/kernel/amlogic/pop1g/5.4/common \
      O="/workspace/$build/kbuild" ARCH=arm64 CC=clang LD=ld.lld HOSTCC=clang LLVM=1 \
      CONFIG_AMLOGIC_LTO_CLANG= CONFIG_LTO= M=/module-src/src/dvlevels modules
    mkdir -p "modules/main/video/dvlevels/$profile"
    cp src/dvlevels/ftav_dvlevels.ko "modules/main/video/dvlevels/$profile/"
done
python3 tools/video-build-inputs.py record
