FROM r36-native-build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends cmake ninja-build git libharfbuzz-dev:arm64 && rm -rf /var/lib/apt/lists/*
