#!/usr/bin/env bash
# Draws the launcher icons of the studio's demos and system entries (make_icons.py, needs Pillow) in Docker.
set -euo pipefail
cd -- "$(dirname -- "$0")/.."   # studio/
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/studio" -w /studio python:3.12-slim sh -c \
    'pip install -q --no-cache-dir --target /tmp/py pillow >/dev/null 2>&1 && PYTHONPATH=/tmp/py python tools/make_icons.py "$@"' sh "$@"
