# r36-linux-build: compiles the console's extra libraries and tools for the image (SDL3, the SDL3 smoke test).
# Debian 12 = glibc 2.36, the same as the console's EmuELEC system, so the binaries run there unchanged.
FROM debian:bookworm
RUN dpkg --add-architecture arm64 && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build pkg-config ca-certificates file \
      crossbuild-essential-arm64 \
      libdrm-dev:arm64 libgbm-dev:arm64 libegl-dev:arm64 libgles-dev:arm64 libasound2-dev:arm64 libudev-dev:arm64 \
    && rm -rf /var/lib/apt/lists/*
