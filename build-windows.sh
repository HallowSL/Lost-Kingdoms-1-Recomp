#!/bin/bash
# Builds the Windows game on Linux, or on Windows in WSL (Ubuntu):
#   ./build-windows.sh "/path/to/your/disc"        an .iso, a .ciso or an extracted disc's folder
# Needs: sudo apt install build-essential cmake ninja-build python3 curl g++-mingw-w64-x86-64-posix
set -e
[ -e "$1" ] || { echo "usage: $0 <your Lost Kingdoms disc, US version>"; exit 1; }
disc=$(realpath "$1"); cd "$(dirname "$0")"
sdl=SDL2-2.30.9
if [ ! -d deps/$sdl ]; then
  mkdir -p deps
  curl -fL -o deps/sdl.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-devel-2.30.9-mingw.tar.gz
  echo "b188d165dc4a0372042bff3d0c18e9bb90772581e92a7b8b47b521b47714f75c  deps/sdl.tar.gz" | sha256sum -c -
  tar -xzf deps/sdl.tar.gz -C deps
fi
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=cmake/mingw.cmake \
  -DSDL2_DIR="$PWD/deps/$sdl/x86_64-w64-mingw32/lib/cmake/SDL2" -DGAME_ISO="$disc"
cmake --build build-windows --target lostkingdoms1
x86_64-w64-mingw32-strip build-windows/lostkingdoms1.exe
echo; echo "Done: build-windows/lostkingdoms1.exe"
