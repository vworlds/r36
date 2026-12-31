# Porting a game to the R36 stack

This guide is for an agent asked to port an existing game (most often a TypeScript/JavaScript browser game) so
that it runs on the **R36 handheld**, on the **laptop** and in **web browsers**, from one C++ (or C) source. It
assumes nothing else: read it from top to bottom before writing code.

## 1. What you are porting to

- **The R36**: a handheld console. 4× Arm Cortex-A35 at 1.5 GHz, 1 GB of memory, a small Mali-G31 GPU,
  a 1024x768 screen (4:3), and **no keyboard, mouse or touch screen**: only a gamepad.

  ```
     [L1] [L2]                         [R2] [R1]
   ┌──────────────────────────────────────────────┐
   │    UP          ┌──────────────┐        X     │
   │ LEFT  RIGHT    │  1024 x 768  │     Y     A  │
   │   DOWN         │    screen    │        B     │
   │                └──────────────┘              │
   │ (left stick, L3)  SELECT  START  (right stick, R3)
   └──────────────────────────────────────────────┘
  ```
  Holding **START + SELECT** for one second always returns to the console's menu: games must not use that combo.
- **The stack**: C/C++ on **raylib 6.2** (https://www.raylib.com/cheatsheet/cheatsheet.html, every raylib function
  works) plus the **r36 library** (`r36 docs api`): game loop, R36 buttons, a scaled canvas, sound effects, saves
  and debugging hooks. One source builds for three targets: the laptop (x86_64, in a window that looks like the
  console), the R36 (aarch64) and the web (Emscripten/WebGL 2, phones too).
- **The `r36` command** (on the PATH; `r36 help`) does everything in Docker: `build`, `run`, `push`, `web`,
  `shot`, `press`, `logs`, `status`. The studio itself is at the path `r36 docs` prints; its example games (`r36 examples` downloads them) are worth
  reading: `examples/hill-hopper` (Hill Hopper: the 2D layer and Flecs, with tests), `examples/star-catcher` (a complete small 2D game in plain raylib) and
  `examples/button-test`.
- **Phaser games**: the r36 2D layer (`r36 docs 2d`) has the same concepts (scenes, sprite sheets, animations,
  Arcade physics, colliders, Tiled maps, camera follow, tweens, timers, particles) and a Phaser-to-r36 table.
  Use it for any 2D game: it is also the fast way to draw on the console. Games with their own engine (their own
  physics and entities) can use it just to draw: see "Just the renderer" there.
- **Games with entities and systems, or games that will keep growing**: port them to Flecs (`r36 docs ecs`):
  the game's rules become a module with tests (`r36 test`), and r36's modules give physics, contacts and
  drawing. Follow the Flecs guide (`r36 docs flecs`, start with `rules.md`), as `examples/hill-hopper` does.

Check the setup first: `r36 docs` must work, and `r36 status` must answer (otherwise the console is off or not on
the network: you can still port and test on the laptop, and push later).

## 2. Set up the port

1. Leave the original game untouched: it is the reference. Create the port **next to it**, in a new folder whose
   name becomes the game's id on the console (lowercase, letters, digits, `-`):
   ```
   r36 new ../<name>-r36 "<Title>" --cpp
   ```
   This copies the template: `game.toml`, `CMakeLists.txt`, `src/main.cpp`, `assets/`, `AGENTS.md`, and makes a
   git repository. (Ask the user where to put it if a sibling folder is not right.)
2. Read the port's `AGENTS.md`. It is written for a kid continuing the game later with an agent: keep it, and
   follow its rules (no threads, no blocking, test before claiming it works, commit each step).
3. Fill in `game.toml`: `title`, `author`, `description` (the console's menu shows them) and `version`. Leave
   `exec = "game"` and `icon = "icon.png"`. Add an `icon.png` (256x256 PNG) next to it: crop or scale the
   game's own art, e.g. with Python's Pillow (`python3 -c "from PIL import Image; ..."`) or ImageMagick
   (`convert sprite.png -filter point -resize 256x256 icon.png`), or draw one with raylib in a tiny program.
4. List new source files in `CMakeLists.txt`: `r36_game(SOURCES src/main.cpp src/player.cpp ...)`.

**C++ or C?** Use C++ (C++20) for ports: TypeScript classes, arrays and strings map naturally to classes,
`std::vector` and `std::string`. Exceptions and RTTI work but are not needed. Designated initializers must follow
the field order of `R36Game`: `.title, .width, .height, .pixelArt, .init, .update, .draw, .drawHud, .close`.

## 3. Understand the original before porting

Read the whole original and write down (in the port's commit message or a short `PORTING.md`):

- **Screens and states**: title, menus, play, pause, game over, high scores. How does it move between them?
- **The loop and timing**: `requestAnimationFrame`, `setInterval`, a fixed time step? Speeds in pixels per frame or
  per second?
- **Resolution**: the logical canvas size the game draws in. Does it scale or resize?
- **Entities and rules**: player, enemies, bullets, physics, collisions, levels, scoring.
- **Input**: which keys, mouse or touch actions, and what they do.
- **Assets**: images (and sprite sheets), fonts, sounds, music, level data (JSON?), and where they come from.
- **Saves**: `localStorage` keys.
- **Libraries** (`package.json`): physics, tweening, UI, sound... Each needs a C/C++ replacement or a rewrite.
- **What will not fit**: online features, text entry, mouse-only mechanics. Decide with the user how they map to a
  gamepad (see 4.4) before writing code.

## 4. How things map

### 4.1 Structure and loop

| TypeScript / browser | r36 |
|---|---|
| `requestAnimationFrame(loop)`, `setInterval` | `R36Run({.init, .update, .draw})`. Never write your own loop: the browser build needs r36 to run the frames |
| `update(dtMs)` / per-frame logic | `update(float dt)`: `dt` in **seconds**, capped at 0.1. Speeds in px/frame at 60 fps: multiply by `60 * dt` |
| Fixed time step | Accumulate `dt` in `update` and step the simulation in a loop of fixed steps |
| `setTimeout(fn, ms)` | A timer variable counted down in `update` |
| `Date.now()`, `performance.now()` | `GetTime()` (seconds, double) |
| `async` loading, `Promise`s, `onload` | Load everything synchronously in `init` |
| Classes, interfaces | C++ classes and structs; a base class with virtual `Update`/`Draw` if the original uses inheritance |
| `Array`, `Map`, `Set` | `std::vector`, `std::unordered_map`, `std::unordered_set` |
| Template strings | `TextFormat("Score %d", score)` (raylib) or `std::string` / `std::to_string` |
| `Math.random()` | `GetRandomValue(min, max)` (integers), `GetRandomValue(0, 10000) / 10000.0f` for floats |
| `Math.*` | `<cmath>`; raylib's `raymath.h` has `Vector2` maths with operators (`a + b`, `v * 2.0f`), `Clamp`, `Lerp` |
| JSON level files | Convert to C++ data in a header (`levels.h`) with a small script, or load text with `LoadFileText("assets/level1.txt")` |
| `localStorage` | One JSON file in the game's `saves/` folder: `R36LoadJson("save")` and `R36JsonInt(save, "best", 0)` at the start, `R36SaveJson("save", object)` with the whole object built again when something changes (cJSON for texts, arrays and objects). Other files: `R36SaveFile` / `R36LoadFile` |
| `console.log` | `R36Log("hp %d", hp)`: shows in `r36 logs` |
| `navigator.vibrate(ms)`, gamepad haptics | `R36Vibrate(seconds)`: the console's motor (on/off), phones in browsers, a shake on the laptop |
| gamepad light bars (DualShock/DualSense lightbar, Switch HOME LED) | `R36SetStickLight(s)`, `R36FlashStickLights`, `R36StickLightEffect`: the R36's 8 light positions around the sticks |

### 4.2 Drawing (Canvas 2D → raylib)

Phaser, or a game made of sprites and tiles: use the 2D layer (`r36 docs 2d`) instead of this table. Plain
Canvas 2D drawing maps to raylib like this:

Keep the original's coordinates: set the canvas to the original's logical size, e.g.
`R36Run({.title = "X", .width = 800, .height = 600, ...})`. r36 scales it to the screen; another shape (16:9) gets
black bars. Pixel-art games: add `.pixelArt = true` for sharp pixels. Canvases up to 1024x768 look best; draw text
and menus that must stay sharp in `drawHud` (always 1024x768 coordinates).

| Canvas 2D | raylib |
|---|---|
| `fillStyle = "#ff8800"` / `"rgba(255,0,0,0.5)"` | `GetColor(0xff8800ff)` / `Color{255, 0, 0, 128}` |
| `globalAlpha = a` | `Fade(color, a)` (and `WHITE` tinted with `Fade` for images) |
| `fillRect`, `strokeRect` | `DrawRectangleRec`, `DrawRectangleLinesEx(rect, thickness, color)` |
| Rounded rectangles | `DrawRectangleRounded(rect, roundness, segments, color)` |
| `arc` + `fill` / `stroke` | `DrawCircleV`, `DrawCircleLinesV`, `DrawCircleSector`, `DrawRing` |
| `moveTo`/`lineTo` + `stroke` | `DrawLineEx(a, b, thickness, color)`, `DrawLineStrip` |
| Filled polygons | `DrawTriangle` (counter-clockwise), `DrawTriangleFan`, `DrawPoly` (regular) |
| `drawImage(img, x, y)` | `DrawTexture(tex, x, y, WHITE)` / `DrawTextureV` |
| `drawImage(img, sx, sy, sw, sh, dx, dy, dw, dh)` | `DrawTexturePro(tex, {sx, sy, sw, sh}, {dx, dy, dw, dh}, origin, rotationDeg, WHITE)`; a negative source width flips horizontally |
| `save`, `translate`, `rotate`, `scale`, `restore` | `Camera2D` with `BeginMode2D`/`EndMode2D` for a scrolling view; for single objects `DrawTexturePro`'s origin and rotation (degrees!), or `rlPushMatrix`/`rlTranslatef`/`rlRotatef`/`rlPopMatrix` (`#include "rlgl.h"`) |
| `clearRect` / background fill | `ClearBackground(color)` at the start of `draw` |
| `canvas.width`, `canvas.height` | `R36CanvasWidth()`, `R36CanvasHeight()` (raylib's `GetScreenWidth()` is the window, bigger on the laptop) |
| Gradients | `DrawRectangleGradientV/H/Ex`, `DrawCircleGradient` |
| `fillText`, `font = "24px Arial"` | `DrawTextEx(font, text, pos, size, spacing, color)` with `LoadFontEx("assets/x.ttf", 48, nullptr, 0)` in `init` (load at the biggest size used); `DrawText` uses raylib's small pixel font |
| `measureText` | `MeasureTextEx(font, text, size, spacing)` (centre with `x - width / 2`) |
| Offscreen canvases | `LoadRenderTexture(w, h)` + `BeginTextureMode`/`EndTextureMode` (draw it flipped: negative source height) |
| `ctx.filter`, shadows, blend modes | `BeginBlendMode(BLEND_ADDITIVE)`; shadows by drawing a darker copy offset; shaders only if really needed (GLSL ES 3.0, they must compile on all three targets) |

### 4.3 Assets

Copy them into the port's `assets/` folder and load them in `init` with paths like `"assets/player.png"`. Unload in
`close`. Never load in `update`/`draw`.

`close` is also where to save progress. On the console and laptop it runs once, when the game ends. In a browser it
runs when the tab is hidden or closed (`pagehide`/`visibilitychange`), possibly more than once, and the game goes on
if the tab comes back, so there it must not free what the game still uses. Saving with `R36SaveJson` when
something changes is always safe. In browsers the `saves/` folder is kept in the browser, under the game's id (its
folder's name, or `id` in `game.toml`); it is stored a moment after each save.

- **Images**: PNG, JPG, BMP, GIF (first frame) and QOI. SVG is not supported: export PNGs at the size used. Keep
  textures at 1024x1024 or smaller (bigger sheets: split them). Sprite sheets: `DrawTexturePro` with source
  rectangles (copy the original's frame tables).
- **Fonts**: TTF/OTF files in `assets/`. Web fonts (CSS, Google Fonts) must be downloaded as TTF; check their
  licence allows it (most Google Fonts are OFL). No font: use `DrawText`.
- **Sounds**: WAV, OGG, MP3, QOA. Effects: `LoadSound` + `PlaySound` (`LoadSoundAlias` to overlap the same sound).
  Music: `r36 music add` + `R36PlayMusic` (an intro and a loop, fades, goes on while loading: `r36 docs music`).
  Sounds made with the Web Audio API (oscillators): use `R36PlaySfx(R36_SFX_COIN | JUMP | HIT | EXPLOSION |
  POWERUP | BLIP | LASER)` or pitch variants `R36PlaySfxPitch`, or generate a `Wave` in code.
- **Level data**: see 4.1. Prefer data compiled into the game: nothing to parse, no file errors.
- Keep the total small (tens of MB at most): everything is preloaded in the browser build.

### 4.4 Input: everything must be playable with the gamepad

Poll in `update`: `R36ButtonDown(R36_LEFT)` (held), `R36ButtonPressed(R36_A)` (this frame only),
`R36ButtonReleased`, and `R36Stick(0)` / `R36Stick(1)` (Vector2, -1..1; the left stick also follows the d-pad).
Buttons: `R36_UP DOWN LEFT RIGHT A B X Y L1 R1 L2 R2 SELECT START L3 R3`.

| Original | On the R36 |
|---|---|
| Arrow keys / WASD | D-pad or left stick (`R36Stick(0)` gives both) |
| Space / Enter (jump, fire, confirm) | A (B for a second action; X, Y for more) |
| Escape / P (pause, back) | START to pause, B to go back in menus |
| Mouse aim | Right stick (`R36Stick(1)`; keys I J K L on the laptop), or auto-aim |
| Click on objects / drag | A cursor moved with the stick or d-pad, A to click, B to cancel; or redesign as d-pad selection |
| Menus with mouse buttons (HTML or canvas) | A list or grid selected with the d-pad, A to choose, B to go back. Show the selection clearly |
| Typing (names, chat) | Avoid: use defaults or a short letter picker (d-pad changes letters, A next) |
| Touch gestures | Buttons and sticks |

Show button names on screen in the console's terms ("Press A", "START to pause"). On the laptop the keyboard
plays the console's buttons (arrows, Z = A, X = B, A = X, S = Y, Enter = START, Backspace = SELECT), and in the
browser the drawn console buttons can be tapped; do not read the keyboard or mouse directly.

Do not use raylib's `IsKeyDown`, `GetMousePosition` or touch functions: the console has none of them, and on the
laptop and in browsers the mouse and touch press the drawn console buttons. A "Quit" menu item only makes sense
on the console (`R36GetPlatform() == R36_PLATFORM_CONSOLE`; `R36Quit()` does nothing in a browser).

### 4.5 Things that do not exist in the port

DOM/HTML/CSS UI (draw it in `drawHud` instead), network and online features (leave them out), threads and
workers, `eval`, npm packages. A library is only fine if it is plain C/C++ source that you add to the port's
folder and that builds for all three targets (no system libraries, no threads, no blocking I/O).

## 5. Work in steps, and test every step

Port a playable core first (one level, the player, the main mechanic), then add the rest piece by piece. After
each step:

```
r36 build desktop                                   # must finish without errors or warnings
r36 run --bg                                        # play it on the laptop, in the background (waits until it runs)
r36 shot --sim shot.png                             # look at the screenshot
r36 input --sim "hold right 1" "press a" "wait 0.5" # play it (returns when played), then screenshot again
r36 input --sim "stick right 0 -1 1"                # push a stick: left|right, x y from -1 to 1, seconds
r36 logs --sim                                      # output, R36Log lines, crash backtraces
r36 stop --sim
git add -A && git commit -m "Player can jump"
```

Compare with the original: same layout, speeds, rules and feel. If you can, run the original in a browser and
screenshot the same scene. A crash prints a backtrace in `r36 logs --sim` (or `r36 logs` on the console); find
the lines with `r36 addr2line desktop` (or `r36 addr2line r36`), which reads the last `crash.log`; run it before
rebuilding, since it needs the build that crashed.

## 6. Check it on the console and send it there ("sideload")

```
r36 push          # builds for the R36, copies it to /storage/games/<id> on the console and starts it
r36 status        # what runs there and its frames per second: aim for 60
r36 shot shot.png # screenshot from the console
r36 press a       # press buttons on the console; r36 input "hold right 1" works too
r36 logs          # its output on the console
```

The game stays on the console and appears in its menu (title and icon from `game.toml` and `icon.png`); START +
SELECT goes back to the menu. `r36 push` again replaces it. `r36 list` shows the console's games and
`r36 remove <id>` deletes one.

If it is slow on the console (under 60 fps), `r36 bench` shows the real cost of a frame, and `r36 status` where
it goes. With the 2D layer, `screens=` above 3 means too many see-through pixels (`r36 docs 2d`, "Speed on the
console"). Check `flushes=` too: on the R36 batch flushes
(each camera, blend mode, scissor, render texture or shader block) cost far more than drawing; more than about 16
per frame slows the game down. Group draws by camera and blend mode, put sprites in one sprite sheet, never load
textures or render textures every frame, cache static parts in a `RenderTexture`, and measure again. The game
guide (`r36 docs game`) has the measured costs.

For browsers and phones: `r36 web` builds it and serves it on the local network (it prints the address; Ctrl+C
stops it). A phone held upright shows the picture on top and touch controls below: a joystick that is also the d-pad,
A B X Y, SELECT and START (no L or R buttons, right stick; `?console` shows the whole console). The files in `build/web/dist` can be put on any static web host.

## 7. Done when

- It builds for all three targets without warnings: `for t in desktop r36 web; do r36 build $t; done`.
- Every screen of the original works with the gamepad only, and START + SELECT returns to the menu.
- It runs at about 60 fps on the console (`r36 status`).
- `game.toml` is filled in and there is an `icon.png`.
- High scores or progress survive a restart (`R36SaveJson`, `R36SaveFile`).
- The port's `AGENTS.md` is still there (for whoever continues the game), and everything is committed.
- Tell the user what differs from the original and why.
