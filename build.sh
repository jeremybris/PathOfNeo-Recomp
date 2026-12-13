#!/bin/bash
# The Matrix: Path of Neo - Linux build. Run it from the repository's folder, with your own game's default.xbe in
# assets/ (the same file build.bat asks for on Windows). The program lands in out/build/linux/PathOfNeo.
#
# Needs clang, lld, cmake (3.25 or newer), ninja, git, python3 and the libraries SDL builds its window, sound and
# controller sides against. On Ubuntu or Debian:
#   sudo apt install clang lld cmake ninja-build git python3 pkg-config libx11-dev libxext-dev libxrandr-dev \
#     libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols \
#     libdecor-0-dev libpulse-dev libasound2-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev libegl-dev libgl-dev \
#     libdrm-dev libgbm-dev
#   ./build.sh            build
#   ./build.sh package    build, then pack PathOfNeo-Linux-x64.tar.gz (or PathOfNeo-v<version>-Linux-x64.tar.gz with
#                         a version given after it: ./build.sh package 0.2.0)
# CC, CXX and OUT choose another compiler or build folder: CC=clang-15 CXX=clang++-15 ./build.sh
# A program built on an older distribution runs on newer ones, not the other way round: the releases are built on
# Ubuntu 22.04.
set -e
cd "$(dirname "$0")"
OUT=${OUT:-out/build/linux}
CC=${CC:-clang}
CXX=${CXX:-clang++}
if [ ! -f assets/default.xbe ]; then
    echo "assets/default.xbe was not found: put your own copy of the game's default.xbe (USA release) in assets/."
    exit 1
fi
for tool in $CXX cmake ninja git python3; do
    command -v $tool >/dev/null || { echo "$tool was not found, see the list at the top of build.sh."; exit 1; }
done
echo "[1/2] Configure (the first time this downloads SDL, Dear ImGui, glslang and the other libraries)"
mkdir -p "$(dirname "$OUT")"
cmake -S . -B $OUT -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=$CC -DCMAKE_CXX_COMPILER=$CXX >$OUT.configure.log 2>&1 ||
    { echo "Configure failed, see $OUT.configure.log"; exit 1; }
echo "[2/2] Build (the first time takes a while: the game's recompiled code is large)"
cmake --build $OUT --target PathOfNeo
echo "Built $OUT/PathOfNeo"
if [ "$1" = "package" ]; then
    NAME=PathOfNeo-Linux-x64
    [ -n "$2" ] && NAME=PathOfNeo-v$2-Linux-x64
    rm -rf $OUT/package && mkdir -p $OUT/package/PathOfNeo/assets
    cp $OUT/PathOfNeo README.md sdk/THIRD_PARTY.txt $OUT/package/PathOfNeo/
    strip $OUT/package/PathOfNeo/PathOfNeo
    tar -C $OUT/package -czf $NAME.tar.gz PathOfNeo
    echo "Packed $NAME.tar.gz"
fi
