# Axmol 2.11 build image (Linux x64 desktop, and the host tools for other targets).
FROM debian:trixie
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates curl git unzip xz-utils python3 g++ ninja-build pkg-config make \
    libx11-dev libxmu-dev libglu1-mesa-dev libxi-dev libfontconfig1-dev libgtk-3-dev libasound2-dev \
    libxxf86vm-dev libxrandr-dev libxinerama-dev libxcursor-dev libwayland-dev libxkbcommon-dev wayland-protocols \
    libicu76 libwebkit2gtk-4.1-dev && rm -rf /var/lib/apt/lists/*
RUN curl -sL https://github.com/Kitware/CMake/releases/download/v4.2.1/cmake-4.2.1-linux-x86_64.tar.gz | tar -xz -C /opt \
    && ln -s /opt/cmake-4.2.1-linux-x86_64/bin/* /usr/local/bin/
RUN mkdir -p /opt/pwsh && curl -sL https://github.com/PowerShell/PowerShell/releases/download/v7.5.4/powershell-7.5.4-linux-x64.tar.gz \
    | tar -xz -C /opt/pwsh && chmod +x /opt/pwsh/pwsh && ln -s /opt/pwsh/pwsh /usr/local/bin/pwsh
RUN mkdir -p /opt/axslcc && curl -sL https://github.com/axmolengine/axslcc/releases/download/v1.14.0/axslcc-1.14.0-linux.tar.gz \
    | tar -xz -C /opt/axslcc && find /opt/axslcc -name axslcc -type f -exec chmod +x {} \; -exec ln -s {} /usr/local/bin/axslcc \;
