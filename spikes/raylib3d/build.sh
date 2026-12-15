#!/bin/bash
# usage: build.sh desktop|r36|web   (runs inside the matching container, /work = this dir)
set -euo pipefail
T=$1; cd /work; mkdir -p out/$T obj
rm -rf obj/$T && cp -r raylib-src/src obj/$T
case $T in
  desktop)
    make -s -C obj/$T RAYLIB_RELEASE_PATH=/work/obj/$T PLATFORM=PLATFORM_DESKTOP_GLFW GRAPHICS=GRAPHICS_API_OPENGL_33 RAYLIB_LIBTYPE=STATIC >/work/out/$T/raylib.log 2>&1 || { tail -20 out/$T/raylib.log; exit 1; }
    gcc -O2 -Wall -o out/$T/football football.c -Iobj/$T obj/$T/libraylib.a -DPLATFORM_DESKTOP_GLFW -DGRAPHICS_API_OPENGL_33 -lGL -lm -lpthread -ldl -lrt -lX11 ;;
  r36)
    make -s -C obj/$T RAYLIB_RELEASE_PATH=/work/obj/$T PLATFORM=PLATFORM_DRM GRAPHICS=GRAPHICS_API_OPENGL_ES3 CC=aarch64-linux-gnu-gcc AR=aarch64-linux-gnu-ar \
      CUSTOM_CFLAGS="-DEGL_NO_GETPLATFORMDISPLAY_AVAILABLE -DRL_DEFAULT_BATCH_BUFFERS=3 -DSUPPORT_DRM_CACHE" >/work/out/$T/raylib.log 2>&1 || { tail -20 out/$T/raylib.log; exit 1; }
    aarch64-linux-gnu-gcc -O2 -Wall -o out/$T/football football.c -Iobj/$T obj/$T/libraylib.a -DPLATFORM_DRM -DGRAPHICS_API_OPENGL_ES3 \
      -lGLESv2 -lEGL -ldrm -lgbm -lpthread -lrt -lm -ldl -latomic ;;
  web)
    make -s -C obj/$T RAYLIB_RELEASE_PATH=/work/obj/$T PLATFORM=PLATFORM_WEB GRAPHICS=GRAPHICS_API_OPENGL_ES3 >/work/out/$T/raylib.log 2>&1 || { tail -20 out/$T/raylib.log; exit 1; }
    emcc -O2 -Wall -o out/$T/index.html football.c -Iobj/$T obj/$T/libraylib.web.a -DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES3 \
      -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=1 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1048576 \
      --shell-file shell.html ;;
esac
ls -la out/$T
