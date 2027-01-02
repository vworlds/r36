#!/usr/bin/env bash
# stage.sh - turns the prepared vendor system (./prepare.sh) into our SD card image, out/r36-native-dev.img.gz.
#
#   DEV_HASH='$y$...' SSH_PUBLIC_KEY=~/.ssh/id_ed25519.pub ./stage.sh
#
# DEV_HASH: password hash for the `dev` user (sudo), e.g. from `mkpasswd -m yescrypt`. SSH_PUBLIC_KEY: the key
# allowed to log in as `dev` over SSH (passwords are off for SSH). BOOT_LOGO (optional): the boot picture, a
# 1024x768 24-bit BMP made by ./boot-logo.sh (kept outside the repository). See README.md. R36_TIMEZONE (optional): the time zone
# of a new card, e.g. Europe/Paris (UTC without it).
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
# dev may run two things as root without a password, both for the Configuration app and both in the read-only system
# partition: the list of saved Wi-Fi networks (r36-known; it never prints a password) and the restart into a USB
# mode (r36-bootmode)
printf '%s\n' 'Defaults use_pty' 'root ALL=(ALL:ALL) ALL' 'dev ALL=(ALL:ALL) ALL' \
  'dev ALL=(root) NOPASSWD: /usr/lib/r36/bin/r36-known' \
  'dev ALL=(root) NOPASSWD: /usr/lib/r36/bin/r36-bootmode' > "$R/etc/sudoers"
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
# The system log is kept across boots only when Configuration > "Keep logs" is on (the flag /storage/r36/keep-logs, which
# dev may write): it is for debugging (a boot that hangs), and writing it wears the SD card. Off, the log stays in
# RAM and an old one is removed. journald.conf caps it at 10 MB.
cat > "$U/r36-keep-logs.service" <<'UNIT'
[Unit]
Description=Keep the system log on /storage (Configuration > Keep logs)
DefaultDependencies=no
RequiresMountsFor=/storage
Before=systemd-journal-flush.service sysinit.target

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/sbin/r36-keep-logs

[Install]
WantedBy=sysinit.target
UNIT
mkdir -p "$U/sysinit.target.wants"
ln -sfn ../r36-keep-logs.service "$U/sysinit.target.wants/r36-keep-logs.service"
cat > "$R/usr/sbin/r36-keep-logs" <<'SCRIPT'
#!/bin/sh
J=/storage/.cache/journal
if [ -f /storage/r36/keep-logs ]; then
  mkdir -p $J /var/log/journal
  mount --bind $J /var/log/journal
else
  rm -rf $J
fi
SCRIPT
chmod 755 "$R/usr/sbin/r36-keep-logs"
# The Wi-Fi chip (Rockchip RK915) needs its driver loaded by hand: the vendor did it in emuelec_autostart.sh,
# which is removed above. Without it ConnMan has no Wi-Fi device ("wifi is not available").
cat > "$U/r36-wifi-driver.service" <<'UNIT'
[Unit]
Description=Wi-Fi driver (RK915)
DefaultDependencies=no
After=systemd-modules-load.service
Before=connman.service network-pre.target
Wants=network-pre.target
RequiresMountsFor=/storage

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/sbin/r36-wifi-driver

[Install]
WantedBy=multi-user.target
UNIT
ln -sfn ../r36-wifi-driver.service "$U/multi-user.target.wants/r36-wifi-driver.service"
# The driver picks a random MAC address at every load (its mac_addr option is never read; the address it asks the
# kernel for is not in this board's vendor storage), and ConnMan names saved networks after the MAC
# (wifi_<mac>_<ssid>_<security>): they were forgotten at every boot. So wlan0 gets a fixed MAC, made from the
# board's serial number (locally administered: 02:...), before ConnMan starts, and networks saved under an older MAC
# are moved to it (the newest copy wins), so none is lost or listed twice.
cat > "$R/usr/sbin/r36-wifi-driver" <<'SCRIPT'
#!/bin/sh
grep -q "^rk915 " /proc/modules || insmod /usr/lib/modules/rk915.ko || exit 1
serial=$(sed -n 's/^Serial[[:space:]]*: //p' /proc/cpuinfo)
[ -n "$serial" ] || exit 0
mac=$(printf %s "$serial" | md5sum | sed 's/^\(..\)\(..\)\(..\)\(..\)\(..\).*/02:\1:\2:\3:\4:\5/')
for i in $(seq 1 50); do [ -e /sys/class/net/wlan0 ] && break; sleep 0.1; done
[ -e /sys/class/net/wlan0 ] || { echo "no wlan0"; exit 0; }
if [ "$(cat /sys/class/net/wlan0/address)" != "$mac" ]; then
  ip link set wlan0 down
  ip link set wlan0 address "$mac" || exit 0
fi
C=/storage/.cache/connman
new=$(echo "$mac" | tr -d :)
for d in "$C"/wifi_*_*; do
  [ -d "$d" ] || continue
  id=${d##*/}; rest=${id#wifi_*_}; old=${id#wifi_}; old=${old%%_*}
  [ "$old" = "$new" ] && continue
  t="$C/wifi_${new}_$rest"
  if [ -e "$t" ] && ! [ "$d/settings" -nt "$t/settings" ]; then rm -rf "$d"; continue; fi
  rm -rf "$t"
  sed -i "s/^\[wifi_${old}_/[wifi_${new}_/" "$d/settings"
  mv "$d" "$t"
  echo "moved $id to wifi_${new}_$rest"
done
exit 0
SCRIPT
chmod 755 "$R/usr/sbin/r36-wifi-driver"
# The image's data partition is small (quick to write, fits any card): the first start grows it to the whole card, while
# the console is already being used. Not in the USB disk mode, where a computer writes the card.
install -m755 "$LINUX/r36-grow-storage" "$R/usr/sbin/r36-grow-storage"
cat > "$U/r36-grow-storage.service" <<'UNIT'
[Unit]
Description=Grow /storage to the whole card (first start)
RequiresMountsFor=/storage
ConditionPathExists=!/storage/.r36-grown
ConditionKernelCommandLine=!r36.usb=disk

[Service]
Type=oneshot
ExecStart=/usr/sbin/r36-grow-storage

[Install]
WantedBy=multi-user.target
UNIT
ln -sfn ../r36-grow-storage.service "$U/multi-user.target.wants/r36-grow-storage.service"
# USB modes, each for one boot, chosen in Configuration (r36-bootmode copies extlinux/r36-usblink.conf or r36-usbdisk.conf
# over extlinux.conf and restarts). Their device tree lets the OTG port be a USB device (the vendor's is host only),
# and this service puts extlinux.conf back first (so the next boot is normal), then:
# - USB link: the port becomes a USB serial port with SSH on it, for `r36 --usb` on the laptop (no Wi-Fi needed).
#   Serial, not a USB network: RNDIS stalled after a few packets from the laptop.
# - USB disk (r36.usb=disk on the kernel command line): the launcher stops, the filesystems become read-only and the
#   whole card is a USB drive, to write a new image (`r36 flash`). The kernel and the USB function run from memory,
#   so writing over the card does not stop them. U-Boot's own `ums` did not show up on USB.
cat > "$U/r36-usb-link.service" <<'UNIT'
[Unit]
Description=USB link or USB disk on the OTG port (only in those boots)
After=sshd.service

[Service]
ExecStart=/usr/sbin/r36-usb-link
Restart=on-failure
RestartSec=2

[Install]
WantedBy=multi-user.target
UNIT
ln -sfn ../r36-usb-link.service "$U/multi-user.target.wants/r36-usb-link.service"
cat > "$R/usr/sbin/r36-usb-link" <<'SCRIPT'
#!/bin/sh
[ "$(tr -d '\0' < /proc/device-tree/usb@ff300000/dr_mode 2>/dev/null)" = otg ] || exit 0
E=/flash/extlinux
if [ -f $E/r36.conf ] && ! cmp -s $E/r36.conf $E/extlinux.conf; then   # one boot only
  mount -o remount,rw /flash && cp $E/r36.conf $E/extlinux.conf && sync
  mount -o remount,ro /flash
fi
mode=link
grep -q "r36.usb=disk" /proc/cmdline && mode=disk
card=$(awk '$2 == "/flash" {print $1}' /proc/mounts | sed 's/p[0-9]*$//')   # the whole card: /dev/mmcblk1
G=/sys/kernel/config/usb_gadget/r36
grep -q " /sys/kernel/config " /proc/mounts || mount -t configfs none /sys/kernel/config
if [ ! -d $G ]; then
  serial=$(sed -n 's/^Serial[[:space:]]*: //p' /proc/cpuinfo)
  mkdir -p $G/strings/0x409 $G/configs/c.1/strings/0x409
  echo 0x1d6b > $G/idVendor; echo 0x0104 > $G/idProduct; echo 0x0200 > $G/bcdUSB
  echo "$serial" > $G/strings/0x409/serialnumber
  echo "R36 Studio" > $G/strings/0x409/manufacturer
  echo "R36 USB $mode" > $G/strings/0x409/product
  echo "$mode" > $G/configs/c.1/strings/0x409/configuration
  echo 250 > $G/configs/c.1/MaxPower
  if [ $mode = disk ]; then
    systemctl stop r36-session
    sync
    for i in 1 2 3 4 5; do mount -o remount,ro /storage && break; sleep 1; done
    mkdir -p $G/functions/mass_storage.usb0
    echo 0 > $G/functions/mass_storage.usb0/lun.0/removable
    printf '%-8s%-16s%-4s' R36 "Console card" 0100 > $G/functions/mass_storage.usb0/lun.0/inquiry_string
    echo "$card" > $G/functions/mass_storage.usb0/lun.0/file
    ln -s $G/functions/mass_storage.usb0 $G/configs/c.1/
  else
    mkdir -p $G/functions/acm.usb0
    ln -s $G/functions/acm.usb0 $G/configs/c.1/
  fi
  echo peripheral > /sys/devices/platform/ff2c0000.syscon/ff2c0000.syscon:usb2-phy@100/otg_mode || true
  echo ff300000.usb > $G/UDC
fi
if [ $mode = disk ]; then   # Configuration shows the USB disk screen in this boot; its A restarts the console
  rm -f /tmp/r36/usbdisk.restart
  mkdir -p /tmp/r36
  while :; do
    R36_RUN=/tmp/r36 R36_CARD=${card#/dev/} /usr/lib/r36/system/configuration/game > /run/r36-usbdisk.log 2>&1
    [ -f /tmp/r36/usbdisk.restart ] && exec systemctl reboot
    sleep 1
  done
fi
for i in $(seq 1 50); do [ -e /dev/ttyGS0 ] && break; sleep 0.1; done
# One SSH session at a time on the serial port
while :; do
  /usr/sbin/r36-usb-serve < /dev/ttyGS0 > /dev/ttyGS0 2>> /run/r36-usb-link.log
  sleep 0.2
done
SCRIPT
# A session: the port in raw mode (there is no stty here), then the laptop's handshake (studio/tools/r36-usb-proxy
# sends R36SYNC until it reads R36OK, then R36GO), so bytes left on the port from an earlier session never reach
# sshd, then sshd -i on the same port.
cat > "$R/usr/sbin/r36-usb-serve" <<'SCRIPT'
#!/usr/bin/env python3
import os
import sys
import tty

tty.setraw(0)


def wait_for(word):
    seen = b''
    while not seen.endswith(word):
        c = os.read(0, 1)
        if not c:
            sys.exit(1)
        seen = (seen + c)[-16:]


wait_for(b'R36SYNC\n')
os.write(1, b'R36OK\n')
wait_for(b'R36GO\n')
os.execv('/usr/sbin/sshd', ['sshd', '-i', '-e'])
SCRIPT
chmod 755 "$R/usr/sbin/r36-usb-link" "$R/usr/sbin/r36-usb-serve"
# The clock: once a day (and two minutes after it starts) the console asks the time over Wi-Fi and stores it in the
# hardware clock, which keeps it while the console is off. A second of work; nothing happens when it is offline.
cat > "$U/r36-time-sync.service" <<'UNIT'
[Unit]
Description=Ask the time over the network and keep it in the hardware clock

[Service]
Type=oneshot
TimeoutStartSec=40
Nice=19
ExecStart=/usr/sbin/ntpd -n -q -p 0.pool.ntp.org -p 1.pool.ntp.org
ExecStartPost=/usr/sbin/hwclock -w -u
UNIT
cat > "$U/r36-time-sync.timer" <<'UNIT'
[Unit]
Description=Once a day: the time over the network

[Timer]
OnBootSec=2min
OnUnitActiveSec=1d
AccuracySec=1h

[Install]
WantedBy=timers.target
UNIT
ln -sfn ../r36-time-sync.timer "$U/timers.target.wants/r36-time-sync.timer"
# The time zone of a new card (tz-data.service reads it), e.g. R36_TIMEZONE=Europe/Paris. Without it: UTC.
if [ -n "${R36_TIMEZONE:-}" ]; then
  [ -f "$R/usr/share/zoneinfo/$R36_TIMEZONE" ] || { echo "R36_TIMEZONE: there is no $R36_TIMEZONE in the image's zoneinfo" >&2; exit 1; }
  printf 'TIMEZONE=%s\n' "$R36_TIMEZONE" > "$P/.cache/timezone"
fi
# A new card starts with Wi-Fi on (ConnMan's own default is off, with only wired networking enabled)
printf '%s\n' '[global]' 'OfflineMode=false' '' '[WiFi]' 'Enable=true' 'Tethering=false' > "$P/.cache/connman/settings"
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
"$STUDIO/tools/r36" examples star-catcher   # its own repository; downloaded if it is not there
"$STUDIO/tools/r36" build r36 "$STUDIO/examples/star-catcher"
mkdir -p "$R/usr/lib/r36"
cp -r "$STUDIO/console/build/r36/." "$R/usr/lib/r36/"
for f in r36-session.service r36-terminal.path r36-login.service; do
  install -m644 "$STUDIO/console/systemd/$f" "$U/$f"
done
ln -sfn ../r36-session.service "$U/multi-user.target.wants/r36-session.service"
ln -sfn ../r36-terminal.path "$U/multi-user.target.wants/r36-terminal.path"
# the Configuration app (as dev) manages the network through ConnMan: airplane mode, Wi-Fi scans, connecting
install -m644 "$STUDIO/console/r36-connman.conf" "$R/etc/dbus-1/system.d/r36-connman.conf"
# /storage: writable by dev (upload without root); the demo game is there from the start
mkdir -p "$P/games/stars" "$P/r36" "$P/roms"
cp -r "$STUDIO/examples/star-catcher/build/r36/dist/." "$P/games/stars/"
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
# The stick lights (WS2812 LEDs on SPI): games drive them (studio/sdk/src/lights.c).
SUBSYSTEM=="spidev", KERNEL=="spidev1.0", GROUP="video", MODE="0660"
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
for f in KERNEL rk3326-evb-lp3-v12-linux.dtb; do
  cp "$B/$f" "$BUILD/image-boot/"
done
# Our device trees (r36-boot.py): the SD slot in plain high-speed mode (the fast UHS modes failed their tuning at
# random, and the boot then hung); the USB modes' one also lets the OTG controller be a USB device (vendor: host only).
# The vendor's file stays on the card, unused.
"$LINUX/r36-boot.py" dtb "$B/rk3326-evb-lp3-v12-linux.dtb" "$BUILD/image-boot/r36.dtb"
"$LINUX/r36-boot.py" dtb "$B/rk3326-evb-lp3-v12-linux.dtb" "$BUILD/image-boot/r36-usblink.dtb" otg
cp "$B"/*.bmp "$BUILD/image-boot/"
if [[ -n ${BOOT_LOGO:-} ]]; then   # our boot picture instead of the vendor's
  [[ $(stat -c %s "$BOOT_LOGO") == 2359350 ]] || { echo "BOOT_LOGO must be a 1024x768 24-bit BMP (./boot-logo.sh)" >&2; exit 1; }
  cp "$BOOT_LOGO" "$BUILD/image-boot/logo.bmp"
  cp "$BOOT_LOGO" "$BUILD/image-boot/logo_kernel.bmp"
fi
mkdir -p "$BUILD/image-boot/extlinux"
fat_id=$(openssl rand -hex 4 | tr '[:lower:]' '[:upper:]')
data_id=$(cat /proc/sys/kernel/random/uuid)
# U-Boot boots extlinux.conf (it cannot run a boot script: it has no `load` command). r36.conf is a copy of the
# normal one; r36-usblink.conf and r36-usbdisk.conf are the USB modes, which r36-bootmode copies over extlinux.conf
# for one boot (r36-usb-link puts r36.conf back)
X=$BUILD/image-boot/extlinux
sed -E "s/LABEL EmuELEC/LABEL R36 Dev/; s/boot=UUID=[^ ]+/boot=UUID=${fat_id:0:4}-${fat_id:4:4}/; s/disk=UUID=[^ ]+/disk=UUID=$data_id/; s/ quiet / /; s|FDT /rk3326-evb-lp3-v12-linux.dtb|FDT /r36.dtb|" \
  "$B/extlinux/extlinux.conf" > "$X/extlinux.conf"
cp "$X/extlinux.conf" "$X/r36.conf"
sed -E "s/^LABEL .*/LABEL R36 USB link/; s|FDT /r36.dtb|FDT /r36-usblink.dtb|" "$X/r36.conf" > "$X/r36-usblink.conf"
sed -E "s/^LABEL .*/LABEL R36 USB disk/; s/^(  APPEND .*)$/\1 r36.usb=disk/" "$X/r36-usblink.conf" > "$X/r36-usbdisk.conf"
grep -q "FDT /r36.dtb" "$X/r36.conf" && grep -q "FDT /r36-usblink.dtb" "$X/r36-usblink.conf" \
  && grep -q "r36.usb=disk" "$X/r36-usbdisk.conf" \
  || { echo "the USB mode boot files are wrong" >&2; exit 1; }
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
  mkfs.ext4 -q -F -O ^orphan_file -m 0 -L R36_DATA -U "$3" -d "$2" "$4/storage.ext4"
  # mkfs -d does not copy the top folder'"'"'s owner and mode: /storage is root:dev, writable by dev
  debugfs -w -R "sif / gid 1000" "$4/storage.ext4" >/dev/null 2>&1
  debugfs -w -R "sif / mode 040775" "$4/storage.ext4" >/dev/null 2>&1
' bash "$R" "$P" "$data_id" "$BUILD"
(cd "$BUILD/image-boot" && md5sum KERNEL > KERNEL.md5 && md5sum SYSTEM > SYSTEM.md5)
rm -f "$BUILD/boot.fat"
truncate -s 1280M "$BUILD/boot.fat"
# Our own labels, so a laptop never mistakes this card for the original EmuELEC one (EMUELEC, STORAGE): the boot
# finds its partitions by UUID
mkfs.vfat -F32 -h 32768 -i "$fat_id" -n R36_BOOT "$BUILD/boot.fat"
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
