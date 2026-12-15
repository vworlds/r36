# r36-sdk: builds games for the laptop (x86_64, X11/OpenGL) and the R36 console (aarch64 cross, DRM/GLES).
# Debian 12 = glibc 2.36, the same as the console, so console binaries run there unchanged.
# Web builds use emscripten/emsdk (see tools/r36).
FROM debian:bookworm
RUN dpkg --add-architecture arm64 && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build pkg-config ca-certificates file \
      libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl-dev \
      crossbuild-essential-arm64 \
      libdrm-dev:arm64 libgbm-dev:arm64 libegl-dev:arm64 libgles-dev:arm64 \
      gdb-multiarch \
    && rm -rf /var/lib/apt/lists/*
