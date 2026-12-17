# Axmol 2.11 web build image: Emscripten plus Axmol's tools.
FROM emscripten/emsdk:3.1.74
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ninja-build libicu-dev unzip && rm -rf /var/lib/apt/lists/*
RUN curl -sL https://github.com/Kitware/CMake/releases/download/v4.2.1/cmake-4.2.1-linux-x86_64.tar.gz | tar -xz -C /opt \
    && ln -sf /opt/cmake-4.2.1-linux-x86_64/bin/* /usr/local/bin/
RUN mkdir -p /opt/pwsh && curl -sL https://github.com/PowerShell/PowerShell/releases/download/v7.5.4/powershell-7.5.4-linux-x64.tar.gz \
    | tar -xz -C /opt/pwsh && chmod +x /opt/pwsh/pwsh && ln -s /opt/pwsh/pwsh /usr/local/bin/pwsh
RUN mkdir -p /opt/axslcc && curl -sL https://github.com/axmolengine/axslcc/releases/download/v1.14.0/axslcc-1.14.0-linux.tar.gz \
    | tar -xz -C /opt/axslcc && find /opt/axslcc -name axslcc -type f -exec chmod +x {} \; -exec ln -s {} /usr/local/bin/axslcc \;
