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
- keeps `/home` and the Wi-Fi settings (`/var/lib/connman`) on the writable `STORAGE` partition;
- routes sound to the headphones when they are plugged in;
- starts `r36-login.service`: a login on the screen through kmscon (Spanish keyboard layout);
- installs SDL3 in the system and the smoke test in `/home/dev`;
- builds the card: the vendor bootloader stages, a FAT boot partition (kernel, device tree, `SYSTEM` squashfs)
  and an ext4 `STORAGE` partition (768 MB).

The system partition is read-only (squashfs). Everything that changes lives in `/storage`: home folders, Wi-Fi,
SSH host keys, and R36 Studio's launcher (`/storage/r36`) and games (`/storage/games`). `/storage` belongs to
`root:dev` and is writable by `dev`, so files can be uploaded without root.

The console boots into R36 Studio's game launcher (`r36-session.service`, running as `dev`; the files come from
`../studio`, which `stage.sh` builds with Docker, so the studio's Docker images are needed too). Star Catcher is
preinstalled. The launcher's **Terminal** entry opens the text console on the screen, already logged in as
`dev`; `exit` goes back to the launcher.

## After the first boot

- Connect it to Wi-Fi (open Terminal in the launcher, then `connmanctl`), find its address (the launcher shows
  it, or `ip addr`) and check `ssh dev@<address>` from the laptop.
- Newer launcher and scripts from the studio: `cd ../studio && R36_HOST=dev@<address> tools/r36 console-install`.
  See `../studio/docs/getting-started.md`.

## Not done yet

- The console currently in use runs an image from before `r36-login.service` gained the Spanish keyboard layout.
