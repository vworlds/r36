#!/usr/bin/env bash
# stage.sh - turns the prepared vendor system (./prepare.sh) into our SD card image, out/r36-native-dev.img.gz.
#
#   DEV_HASH='$y$...' SSH_PUBLIC_KEY=~/.ssh/id_ed25519.pub ./stage.sh
#
# DEV_HASH: password hash for the `dev` user (sudo), e.g. from `mkpasswd -m yescrypt`. SSH_PUBLIC_KEY: the key
# allowed to log in as `dev` over SSH (passwords are off for SSH). BOOT_LOGO (optional): the boot picture, a
# 1024x768 24-bit BMP made by ./boot-logo.sh (kept outside the repository). See README.md.
set -euo pipefail
cd -- "$(dirname -- "$0")"
umask 077
LINUX=$PWD
BUILD=${BUILD:-$PWD/build}
OUT=${OUT:-$PWD/out}
R=$BUILD/root
D=$BUILD/debian/root
U=$R/usr/lib/systemd/system
B=$BUILD/vendor-boot
P=$BUILD/storage
S=$BUILD/sdl-arm64
: "${DEV_HASH:?Set DEV_HASH to the password hash for the dev user (mkpasswd -m yescrypt)}"
: "${SSH_PUBLIC_KEY:?Set SSH_PUBLIC_KEY to the public key allowed to log in as dev}"
KEY=$SSH_PUBLIC_KEY
test -f "$B/KERNEL" || { echo "run ./prepare.sh first" >&2; exit 1; }
# stage.sh edits build/root in place: a second run would add things twice. prepare.sh unpacks a fresh copy.
test ! -e "$BUILD/.staged" || { echo "build/root was already staged: run ./prepare.sh again first (quick: the card is cached)" >&2; exit 1; }
touch "$BUILD/.staged"
mkdir -p "$OUT"
ssh-keygen -lf "$KEY"
test -f "$S/libSDL3.so.0"
test -f "$R/usr/share/bootloader/uboot.img"

# Only prune the extracted vendor tree, never either mounted card.
rm -rf -- "$R"/{emuelec,portmaster,ee_arch,roms} "$R/usr"/{chromium,lib32,roms,local} \
  "$R/usr/lib"/{libretro,libweston-14} "$R/usr/bin"/{batocera,scripts,Codecs} \
  "$R/etc"/{emulationstation,retroarch-joypad-autoconfig} \
  "$R/usr/config"/{emuelec,emulationstation,retroarch,amiberry,dosbox,hatari,ppsspp,scummvm,skyscraper,vlc,splash} \
  "$R/usr/share"/{retroarch-assets,retroarch-overlays,libretro-database,audio_filters,video_filters,daphne,common-shaders,skyscraper,vlc}
find "$R/usr/bin" -maxdepth 1 -type f -o -maxdepth 1 -type l | while IFS= read -r path; do
  case "${path##*/}" in
    351Files|advmame*|advj|amiberry*|assets|bezels.sh|bgdc|bgdi|chromium|dosbox*|ecwolf*|emuelec*|emulationstation|emustation*|fbneo*|flycast*|freej2me*|gamelist-cleaner.sh|gmloader*|gptokeyb|hatari*|hypseus*|jzintv*|killes.sh|loading|m64p.sh|mount_romfs.sh|mupen64plus*|OpenBOR*|openbor.sh|pico8.sh|PPSSPPSDL|ppsspp.sh|ra_rclone.sh|resources|retroarch*|retrorun*|romconf.sh|rr_audio.sh|scummvm*|set_*_joy.sh|Skyscraper|skyscraper|solarus*|stella*|updatecheck.sh|vlc|cvlc|weston|yabasanshiro*) rm -f -- "$path";;
  esac
done
rm -f "$R/usr/sbin/eemount" "$R/usr/lib/ld-linux-armhf.so.3" "$R/etc/profile.d/99-emuelec.conf" "$R/etc/profile.d/adbd.sh" \
  "$R/usr/lib/tmpfiles.d/retroarch-userdirs.conf" "$R/usr/lib/tmpfiles.d/emuelec-dirs.conf" \
  "$R/usr/config"/{autostart.sh,custom_start.sh,EE_VERSION} "$R/usr/cache/shadow"
rm -rf -- "$U/emuelec.target.wants" "$U/kodi.target.wants"
rm -f "$U"/{emuelec.target,emuelec-autostart.service,emuelec-disable_small_cores.service,emustation.service,retroarch.service,tmp-assets.mount,tmp-cores.mount,tmp-database.mount,tmp-joypads.mount,tmp-overlays.mount,tmp-shaders.mount,textmode.target,shell.service} \
  "$U/textmode.target.wants/shell.service" "$U/sysinit.target.wants/usercache.service" \
  "$U/multi-user.target.wants"/{udt-hotkeys.service,wsdd2.service,pulseaudio.service}
ln -sfn multi-user.target "$U/default.target"

# Developer account, permissions, and state. Keep password hashes out of SYSTEM.
sed -i '/^dev:/d; /^sshd:/d' "$R/etc/passwd" "$R/etc/group"
printf '%s\n' 'dev:x:1000:1000:Developer:/home/dev:/bin/ash' 'sshd:x:74:74:SSH privilege separation:/var/empty:/bin/false' >> "$R/etc/passwd"
sed -i '/^export HOME="\/storage"$/d' "$R/etc/profile.d/98-busybox.conf"
printf '%s\n' 'dev:x:1000:' 'sshd:x:74:' >> "$R/etc/group"
sed -i -E '/^(audio|video|render|input|systemd-journal|netdev):/s/:([^:]*)$/\:\1,dev/; s/:,dev$/:dev/' "$R/etc/group"
rm -f "$R/etc/hostname"
printf '%s\n' r36-dev > "$R/etc/hostname"
printf '%s\n' 'R36 Linux — development console' > "$R/etc/issue"
mkdir -p "$R/home" "$P/home/dev/.ssh" "$P/.cache" "$P/.config"
install -m600 "$KEY" "$P/home/dev/.ssh/authorized_keys"
chmod 700 "$P/home/dev" "$P/home/dev/.ssh" "$P/.cache"
awk -F: -v hash="$DEV_HASH" '$1=="dev"{print "dev:" hash ":20000:0:99999:7:::";next}{print $1 ":!:20000:0:99999:7:::"}' "$R/etc/passwd" > "$P/.cache/shadow"
chmod 600 "$P/.cache/shadow"

# Real sudo. Use the matching Debian arm64 PAM components, not Debian libc.
rm -f "$R/usr/bin/sudo"
install -m4755 "$D/usr/bin/sudo" "$R/usr/bin/sudo"
cp -a "$D/usr/libexec/sudo" "$R/usr/libexec/"
for lib in libaudit.so.1 libcap-ng.so.0 libcrypt.so.1 libpam.so.0 libselinux.so.1 libpcre2-8.so.0; do
  src="$D/lib/aarch64-linux-gnu/$lib"
  if [[ ! -f $src ]]; then src="$D/usr/lib/aarch64-linux-gnu/$lib"; fi
  install -m644 "$src" "$R/usr/lib/$lib"
done
install -Dm644 "$D/lib/aarch64-linux-gnu/security/pam_unix.so" "$R/usr/lib/aarch64-linux-gnu/security/pam_unix.so"
install -Dm644 "$D/lib/aarch64-linux-gnu/security/pam_permit.so" "$R/usr/lib/aarch64-linux-gnu/security/pam_permit.so"
mkdir -p "$R/etc/pam.d"
cat > "$R/etc/pam.d/sudo" <<'EOF'
auth required pam_unix.so
account required pam_unix.so
session required pam_permit.so
EOF
cp "$R/etc/pam.d/sudo" "$R/etc/pam.d/sudo-i"
printf '%s\n' 'Defaults use_pty' 'root ALL=(ALL:ALL) ALL' 'dev ALL=(ALL:ALL) ALL' > "$R/etc/sudoers"
chmod 0440 "$R/etc/sudoers"

cat > "$U/home.mount" <<'EOF'
[Unit]
Description=Persistent home directories
RequiresMountsFor=/storage

[Mount]
What=/storage/home
Where=/home
Type=none
Options=bind
EOF
# ConnMan builds may use /var/lib directly; mount it explicitly on persistent storage.
mkdir -p "$P/.cache/connman"
cat > "$U/var-lib-connman.mount" <<'EOF'
[Unit]
Description=Persistent Wi-Fi settings
RequiresMountsFor=/storage /var

[Mount]
What=/storage/.cache/connman
Where=/var/lib/connman
Type=none
Options=bind
EOF
mkdir -p "$U/connman.service.d"
cat > "$U/connman.service.d/r36.conf" <<'EOF'
[Unit]
Requires=var-lib-connman.mount
After=var-lib-connman.mount
EOF
# R36 Studio (../studio): the console boots into the game launcher (r36-session.service, as dev). Its Terminal
# entry opens the text console on the panel (kmscon, in the vendor system), already logged in as dev
# (r36-terminal.path starts r36-login.service); `exit` goes back to the launcher. The studio's files go to
# /usr/lib/r36; `r36 console-install` puts newer copies in /storage/r36, which are used instead.
STUDIO=$LINUX/../studio
"$STUDIO/tools/r36" console-files
"$STUDIO/tools/r36" build r36 "$STUDIO/games/stars"
mkdir -p "$R/usr/lib/r36"
cp -r "$STUDIO/console/build/r36/." "$R/usr/lib/r36/"
for f in r36-session.service r36-terminal.path r36-login.service; do
  install -m644 "$STUDIO/console/systemd/$f" "$U/$f"
done
ln -sfn ../r36-session.service "$U/multi-user.target.wants/r36-session.service"
ln -sfn ../r36-terminal.path "$U/multi-user.target.wants/r36-terminal.path"
# /storage: writable by dev (upload without root); the demo game is there from the start
mkdir -p "$P/games/stars" "$P/r36" "$P/roms"
cp -r "$STUDIO/games/stars/build/r36/dist/." "$P/games/stars/"
chmod -R u=rwX,go=rX "$R/usr/lib/r36" "$P/games" "$P/r36" "$P/roms"

cat > "$R/etc/ssh/sshd_config" <<'EOF'
HostKey /storage/.cache/ssh/ssh_host_ed25519_key
PasswordAuthentication no
KbdInteractiveAuthentication no
PermitRootLogin no
PubkeyAuthentication yes
AuthenticationMethods publickey
AllowUsers dev
AllowTcpForwarding local
X11Forwarding no
Subsystem sftp /usr/lib/openssh/sftp-server
EOF
cat > "$U/sshd.service" <<'EOF'
[Unit]
Description=SSH server for development
Requires=home.mount
After=home.mount network.target

[Service]
ExecStartPre=/usr/bin/install -d -m0700 /storage/.cache/ssh
ExecStartPre=/usr/bin/install -d -m0755 /var/empty
ExecStartPre=/bin/sh -c 'test -s /storage/.cache/ssh/ssh_host_ed25519_key || /usr/bin/ssh-keygen -q -t ed25519 -N "" -f /storage/.cache/ssh/ssh_host_ed25519_key'
ExecStart=/usr/sbin/sshd -D -e
Restart=on-failure
RestartSec=2
EOF
cat > "$R/usr/lib/udev/rules.d/80-r36-devices.rules" <<'EOF'
SUBSYSTEM=="drm", KERNEL=="card[0-9]*", GROUP="video", MODE="0660"
SUBSYSTEM=="drm", KERNEL=="renderD[0-9]*", GROUP="render", MODE="0660"
KERNEL=="mali*", GROUP="video", MODE="0660"
SUBSYSTEM=="input", KERNEL=="event[0-9]*|js[0-9]*", GROUP="input", MODE="0660"
SUBSYSTEM=="sound", GROUP="audio", MODE="0660"
EOF

# Headphone routing without EmulationStation config or hardcoded event-number ordering.
cat > "$R/usr/bin/headphone_sense.sh" <<'EOF'
#!/bin/sh
last=
while :; do
  for state in /sys/devices/platform/rk817-sound/extcon/extcon*/state; do
    [ -r "$state" ] || continue
    value=$(sed -n 's/^HEADPHONE=//p' "$state")
    [ "$last" != "$value" ] || continue
    case "$value" in
      1) route=HP; legacy=3;;
      0) route=SPK; legacy=2;;
      *) continue;;
    esac
    if amixer cset name='Playback Path' "$route" >/dev/null 2>&1 || amixer cset numid=4 "$legacy" >/dev/null 2>&1; then
      last=$value
    fi
  done
  sleep 1
done
EOF
cat > "$U/odroidgoa-headphones.service" <<'EOF'
[Unit]
Description=RK817 headphone routing
After=sound.target

[Service]
ExecStart=/usr/bin/headphone_sense.sh
Restart=on-failure
EOF

install -m755 "$(readlink -f "$S/libSDL3.so.0")" "$R/usr/lib/libSDL3.so.0"
ln -sfn libSDL3.so.0 "$R/usr/lib/libSDL3.so"
install -m755 "$BUILD/sdl3-smoke" "$P/home/dev/sdl3-smoke"

# Build artifacts from regular files. Retain the vendor Rockchip raw boot stages.
rm -rf "$BUILD/image-boot"
mkdir -p "$BUILD/image-boot"
for f in KERNEL rk3326-evb-lp3-v12-linux.dtb boot.ini; do
  cp "$B/$f" "$BUILD/image-boot/"
done
cp "$B"/*.bmp "$BUILD/image-boot/"
if [[ -n ${BOOT_LOGO:-} ]]; then   # our boot picture instead of the vendor's
  [[ $(stat -c %s "$BOOT_LOGO") == 2359350 ]] || { echo "BOOT_LOGO must be a 1024x768 24-bit BMP (./boot-logo.sh)" >&2; exit 1; }
  cp "$BOOT_LOGO" "$BUILD/image-boot/logo.bmp"
  cp "$BOOT_LOGO" "$BUILD/image-boot/logo_kernel.bmp"
fi
mkdir -p "$BUILD/image-boot/extlinux"
fat_id=$(openssl rand -hex 4 | tr '[:lower:]' '[:upper:]')
data_id=$(cat /proc/sys/kernel/random/uuid)
for conf in "$B"/extlinux/*.conf; do
  sed -E "s/LABEL EmuELEC/LABEL R36 Dev/; s/boot=UUID=[^ ]+/boot=UUID=${fat_id:0:4}-${fat_id:4:4}/; s/disk=UUID=[^ ]+/disk=UUID=$data_id/; s/ quiet / /" "$conf" > "$BUILD/image-boot/extlinux/$(basename "$conf")"
done
fakeroot -- bash -eu -c '
  chown -hR 0:0 "$1" "$2"
  chown 0:81 "$1/usr/lib/dbus/dbus-daemon-launch-helper"
  chmod 4750 "$1/usr/lib/dbus/dbus-daemon-launch-helper"
  chmod 4755 "$1/usr/bin/sudo" "$1/usr/bin/busybox"
  chmod 0755 "$1" "$1/home" "$2/home"
  chown -hR 1000:1000 "$2/home/dev" "$2/games" "$2/r36" "$2/roms"
  mksquashfs "$1" "$4/image-boot/SYSTEM" -noappend -comp lzo -processors 6 -no-progress -quiet
  rm -f "$4/storage.ext4"
  truncate -s 768M "$4/storage.ext4"
  mkfs.ext4 -q -F -O ^orphan_file -m 0 -L STORAGE -U "$3" -d "$2" "$4/storage.ext4"
  # mkfs -d does not copy the top folder'"'"'s owner and mode: /storage is root:dev, writable by dev
  debugfs -w -R "sif / gid 1000" "$4/storage.ext4" >/dev/null 2>&1
  debugfs -w -R "sif / mode 040775" "$4/storage.ext4" >/dev/null 2>&1
' bash "$R" "$P" "$data_id" "$BUILD"
(cd "$BUILD/image-boot" && md5sum KERNEL > KERNEL.md5 && md5sum SYSTEM > SYSTEM.md5)
rm -f "$BUILD/boot.fat"
truncate -s 1280M "$BUILD/boot.fat"
mkfs.vfat -F32 -h 32768 -i "$fat_id" -n EMUELEC "$BUILD/boot.fat"
MTOOLS_SKIP_CHECK=1 mcopy -s -i "$BUILD/boot.fat" "$BUILD"/image-boot/* ::/
img=$BUILD/r36-native-dev.img
rm -f "$img"
truncate -s 2064M "$img"
sfdisk "$img" <<'EOF'
label: dos
unit: sectors

start=32768, size=2621440, type=c, bootable
start=2654208, size=1572864, type=83
EOF
for stage in idbloader:64 uboot:16384 trust:24576; do
  dd if="$R/usr/share/bootloader/${stage%:*}.img" of="$img" bs=512 seek="${stage#*:}" conv=notrunc status=none
done
dd if="$BUILD/boot.fat" of="$img" bs=1M seek=16 conv=notrunc,sparse status=none
dd if="$BUILD/storage.ext4" of="$img" bs=1M seek=1296 conv=notrunc,sparse status=none
gzip -1c "$img" > "$OUT/r36-native-dev.img.gz.tmp"
mv "$OUT/r36-native-dev.img.gz.tmp" "$OUT/r36-native-dev.img.gz"
(cd "$OUT" && sha256sum r36-native-dev.img.gz > SHA256SUMS)
echo "stage: wrote $OUT/r36-native-dev.img.gz"
