# The R36 console image

The R36 handheld (RK3326, 4× Cortex-A35, 1 GB RAM, Mali-G31, 1024x768) ships with an EmuELEC card. This folder
turns that card's system into a small development image: no emulators or frontends, a `dev` user with sudo,
SSH with keys only, Wi-Fi settings that survive reboots, and an on-screen login. The R36 Studio game launcher
runs on top of it (`../studio`).

## What you need

- The R36's **original card** (EmuELEC 4.7-Nexus_devel_20260810143312), or at least the files of its first
  partition (FAT, label `EMUELEC`): `SYSTEM`, `KERNEL`, the `.dtb`, `boot.ini`, the `.bmp` images and
  `extlinux/`. `prepare.sh` checks them against known checksums. They are the vendor's files and are not in this
  repository.
- Linux (x86_64) with Docker and: `squashfs-tools fakeroot dosfstools mtools e2fsprogs fdisk openssl curl dpkg`.
- An SSH key pair for logging in to the console, and a password for `dev` (used by sudo on the console).

## Build an image

```
CARD=/media/$USER/EMUELEC ./prepare.sh      # once: copies the card's files to build/card, unpacks the
                                            # system, downloads Debian packages, builds SDL3 (in Docker)
DEV_HASH=$(mkpasswd -m yescrypt) SSH_PUBLIC_KEY=~/.ssh/id_ed25519.pub ./stage.sh
```

The boot picture (shown by U-Boot and the kernel while the console starts) can be any picture of yours:
`./boot-logo.sh picture.jpg out/boot-logo.bmp` makes it (1024x768, a portrait picture gets blurred sides), then
`BOOT_LOGO=out/boot-logo.bmp` on the `stage.sh` line uses it. To change it on a running console without a new
card: `./boot-logo.sh picture.jpg --console < password-file` (it remounts the boot partition with sudo).
Personal pictures stay outside the repository (`out/` is not in git).

`stage.sh` writes `out/r36-native-dev.img.gz` (about 270 MB) and `out/SHA256SUMS`. Write it to a card (all of
the card's data is replaced):

```
gzip -dc out/r36-native-dev.img.gz | sudo dd of=/dev/sdX bs=4M conv=fsync status=progress
```

`BUILD=...` and `OUT=...` move the work folders (defaults `build/` and `out/`; both are ignored by git). To build
again, run `prepare.sh` again first (`stage.sh` changes the unpacked system in place; the card is cached in
`build/card`, so this takes about a minute).

## What prepare.sh and stage.sh do

`prepare.sh` (inputs, all checked against pinned checksums):

| Input | From | Into |
|---|---|---|
| Vendor system (`SYSTEM`, squashfs, 1 GB) and boot files | the original card | `build/card`, unpacked to `build/root`, boot files in `build/vendor-boot` |
| `sudo` and its PAM libraries (EmuELEC's busybox has no real sudo) | Debian 12 arm64 packages (deb.debian.org, or snapshot.debian.org) | `build/debian/root` |
| SDL 3.2.28 (KMSDRM, GLES, ALSA) and the SDL3 smoke test (`sdl3-smoke.c`) | the SDL release, compiled in Docker (`docker/`) | `build/sdl-arm64`, `build/sdl3-smoke` |

`stage.sh` then edits `build/root` and assembles the card:

- removes the emulators, EmulationStation, RetroArch, Chromium, Kodi bits and their services;
- adds the `dev` user (groups audio, video, render, input), real `sudo`, the SSH server (keys only, host key
  kept on the storage partition) and udev rules for the GPU, input and sound devices;
- keeps `/home` and the Wi-Fi settings (`/var/lib/connman`) on the writable `STORAGE` partition, and lets the
  `netdev` group (so `dev`) manage the network through ConnMan, for the launcher's Configuration app
  (`studio/console/r36-connman.conf` in `/etc/dbus-1/system.d`), and run two helpers as root without a password:
  `/usr/lib/r36/bin/r36-known` (the saved Wi-Fi networks, also out of range; never their passwords) and
  `/usr/lib/r36/bin/r36-bootmode` (restart in a USB mode, below);
- loads the Wi-Fi driver (`r36-wifi-driver.service`; the vendor did it in a script that is removed) and gives
  `wlan0` a fixed MAC address made from the board's serial number: the driver picks a random one at every load,
  and ConnMan names saved networks after it, so they were forgotten at every boot. Networks saved under an older
  address are moved to the fixed one;
- boots its own device tree, `r36.dtb` (`r36-boot.py dtb`): the vendor's with the SD slot in plain high-speed mode
  (50 MHz, 3.3 V, about 22 MB/s) instead of UHS SDR104 (100 MHz, 1.8 V). In SDR104 the kernel's tuning failed at
  random (`mmc1: tuning execution failed: -5`, about one boot in three with a SanDisk 128 GB card); with no card the
  initramfs stops in its debug shell, which this screen does not show, so the console hung on the boot picture just
  after the rumble. The vendor's `.dtb` stays on the card, unused;
- adds the two USB modes (next section): a device tree whose OTG port may be a USB device (`r36-usblink.dtb`,
  `r36-boot.py dtb ... otg`: also `dr_mode` "host" -> "otg"), their boot files and `r36-usb-link.service`;
- lets `dev` set the CPU's lowest speed (`scaling_min_freq`, by `r36-session.service` when it starts), so games choose
  their power (`R36SetPower`) without root;
- keeps the system log across boots only when Configuration > Keep logs is on (`r36-keep-logs.service`, the flag
  `/storage/r36/keep-logs`; at most 10 MB in `/storage/.cache/journal`): for finding problems, off by default to
  spare the card;
- routes sound to the headphones when they are plugged in;
- starts `r36-login.service`: a login on the screen through kmscon (Spanish keyboard layout);
- installs SDL3 in the system and the smoke test in `/home/dev`;
- builds the card: the vendor bootloader stages, a FAT boot partition `R36_BOOT` (kernel, device tree, `SYSTEM`
  squashfs) and an ext4 partition `R36_DATA` (768 MB in the image), mounted as `/storage`. The labels differ from the original
  card's (`EMUELEC`, `STORAGE`) so a laptop never mixes them up; the boot finds them by UUID.

The first start grows `/storage` to the whole card (`r36-grow-storage`, about a second, while the console already works),
so the image stays small and fits any card. It does it once (`/storage/.r36-grown`); after a power cut in the middle, the
next start finishes it. `journalctl -u r36-grow-storage` says what it did.

The system partition is read-only (squashfs). Everything that changes lives in `/storage`: home folders, Wi-Fi,
SSH host keys, and R36 Studio's launcher (`/storage/r36`) and games (`/storage/games`). `/storage` belongs to
`root:dev` and is writable by `dev`, so files can be uploaded without root.

The console boots into R36 Studio's game launcher (`r36-session.service`, running as `dev`; the files come from
`../studio`, which `stage.sh` builds with Docker, so the studio's Docker images are needed too). Star Catcher
(github.com/vworlds/r36-star-catcher, downloaded by `r36 examples`) is preinstalled. The launcher's **Terminal** entry opens the text console on the screen, already logged in as
`dev`; `exit` goes back to the launcher.

## USB modes (Configuration > Connect to a computer, Write a new card image)

The console has two USB-C ports: one only charges, the other (OTG, where a keyboard goes) is wired to the chip's
dual-role USB controller, which the vendor's device tree makes host only. Each mode lasts one boot: Configuration runs
`r36-bootmode link|disk`, which copies `extlinux/r36-usblink.conf` or `r36-usbdisk.conf` over
`extlinux/extlinux.conf` and restarts. Both boot `r36-usblink.dtb`; early in that boot `r36-usb-link.service` copies
`extlinux/r36.conf` (the normal boot) back, so the next boot is normal, and then:

- **USB link**: the OTG port is a USB serial port (product "R36 USB link") with one SSH server session at a time on
  it (`r36-usb-serve`, after a short handshake with the laptop). On the laptop, `r36 --usb <command>` goes through
  it (`studio/tools/r36-usb-proxy`; run `r36 usb-setup` once so ModemManager leaves the port alone). About 6 MB/s,
  three times Wi-Fi. A USB network (RNDIS) was tried first: it stalled after a few packets.
- **USB disk** (`r36.usb=disk` on the kernel command line): the launcher stops, `/storage` becomes read-only and the
  whole card is a USB drive ("R36 Console card"); `r36 flash` writes an image to it (about 17 MB/s read). The
  kernel and the USB function run from memory, so writing over the card does not stop them. The screen is the
  Configuration app's USB disk screen (what the computer has written so far); its A restarts the console.

U-Boot cannot do this itself: it boots `extlinux.conf` only (its distro boot finds `boot.scr` with `load`, which this
build lacks), its `ums` mode (reboot-mode magic 0x5242C30C in PMU GRF 0xff010200) never showed up on USB, and the
`loader` reboot mode lands in the boot ROM's Maskrom, where the SD card needs a vendor loader. Rebinding the USB
gadget while Linux runs left the controller deaf to the laptop: set it up once per boot.

If a card does not start after a change to its boot files: put it in the laptop and copy `extlinux/r36.conf` over
`extlinux/extlinux.conf`.

## After the first boot

- Connect it to Wi-Fi (Configuration in the launcher, or Terminal and `connmanctl`), find its address (the launcher shows
  it, or `ip addr`) and check `ssh dev@<address>` from the laptop.
- Newer launcher and scripts from the studio: `cd ../studio && R36_HOST=dev@<address> tools/r36 console-install`.
  See `../studio/docs/getting-started.md`.

## Not done yet

- `r36-grow-storage` is tested on card images in a file, not yet in an image started on the console: check it in the next one
  (`df -h /storage`). The console currently in use has 20 GB, grown by hand with the same commands.
- The console currently in use runs an image from before `r36-login.service` gained the Spanish keyboard layout.
