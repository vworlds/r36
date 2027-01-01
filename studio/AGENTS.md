# R36 Studio

Tools for kids to make games for the R36 handheld (RK3326, 4× Cortex-A35, 1 GB RAM, Mali-G31, 1024x768) with a
coding agent. One C source builds for three targets: the laptop (x86_64, GLFW/OpenGL 3.3, in a console-shaped
window), the console (aarch64, DRM/GBM + GLES 3.2) and browsers (Emscripten/WebGL 2).

This file is for agents working on the studio itself. Agents working on a game read the game's own AGENTS.md
(copied from `template/`). Keep agent instructions in AGENTS.md files only (no tool-specific files), so Claude Code
and OpenCode both work.

## Layout

| Path | What |
|---|---|
| `sdk/include/r36.h` | The public API, documented for game authors. Change it carefully: games depend on it. |
| `sdk/include/r36_2d.h` | The 2D layer's API (Phaser-like), included by `r36.h`; its guide is `docs/2d.md` |
| `sdk/include/r36_ecs.hpp` | Flecs modules `r36::sim` (physics, contacts, events, pad) and `r36::drawing` (Sprite/Label/CameraTarget on the 2D layer), `src/ecs.cpp`; guide `docs/ecs.md`. It follows the Flecs guide in `docs/flecs/` (keep both in step) |
| `sdk/include/r36_box2d.hpp` | Module `r36::box2d`: Box2D bodies (vphysics) in pixels from `RigidBody` + `Collider`, contacts into `r36::Contacts`, Tiled layers as chains plus per-tile collision shapes; `src/box2d.cpp`; guide `docs/box2d.md` |
| `sdk/src/` | `r36.c` (loop, canvas, input, debug hooks, saves, stats), `skin.c` (console drawing + touch), `batch.c` (instanced 3D), `sfx.c` (built-in sounds), `synth.c` (the sound-recipe synthesizer, plain C) and `sounds.c` (a game's `assets/sounds.ini`, `R36PlaySound`), `text.c` (the studio font and button glyphs, `R36DrawHint`), `keyboard.c` (the on-screen keyboard), `mouse.c` (the mouse for tools that set `R36Game.mouse` and for the SDK's own pages, found while running on every platform; hints drawn with `R36DrawHint` can be clicked), `vibrate.c`, `power.c` (`R36SetPower`: the CPU's lowest speed), `simwindow.c` (the laptop window's place among other simulators), `assets2d.c`, `objects2d.c`, `camera2d.c`, `physics2d.c`, `tween2d.c`, `text2d.c`, `scenery2d.c`, `render2d.c` (the 2D layer; state in `struct World2D` in `world2d_internal.h`), `arcade.c` + `arcade.h` (the arcade physics kernel: integrate, tile collisions, bounds, separation; one plain-C implementation shared by `physics2d.c` and `r36::sim` in `ecs.cpp`, pinned by `sdk/tests/arcade_test.cpp`), `tilemap.c` (Tiled JSON maps) |
| `sdk/sounds/`, `sdk/tools/r36sfx.c` | Sound palettes (`arcade.ini`, the starter pack `r36 sound new` copies) and the laptop side of `r36 sound` (checks, WAVs, pictures; built by the CLI in Docker into `~/.cache/r36/bin`). Guide: `docs/sound.md` |
| `sdk/src/music.*`, `sdk/tools/r36music.c` | Music (`R36PlayMusic`): the engine, testable without a sound device (`sdk/tests/music_test.cpp`), and the converter behind `r36 music add`. The mixer is filled on raylib's audio thread: nothing there may free, read files or block. Guide: `docs/music.md` |
| `sdk/include/r36_character.h`, `sdk/src/character.c`, `actor.c`, `skeleton.c`, `character_editor.c`, `character_data.h` | Characters made of parts: equip, JSON and pose (`character.c`), actors: sprites composed from the atlas every frame, with all caching private (`actor.c`, reached by the 2D layer through `W2Actor`; its act machine, with layers and fallbacks, is shared by every kind of actor through `actor.h`), skeleton actors (`skeleton.c`: an `r36-skeleton` JSON file, bones, a mesh skinned on the CPU, moves with layers and draw-order keys; tests `sdk/tests/skeleton_test.cpp`), animations by name (`animations.c`: SPUM's tables, the studio's `sdk/characters/animations.json` and games' own files in the same format), and the editor any game can open (it hooks into `r36.c` with `R36InternalSetOverlay` when opened, so games that do not use characters do not link any of it). Guide: `docs/characters.md`; tests: `sdk/tests/character_test.cpp` |
| `sdk/characters/` | The parts: `art/`, `parts.txt` (names, slots, pivots), `rig.json` (SPUM's skeleton and animations). After changing any of them run `sdk/tools/make_characters.py`, which writes `parts.png` and `sdk/src/character_{data,nodes,motion}.h` (all committed). `animations.json`, the studio's own animations, needs no tool. Never rename a part: saved characters use the names. Credits: `CREDITS.md` |
| `character-editor/` | The Character Maker app, a system entry of the launcher (`r36 console-files` puts it in `system/character-editor`): saves to `$R36_CHARACTERS` or `/storage/r36/characters`; `r36 characters` opens it on a game's `assets/characters`, or on one file, in a window of its own (`R36_APP=1`: it takes the keyboard, unlike a simulator) |
| `sdk/fonts/` | The studio's font, Press Start 2P (SIL OFL 1.1, `OFL.txt`), embedded in every game by `r36.cmake` and made raylib's default (patch 6), so `DrawText` uses it everywhere |
| `sdk/tests/` | The SDK's own tests (`r36 test sdk/tests`), built like a game's: `worlds_test.cpp` (many Flecs worlds in one program, as in games' tests), `sound_test.cpp`, `tiled_test.cpp` (turned Tiled objects), `layer2d_test.cpp` (the 2D layer without a window: colliders, animations, saves), `arcade_test.cpp` (the 2D layer and Flecs physics agree step by step). Add a test here with every SDK fix |
| `sdk/cmake/` | `r36.cmake` (`r36_game()`), `raylib.cmake` (per-target flags), `toolchain-r36.cmake` |
| `sdk/third_party/raylib/` | raylib 6.2 `src/`, vendored and patched: see its `PATCHES.md` |
| `sdk/third_party/cjson/` | cJSON 1.7 (MIT), for Tiled maps |
| `sdk/third_party/flecs/`, `googletest/` | Flecs 4.2.0 (MIT, built with the addons listed in `r36.cmake`), GoogleTest 1.18 (BSD-3) for `r36 test` |
| `sdk/third_party/box2d/`, `vphysics/` | Box2D v3.2.0 (MIT) and vphysics (MIT, github.com/vworlds/vphysics: Box2D as a Flecs module), for `r36_game(BOX2D)`. vphysics is its own repository: change it there (with its tests), then copy `include/`, `src/` and `docs/physics.md` here and update its `VERSION` |
| `sdk/web/shell.html` | Page for browser builds |
| `docker/` | `r36-sdk:1` (desktop + aarch64 cross, Debian 12 = the console's glibc 2.36), `r36-sdk-web:1` (emsdk 7.0.5), `r36-screen:1` (`r36 screen`: shows a screenless computer's virtual screen, Xvfb on display :36, as a noVNC page on 127.0.0.1:6036; it has no password, so it is reached through an SSH tunnel) |
| `tools/r36` | The CLI (bash). `tools/webdrive.py` drives a page in Chrome for browser tests. `tools/r36-usb-proxy` is the ssh ProxyCommand for `r36 --usb` (the console's USB link: SSH over a USB serial port, see `../linux/README.md`) |
| `launcher/` | The boot menu, a normal r36 game. `battery.c`: the battery icon, from `/sys/class/power_supply` (`R36_POWER_SUPPLY=<folder>` gives it made-up values) |
| `tools/soundboard/` | The sound board (`r36 sound board`): an r36 app that plays a game's `assets/sounds.ini` (from `R36_SOUNDS`), groups options `name.N`, follows edits, and writes the kid's picks to `picks.txt` next to it |
| `console/` | `r36-session` (launcher ↔ game loop), `r36-run`, `r36-stop`, `r36-power` (the CPU's lowest speed: the session sets normal before every program, low when none runs; same speeds as `sdk/src/power.c`), systemd unit for the image (it also lets dev write that speed; installed on older images by `r36 console-setup`); `r36-net` (Python: airplane mode, Wi-Fi scan/connect/forget through ConnMan's D-Bus API, for the Configuration app), `r36-known` (the saved networks, also out of range: a root helper that dev may run with `sudo -n` from the image's read-only `/usr/lib/r36/bin` only; it never prints a password), `r36-bootmode` (restart in USB link or USB disk mode for one boot; same kind of root helper) and `r36-connman.conf` (the D-Bus rule that lets the `netdev` group, so dev, use ConnMan; installed by `../linux/stage.sh`) |
| `configuration/` | The Configuration app (airplane mode, Wi-Fi with the on-screen keyboard, the launcher's music, Keep logs, Restart, Turn off), a system entry built by `r36 console-files` into `system/configuration`; `last = true` in its `game.toml` keeps it at the end of the launcher. On the laptop (no `r36-net`) it shows sample networks (password `password123`) |
| `template/` | What `r36 new` copies, including the game AGENTS.md; `template-ecs/` replaces its source for `r36 new --ecs` |
| `docs/` | `getting-started.md` (setup, new games), `2d.md` (the 2D layer), `porting.md` (porting existing games), `ecs.md` (Flecs games), `box2d.md` (Box2D physics), `sound.md` (sound recipes, palettes, the sound board), `music.md` (intro and loop tunes, `r36 music add`), `characters.md` (characters made of parts, and skeleton actors), `flecs/` (the Flecs guide: rules and patterns for every Flecs game). Shown by `r36 docs` |
| `examples/` | Not in git: `tools/r36 examples` downloads the example games here, each its own repository (github.com/vworlds/r36-<name>; commit and push changes there). `star-catcher` (2D demo in plain raylib, preinstalled on the console), `hill-hopper` (Hill Hopper: the 2D layer and Flecs, with rule tests; `art/make_assets.sh` makes its sheets and Tiled map from Kenney's CC0 art in `art/kenney/`), `snails-vs-slugs` (Snails Vs Slugs: Box2D physics, Flecs and Tiled levels wider than the screen, with a per-tile collision shape and rule tests; `art/make_assets.sh` draws its pieces and writes its levels), `football-3d` (3D batch benchmark), `button-test` (input test) |

## Building and testing

Everything builds in Docker through the CLI (`tools/r36 help`). The build folder is `<game>/build/<target>`, and
the playable result is in `build/<target>/dist`.

- After changing the SDK, run `tools/r36 test sdk/tests`, and build `examples/star-catcher` for all three targets and check
  for warnings:
  `for t in desktop r36 web; do tools/r36 build $t examples/star-catcher; done`.
- `tools/r36 test --asan sdk/tests` (also for a game's tests) builds the r36 libraries and the tests with
  AddressSanitizer and UBSan (`R36_SANITIZE`; not raylib, Flecs, Box2D or GoogleTest; leak checking is off). Run it
  after touching `sdk/src`: memory bugs that plain runs miss fail it.
- CI (`.github/workflows/ci.yml`, on push and pull requests to main) runs, from a clean checkout: `r36 test` and
  `r36 test --asan` of `sdk/tests` and the examples' rule tests, and builds `examples/star-catcher` (desktop, r36, web),
  `examples/hill-hopper` (ECS) and `examples/snails-vs-slugs` (BOX2D) for r36 and web. `R36_WERROR=1` (set in CI; works
  with any `r36` command) makes warnings in the r36 libraries (`sdk/src`) errors. The Docker images are cached by
  the Dockerfiles' hash. `r36` never uses `docker -t`, so it works without a terminal.
- When several sessions work on this laptop, they share the console: hold a lease while using it, and give your simulator a
  name, `--sim=<name>` (`lease take console --as "<session name>"`, renew, release; see ../AGENTS.md).
- Laptop: `tools/r36 run --bg --sim=<name> examples/star-catcher` (silent; `--sound` to hear it), then `shot --sim=<name>`, `press`, `logs`, `stop`. The window opens
  without taking the keyboard, where that name was last moved to, or beside the ones running (`sdk/src/simwindow.c`).
- Launcher on the laptop: `tools/r36 launcher` (builds everything in `examples/` and runs `r36-session` locally).
- Browser: serve `build/web/dist`, start `google-chrome --headless=new --remote-debugging-port=9333
  --window-size=680,1000 'http://127.0.0.1:PORT/?shot'`, then `tools/webdrive.py shot x.png tap 596 638 log`.
- Console (`dev@r36-dev.local`, override with `R36_HOST`): `tools/r36 console-install`, `console-start`,
  `push <game>`, `shot`, `press`, `logs`, `status`. Games live in `/storage/games/<id>`, the launcher and scripts
  in `/storage/r36` (or the image's copy in `/usr/lib/r36`), runtime files in `/tmp/r36`. At boot systemd runs
  `r36-session.service` as `dev` (units in `console/systemd/`, installed by `../linux/stage.sh` or
  `r36 console-setup`); the launcher's Terminal entry (`console/system/terminal`) opens the text console. `/storage` is the only writable persistent partition (the
  root filesystem is a read-only squashfs built by `../linux/stage.sh`).
- After changing the 2D layer, also run `examples/hill-hopper` on the laptop and the console.
- After changing `r36_box2d` or vphysics: `r36 test` in `examples/snails-vs-slugs`, then play it on the laptop and the console.
- After changing `r36_ecs`: `r36 test` in `examples/hill-hopper` and in a fresh `r36 new --ecs` game, then play
  Hill Hopper through a death and a restart (world teardown must not crash).
- Benchmarks on the console: `tools/r36 bench <game> ["press a 0.2" ...]` pauses the session, runs the game
  without vsync (`R36_NOVSYNC=1`), prints fps, ms and `r36 status` numbers every second, and resumes. Results so
  far: `../spikes/SPIKES.md`.
- 2D renderer design (`render2d.c`, from the S11 spike): a solid pass (opaque cells of cached scenery, front to
  back, depth write, no blending) then a blended pass (everything else, back to front, depth test). All textures
  are premultiplied. Layers and tile layers are cached as 256x256 pieces in shared atlas pages. Painting a piece
  takes the console about 5 ms, so at most one a frame is painted ahead of the camera, and pieces of a tile layer
  without tiles are never painted.

## Rules

- Same behaviour on all three targets. Platform differences stay inside `sdk/src` behind `R36_TARGET_CONSOLE`,
  `R36_TARGET_DESKTOP` and `R36_TARGET_WEB` (set by `r36.cmake`). Games never need `#ifdef`s.
- No blocking calls or threads in the SDK: the web build runs frames from the browser's animation callback.
- Debug hooks are files in `$R36_RUN` (`shot.request`, `input`, `status`, `crash.log`, `sounds.reload`,
  `play.request`). Keep them plain text
  and documented in the CLI help, because agents use them over SSH.
- Performance on the Mali GPU: few draw calls (instancing), indexed meshes, render 3D at 640x480 and upscale,
  no per-frame GPU buffer creation. Check the console's fps after changes to drawing code.
- raylib changes go in `sdk/third_party/raylib/PATCHES.md`.
- Kid-facing text (launcher, template, error messages) is short, friendly and free of jargon. Text sizes are
  multiples of 8 (the pixel font); buttons are shown with `R36DrawHint` glyphs, never as letters or keys.
- Keep the docs true: when the CLI, the API or the console layout changes, update `docs/`, `template/AGENTS.md`
  and `r36 help` in the same change. Agents in other folders learn the stack only from `r36 docs`.
