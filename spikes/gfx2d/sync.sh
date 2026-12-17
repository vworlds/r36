#!/bin/sh
# Copies the shared scene, timing harness and generated assets into each version (their builds see only their folder).
cd "$(dirname "$0")"
for g in a-raylib b-r2d fill; do
    mkdir -p $g/src/common && cp common/*.h $g/src/common/
done
for g in a-raylib b-r2d; do
    python3 -I common/gen_assets.py $g/assets >/dev/null
    cp /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf $g/assets/font.ttf
done
