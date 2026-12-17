#!/usr/bin/env bash
# prepare.sh - gets everything stage.sh needs into build/, from the original R36 card and pinned downloads.
#
#   CARD=/media/$USER/EMUELEC ./prepare.sh
#
# CARD is the mounted boot partition (FAT, label EMUELEC) of the R36's original EmuELEC card: its SYSTEM file is
# the vendor system that stage.sh trims and turns into our image. The card's files are copied to build/card the
# first time; after that the card is not needed. Every input is checked against the checksums
# below, so the result is the same on any machine. Downloads: Debian 12 packages (sudo and the PAM libraries it
# needs) and the SDL3 source. Compiling runs in Docker (docker/Dockerfile). Run it again any time: it starts over.
set -euo pipefail
cd -- "$(dirname -- "$0")"
LINUX=$PWD
BUILD=${BUILD:-$LINUX/build}
CARD=${CARD:-/media/$USER/EMUELEC}
IMAGE=r36-linux-build:1

say() { printf '\033[1mprepare:\033[0m %s\n' "$*"; }
die() { printf 'prepare: %s\n' "$*" >&2; exit 1; }

# --- the original card (EmuELEC 4.7-Nexus_devel_20260810143312, as shipped with the R36)
CARD_FILES=(
  "5b87b20864425ce562c5ad938c2b136f9957df6e55202ef46c759ba32f739028 SYSTEM"
  "6a62fa6ba2e3037488a9e9137726ec2cd73c87efa67d49ef53b7004cc67bf194 KERNEL"
  "032b902510f46aa124716e6d5641ac4d120bfe706e88fb313e208dacd05d97a9 rk3326-evb-lp3-v12-linux.dtb"
  "f45db0a7ecf046941485f42726be1c41a0ee2d6a3a6a083405dc46101fe314e0 boot.ini"
  "a5eddb45dc9f85a7b6ee2e2a6e39647e15ba9de080da9cb6dd2f76fb8739ea18 extlinux/extlinux.conf"
  "a5eddb45dc9f85a7b6ee2e2a6e39647e15ba9de080da9cb6dd2f76fb8739ea18 extlinux/rk3326-evb-lp3-v12-linux.dtb.conf"
)

# --- Debian 12 (bookworm) arm64 packages: real sudo with PAM (EmuELEC's busybox has none).
# "sha256 sha1 pool-path": deb.debian.org first; snapshot.debian.org (by sha1) once bookworm moves on.
DEBS=(
  "ced5e6abf4d088c96d08e5e2736b013817f987b7c0e93c6fc40d0fbb0d294e04 0a750f7a7ad36c7e83f2efbf389d67a476da9260 pool/main/s/sudo/sudo_1.9.13p3-1+deb12u4_arm64.deb"
  "619606427a334cba955e0afb18bf4a636df4141d32ea474a79cc512b5ca358e7 d910a3b885983b6c58a1293ee73da10781711b11 pool/main/a/audit/libaudit1_3.0.9-1_arm64.deb"
  "24e74ad29a37d2a3940b8977d11298a7afc77379ef414b561d79c64147d740e0 ebf9f6caff0a100a0c76aa86ad02b29817e0ed0c pool/main/libc/libcap-ng/libcap-ng0_0.8.3-1+b3_arm64.deb"
  "eea0ad76ea5eb507127fea0c291622ea4ecdbb71c4b9a8ed9c76ae33fc1a0127 568d1b21a6bbda60235dfea0d1ab6589c849042c pool/main/libx/libxcrypt/libcrypt1_4.4.33-2_arm64.deb"
  "f04916b56a3225cb109e1c283ebfb163524797a406148875a6871816dc8939cd ed639ce066db374dd8ca75f812127c8d8b4ee6be pool/main/p/pam/libpam0g_1.5.2-6+deb12u2_arm64.deb"
  "f6a8cc6a384205fb5bce79a0261c1c1974d587f048cfb1f0d1d2ade8c2c1ae77 e0b60974f0f3e8286e7e2c31947ade4aeb666ca2 pool/main/p/pam/libpam-modules_1.5.2-6+deb12u2_arm64.deb"
  "b2448d0a8a3db7fbeac231e7ef93811346c1fb5f96ccf6f631701d8a4eb39206 74eda827ead531d9ac93414aa1e31f63f6d99869 pool/main/p/pcre2/libpcre2-8-0_10.42-1_arm64.deb"
  "29201edf23ebae40844d6c289afdb9bba52f927d55096ed1b1cd37e040135edc 9bcfd4d12d9058e3934b57e8fe9ed58876f9a64e pool/main/libs/libselinux/libselinux1_3.4-1+b6_arm64.deb"
)

# --- SDL3, for the SDL3 smoke test and SDL3 programs on the console
SDL_VERSION=3.2.28
SDL_SHA256=1330671214d146f8aeb1ed399fc3e081873cdb38b5189d1f8bb6ab15bbc04211
SDL_URL=https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-$SDL_VERSION.tar.gz

for tool in unsquashfs sha256sum dpkg-deb curl docker; do
  command -v "$tool" >/dev/null || die "needs $tool (Debian/Ubuntu: apt install squashfs-tools dpkg curl docker.io)"
done

fetch() {   # fetch <sha256> <file> <url>...: download to file (kept if already correct), check the checksum
  local sum=$1 file=$2; shift 2
  if [[ -f $file ]] && echo "$sum  $file" | sha256sum -c --status; then return; fi
  local url
  for url in "$@"; do
    curl -fsSL --retry 3 -o "$file.part" "$url" && echo "$sum  $file.part" | sha256sum -c --status && { mv "$file.part" "$file"; return; }
  done
  rm -f "$file.part"
  die "could not download $(basename "$file") with the expected checksum"
}

# 1. The vendor system and boot files: copied from the card once (into build/card, checked), then used from there
mkdir -p "$BUILD/card/extlinux"
copy_ok=1
for entry in "${CARD_FILES[@]}"; do
  sum=${entry%% *} file=${entry#* }
  echo "$sum  $BUILD/card/$file" | sha256sum -c --status 2>/dev/null || copy_ok=0
done
if [[ $copy_ok == 0 ]]; then
  say "copying the original card's files from $CARD"
  [[ -f $CARD/SYSTEM ]] || die "no $CARD/SYSTEM: mount the original card's EMUELEC partition and set CARD"
  [[ ! -e $CARD/extlinux/r36.conf ]] || die "$CARD is an R36 Studio card, not the original EmuELEC one"
  cp "$CARD"/{SYSTEM,KERNEL,rk3326-evb-lp3-v12-linux.dtb,boot.ini} "$CARD"/*.bmp "$BUILD/card/"
  cp "$CARD"/extlinux/*.conf "$BUILD/card/extlinux/"
  for entry in "${CARD_FILES[@]}"; do
    sum=${entry%% *} file=${entry#* }
    echo "$sum  $BUILD/card/$file" | sha256sum -c --status ||
      die "$file from $CARD is not the expected file (another EmuELEC version, a changed card, or a read error: try again)"
  done
fi
rm -rf "$BUILD/vendor-boot" "$BUILD/root" "$BUILD/storage" "$BUILD/.staged"
mkdir -p "$BUILD/vendor-boot/extlinux"
cp "$BUILD"/card/{KERNEL,rk3326-evb-lp3-v12-linux.dtb,boot.ini} "$BUILD"/card/*.bmp "$BUILD/vendor-boot/"
cp "$BUILD"/card/extlinux/*.conf "$BUILD/vendor-boot/extlinux/"
say "unpacking the vendor system (1 GB)"
# As a normal user: owners become root later (fakeroot in stage.sh); the squashfs has no device nodes we need.
(umask 0; unsquashfs -q -n -no-xattrs -d "$BUILD/root" "$BUILD/card/SYSTEM") >/dev/null 2>"$BUILD/unsquashfs.log" ||
  { grep -v -iE "mknod|device|fifo|socket" "$BUILD/unsquashfs.log" | grep -q . && { cat "$BUILD/unsquashfs.log" >&2; die "unsquashfs failed"; }; }
[[ -f $BUILD/root/usr/share/bootloader/uboot.img ]] || die "the unpacked system has no bootloader images"

# 2. Debian packages
say "downloading Debian packages"
mkdir -p "$BUILD/debian/packages"
rm -rf "$BUILD/debian/root"
for entry in "${DEBS[@]}"; do
  read -r sum sha1 path <<<"$entry"
  file=$BUILD/debian/packages/$(basename "$path")
  fetch "$sum" "$file" "https://deb.debian.org/debian/$path" "https://snapshot.debian.org/file/$sha1"
  dpkg-deb -x "$file" "$BUILD/debian/root"
done

# 3. SDL3 and the smoke test, compiled in Docker
docker image inspect "$IMAGE" >/dev/null 2>&1 || { say "building the $IMAGE Docker image (first time only)"; docker build -q -t "$IMAGE" "$LINUX/docker" >/dev/null; }
say "downloading and building SDL $SDL_VERSION"
fetch "$SDL_SHA256" "$BUILD/SDL3-$SDL_VERSION.tar.gz" "$SDL_URL"
rm -rf "$BUILD/SDL3-$SDL_VERSION" "$BUILD/sdl-arm64"
tar -C "$BUILD" -xzf "$BUILD/SDL3-$SDL_VERSION.tar.gz"
docker run --rm -u "$(id -u):$(id -g)" -v "$LINUX:$LINUX" -v "$BUILD:$BUILD" -w "$BUILD" "$IMAGE" sh -euc "
  cmake -S SDL3-$SDL_VERSION -B sdl-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=$LINUX/docker/toolchain-aarch64.cmake \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF \
    -DSDL_KMSDRM=ON -DSDL_KMSDRM_SHARED=ON -DSDL_OPENGLES=ON -DSDL_OPENGL=OFF -DSDL_VULKAN=OFF \
    -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_ALSA=ON -DSDL_ALSA_SHARED=ON \
    -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_UNIX_CONSOLE_BUILD=ON > sdl-configure.log 2>&1
  cmake --build sdl-arm64 > sdl-build.log 2>&1
  aarch64-linux-gnu-gcc -O2 -Wall -o sdl3-smoke $LINUX/sdl3-smoke.c \
    -I SDL3-$SDL_VERSION/include -L sdl-arm64 -lSDL3
" || die "the SDL3 build failed (see $BUILD/sdl-configure.log and sdl-build.log)"
[[ -f $BUILD/sdl-arm64/libSDL3.so.0 && -f $BUILD/sdl3-smoke ]] || die "SDL3 or the smoke test is missing"

say "done: $BUILD is ready. Next: DEV_HASH=... SSH_PUBLIC_KEY=~/.ssh/<key>.pub ./stage.sh (see README.md)"
