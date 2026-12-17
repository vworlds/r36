#!/usr/bin/env bash
# Makes the console's boot picture (logo.bmp: 1024x768, 24-bit BMP, shown by U-Boot and the kernel) from any
# picture. A picture of another shape fills the height (or the width) and a blurred, darker copy of itself fills
# the rest.
#
#   ./boot-logo.sh <picture> <out.bmp>              then: BOOT_LOGO=<out.bmp> ./stage.sh
#   ./boot-logo.sh <picture> --console [user@host]  puts it on a running console's boot partition (sudo; the
#                                                   password is read from stdin, e.g. < password-file)
#
# Keep personal pictures out of the repository: pass them by path.
set -euo pipefail

die() { echo "boot-logo: $*" >&2; exit 1; }
[[ $# -ge 2 ]] || die "usage: $0 <picture> <out.bmp> | $0 <picture> --console [user@host]"
src=$(realpath "$1")
[[ -f $src ]] || die "no picture at $1"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$src" "$work/in"
docker run --rm -u "$(id -u):$(id -g)" -v "$work:/w" python:3.12-slim sh -c '
pip install -q --no-cache-dir --target /tmp/py pillow >/dev/null 2>&1
PYTHONPATH=/tmp/py python - <<EOF
from PIL import Image, ImageFilter, ImageEnhance
W, H = 1024, 768
im = Image.open("/w/in").convert("RGB")
scale = min(W / im.width, H / im.height)            # the whole picture fits
fit = im.resize((round(im.width * scale), round(im.height * scale)), Image.LANCZOS)
cover = max(W / im.width, H / im.height)            # the background covers the screen
bg = im.resize((round(im.width * cover), round(im.height * cover)), Image.LANCZOS)
bg = bg.crop(((bg.width - W) // 2, (bg.height - H) // 2, (bg.width - W) // 2 + W, (bg.height - H) // 2 + H))
bg = ImageEnhance.Brightness(bg.filter(ImageFilter.GaussianBlur(24))).enhance(0.45)
bg.paste(fit, ((W - fit.width) // 2, (H - fit.height) // 2))
bg.save("/w/logo.bmp")
bg.save("/w/preview.png")
EOF' || die "could not convert the picture (is Docker running?)"
[[ $(stat -c %s "$work/logo.bmp") == 2359350 ]] || die "unexpected BMP size"

if [[ $2 == --console ]]; then
    host=${3:-dev@r36-dev.local}
    scp -q "$work/logo.bmp" "$host:/tmp/r36-logo.bmp"
    # /flash is the boot partition, mounted read-only: open it, copy both logos, close it
    ssh -x "$host" "sudo -S -p '' sh -c 'mount -o remount,rw /flash && cp /tmp/r36-logo.bmp /flash/logo.bmp &&
        cp /tmp/r36-logo.bmp /flash/logo_kernel.bmp && sync; mount -o remount,ro /flash; rm -f /tmp/r36-logo.bmp;
        cmp -s /flash/logo.bmp /flash/logo_kernel.bmp'" || die "could not write the console's boot partition"
    echo "boot-logo: installed on $host (shows at the next boot)"
else
    cp "$work/logo.bmp" "$2"
    cp "$work/preview.png" "${2%.bmp}.png"
    echo "boot-logo: wrote $2 (and ${2%.bmp}.png to look at)"
fi
