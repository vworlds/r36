#!/bin/sh
# dist.sh <build dir>: a self-contained folder (binary, Content, compiled shaders) next to the build, at <build>/dist.
set -e
cd "$(dirname "$0")/game"
b=build/$1; d=$b/dist
rm -rf "$d" && mkdir -p "$d"
cp $b/bin/gfx2d/gfx2d "$d/"
cp -r Content "$d/Content"
cp -r $b/runtime/axslc "$d/axslc"
du -sh "$d" | cut -f1
