FROM r36-native-build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libdrm-dev:arm64 libgbm-dev:arm64 libegl-dev:arm64 && rm -rf /var/lib/apt/lists/*
