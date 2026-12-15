#!/bin/bash
set -euo pipefail
cd /work
[ -d love-11.5 ] || { curl -fsSL https://github.com/love2d/love/releases/download/11.5/love-11.5-linux-src.tar.gz | tar xz; }
cd love-11.5
export PKG_CONFIG_PATH=/usr/lib/aarch64-linux-gnu/pkgconfig PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig
./configure --host=aarch64-linux-gnu --prefix=/opt/love --disable-mpg123 --with-lua=luajit >/work/configure.log 2>&1 || { tail -40 /work/configure.log; exit 1; }
make -j"$(nproc)" >/work/make.log 2>&1 || { tail -40 /work/make.log; exit 1; }
rm -rf /work/out && make install DESTDIR=/work/out >/dev/null
mkdir -p /work/out/opt/love/lib/extra
cp -L /usr/lib/aarch64-linux-gnu/libmodplug.so.1 /work/out/opt/love/lib/extra/
file /work/out/opt/love/bin/love
