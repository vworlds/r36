FROM debian:bookworm
RUN dpkg --add-architecture arm64 && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  build-essential crossbuild-essential-arm64 pkg-config autoconf automake libtool curl ca-certificates xz-utils file \
  libsdl2-dev:arm64 libluajit-5.1-dev:arm64 libopenal-dev:arm64 libfreetype-dev:arm64 libmodplug-dev:arm64 \
  libtheora-dev:arm64 libvorbis-dev:arm64 libogg-dev:arm64 zlib1g-dev:arm64 libmpg123-dev:arm64 && rm -rf /var/lib/apt/lists/*
