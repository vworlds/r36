#!/bin/bash
set -euo pipefail
cd /work
if [ ! -f /work/sdl3-install/lib/libSDL3.so.0 ]; then
  cmake -S /sdl3-src -B /work/sdl3-obj -G Ninja -DCMAKE_TOOLCHAIN_FILE=/work/toolchain.cmake -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/work/sdl3-install -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_STATIC=OFF >/work/sdl3-cmake.log 2>&1 || { tail -30 /work/sdl3-cmake.log; exit 1; }
  cmake --build /work/sdl3-obj >/work/sdl3-build.log 2>&1 || { tail -30 /work/sdl3-build.log; exit 1; }
  cmake --install /work/sdl3-obj >/dev/null
fi
cmake -S /work/love-src -B /work/obj -G Ninja -DCMAKE_TOOLCHAIN_FILE=/work/toolchain.cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DSDL3_DIR=/work/sdl3-install/lib/cmake/SDL3 -DCMAKE_INSTALL_PREFIX=/opt/love12 >/work/cmake.log 2>&1 || { tail -40 /work/cmake.log; exit 1; }
cmake --build /work/obj >/work/build.log 2>&1 || { grep -m20 -B2 -A5 "error" /work/build.log; exit 1; }
ls -la /work/obj/love /work/obj/*.so* 2>/dev/null
