# R36 capability spikes — 2026-12-14

## S1 LÖVE 11.5 (aarch64)
- Built in Docker (debian:bookworm, glibc 2.36 = console) — `love-build/`. Needs only libmodplug + libogg shipped; everything else is on the console.
- Runs on KMSDRM, OpenGL ES 3.2 on Mali-G31 (libmali r13p0); gamepad detected as SDL gamepad; audio OK. Vsync-capped at 60.
- Bench (`love-bench/`, 1024x768): 2D 500 sprites 60 fps, 1000 54, 2000 38, 4000 28.
  3D (g3d, 960-tri spheres): 10 → 60 fps, 50 → 40, 200 → 15. Half-res barely helps → CPU/draw-call bound.
- gdb attach works, full liblove symbols.

## S2 Web (vendor EmuELEC Chromium 126 + weston 14, kiosk-shell)
- Runs from /storage/r36-spikes/web (not on squashfs). Launcher: `web-run.sh` (scratch copy in ~dev/spikes).
- Gotchas: vendor weston/libinput need glibc 2.38 → use libc from usr/chromium; weston modules via WESTON_MODULE_MAP;
  both weston and Chromium must use the *bundled* libmali (EGL/GLES/GBM symlinks in glibc238/), otherwise EGL fails
  or Chromium silently falls back to SwiftShader (~1 fps). Currently runs as root (dev lacks some device permission — TBD).
- rey-silbato (the latest version, `?console` = no shadows/AA, pixelRatio 1): ~6 s load, then **21–26 fps** in a match at 1024x768.
  System RAM ~330 MB used, ~550 MB free.
- GPU context reset (GL_GUILTY_CONTEXT_RESET_KHR) after ~40 s of play → WebGL context lost. Needs investigation.

## S3 Debug loop
- fbgrab: black with KMSDRM/GLES → use in-runtime screenshots (r36.lua: touch $R36_RUN/shot.request).
- Remote input injection via $R36_RUN/input file works (no uinput needed; /dev/uinput is root-only).
- Start+Select quit combo works.

## S4 Simulator
- `r36-runtime/r36.lua` + `LUA_PATH` + `R36_SIM=1 love <game>`: skinned window, keyboard→gamepad, lit buttons,
  F12/remote screenshot of the 1024x768 game screen or whole window. Demo: `games/stars`.

## S5 3D football match: native vs web (2026-12-14, later)
Native = `native3d/football3d.c` (C + SDL3 + GLES3), the same scene structure as rey-silbato
(23 people × ~16 parts, stadium, goals and nets, 2340-box instanced crowd, textured pitch, sun + hemisphere light, fog).
| res | native naive (480 draws, no culling) | native batched (13 draws) | web rey-silbato (three.js, ~70–260 draws) |
|---|---|---|---|
| 1024x768 | 24.5 | 38.9 | 21–26 |
| 768x576  | 27.0 | 45.5 | – |
| 640x480  | 28.0 | 50.5 | – |
| 512x384  | 29.2 | 52.0 | 25–31 |
- Naive/web are CPU-bound (draw submission or JS), so resolution barely helps them. Batched native is GPU-bound, so resolution helps.
- Web GPU faults: the kernel logs `mali: Failed to map memory on GPU / JIT alloc softjob failed / GPU fault 0x4000`.
  Chromium (Wayland only) must use the bundled libmali g24p0, but the kernel and the system libmali are r13p0
  (system libmali: winsys=gbm, no Wayland). The version mismatch is the likely cause. There were no faults with native or LÖVE.
  Two context losses in 140 s at 1024x768 (three.js didn't recover the second time → black screen); none in 80 s at 512x384.
- CDP screenshots work: `tools/cdp_shot.py` over `ssh -L 9222`.

## S6 LÖVE 3D football (games/football3d, instanced via FFI buffers, 13 draw calls)
| res | LÖVE (JIT off = LÖVE default on arm64) | LÖVE + jit.on() | native C batched |
|---|---|---|---|
| 1024x768 | 22.4 | 27.8 | 38.9 |
| 768x576  | 23.1 | 31.1 | 45.5 |
| 640x480  | 23.4 | 32.1 | 50.5 |
| 512x384  | 24.2 | 34.3 | 52.0 |
- LÖVE's boot.lua calls jit.off() on arm64. r36.lua now calls jit.on(): 21x faster on a test loop, no issues seen.
- Remaining gap: Lua build of ~370 matrices = 7 ms/frame (table math + pairs), submit 3 ms (attachAttribute × 5 per group),
  and SDL2-KMSDRM present seems to serialize CPU and GPU work (CPU ≈ 11 ms + GPU ≈ 20 ms ≈ 32 fps).
- GPU side (both runtimes) is vertex-heavy: non-indexed capsules (~600 verts each) plus 2340 × 36-vertex crowd boxes.

## S7 LÖVE 12 (main @ bbd573c, unreleased) on SDL3 — `love12-build/`
- Cross-built with CMake in Docker; uses the console's SDL3 3.2.28 (KMSDRM) and system LuaJIT/OpenAL/harfbuzz. Ran football3d
  unchanged except for the canvas y-flip (LÖVE 12 render targets are not flipped → uFlip uniform) and deprecation warnings
  for the old vertex-format syntax. Occasional "Could not queue pageflip: -16" messages from SDL3 KMSDRM.
- Buffer ring (3 instance meshes per group) made no difference → no buffer stall.
- The GPU was vertex-bound: 216k vertices/frame non-indexed. Indexed meshes (setVertexMap) → 86k vertices/frame.
| res | LÖVE 11 + JIT | LÖVE 11 + JIT + indexed | LÖVE 12 | LÖVE 12 + indexed | native C batched (non-indexed) |
|---|---|---|---|---|---|
| 1024x768 | 28.5 | 34.1 | 29.8 | 42.3 | 38.9 |
| 768x576  | 32.0 | 38.9 | 35.1 | 53.7 | 45.5 |
| 640x480  | 33.1 | 40.7 | 35.9 | **55.9** | 50.5 |
| 512x384  | 35.4 | 43.5 | 35.0 | 48.3 (?) | 52.0 |
- The LÖVE 12 512x384 phase is consistently slower, with higher build/submit ms (last phase of the run). Not yet explained.
- Now the crowd dominates (58k of the 86k vertices): flat quads would cut it further. Native has not been re-run with indexed meshes.

## S8 Native C with indexed meshes (fair comparison with LÖVE 12 indexed)
- Meshes: 5664 → 1139 unique vertices (glDrawElements*/GL_UNSIGNED_SHORT). Batched mode, 13 draws.
| res | native naive, indexed | native batched, indexed | LÖVE 12 indexed |
|---|---|---|---|
| 1024x768 | 31.7 | 59.6 | 42.3 |
| 768x576  | 33.8 | 60.8 (vsync cap) | 53.7 |
| 640x480  | 37.1 | 60.8 (vsync cap) | 55.9 |
| 512x384  | 46.2 | 60.8 (vsync cap) | 48.3 |
- SDL3 KMSDRM caps at the 60.8 Hz refresh even with swap interval 0. Headroom test: the geometry drawn 2×/3× per frame
  (no clear between passes; with a clear, the Mali driver discards the earlier pass): 640x480 → 58.7 / 47.6 fps,
  1024x768 → 50.2 / 41.6 fps. Native has roughly 2–2.5× the needed GPU capacity at 640x480 (~7 ms of GPU per scene);
  LÖVE 12 needs ~18 ms per frame for the same scene (Lua+API CPU ~9 ms vs 3 ms native, plus LÖVE's heavier shader wrapper).

## S9 raylib 6.2 — one C source for R36 (DRM), laptop (GLFW) and browser (Emscripten) — `raylib3d/`
- `football.c` is the same scene as S6–S8 in raylib. `build.sh desktop|r36|web` runs in Docker
  (`r36-raylib-desktop`, `r36-raylib-r36`, `emscripten/emsdk`). Web output: index.html + 153 KB js + 128 KB wasm.
- R36 build flags that matter: `PLATFORM_DRM`, `GRAPHICS_API_OPENGL_ES3`,
  `CUSTOM_CFLAGS=-DEGL_NO_GETPLATFORMDISPLAY_AVAILABLE` (the Mali r13p0 blob lacks `eglGetPlatformDisplay`),
  `-DSUPPORT_DRM_CACHE` (asynchronous page flips; the default path calls drmModeSetCrtc every frame and halves fps to 30).
- **Stock raylib is slow on the R36.** All four resolutions were stuck at 30 fps until these fixes:
  1. `SUPPORT_DRM_CACHE`: 30 → 42–58 fps.
  2. Replace `DrawMeshInstanced` (it creates and deletes a GPU buffer on every call) with persistent per-group instance
     buffers (ring of 3 for per-frame data), written with rlgl.
  3. Per-instance colour attribute, so one draw per mesh instead of per (mesh, colour): 40 → 12 draws.
  4. Pitch lines as one static mesh of thin quads instead of 691 `DrawLine3D` calls (2.8 ms CPU).
  CPU per frame: 13.5 ms (stock) → 3.8 ms (fixed), the same as the native SDL3 C version.
| res | raylib stock | raylib fixed | fixed, geometry ×2 | fixed, ×3 | native SDL3 C (S8) | LÖVE 12 indexed (S7) |
|---|---|---|---|---|---|---|
| 1024x768 | 30.4 | 54.7 | 44.1 | 36.6 | 59.6 | 42.3 |
| 768x576  | 30.4 | 67.7 | 53.3 | 43.6 | 60.8 (cap) | 53.7 |
| 640x480  | 30.2 | **71.3** | 53.9 | 43.1 | 60.8 (cap) | 55.9 |
| 512x384  | 30.7 | 79.8 | 60.3 | 48.4 | 60.8 (cap) | 48.3 |
- Above 60 fps the fixed build renders frames that are skipped because a flip is still pending. The display still shows
  60. The r36 layer should wait for the flip event (real vsync) instead of spinning.
- Laptop (Intel Arc, GLFW): ~2000 fps. Headless Chrome (WebGL 2): 60 fps (vsync), correct picture. The browser needs
  `?shot` (forces preserveDrawingBuffer) for DevTools screenshots of the canvas.
- Not yet tested: a real phone browser, gamepad input on the R36 (raylib DRM reads evdev directly), audio.

## S10 – 2D render-batch flushes on the console (from a game port, Dec 2026)

A 2D strategy game ported to r36 ran at 39–48 fps on the R36 although its CPU work was 5–9 ms per frame. Cause:
raylib's default render batch (one buffer of 8192 quads). Every flush (Camera2D, blend mode, scissor, render
texture, shader) makes the Mali driver wait for the GPU to finish with that single buffer.

Measured on the R36 at 1024x768 (16.44 ms is the 60 fps floor), one full-screen texture plus the test:

| Batch | 20 flushes | 40 flushes | 3000 sprites, 1 texture | 1500 sprites, 16 textures | 4000 glyphs |
|---|---|---|---|---|---|
| raylib default, 1x8192 | 39.5 ms | 69.6 | 26.4 | 39.3 | 25.7 |
| 16x512 (r36 default now) | 16.44 | 22.5 | 26.4 | 40.3 | 20.3 |
| 16x1024 | 16.44 | 26.3 | 26.0 | 40.9 | 19.4 |
| 32x512 | 16.44 | 16.7 | 26.7 | 42.4 | 25.7 |

R36Run now loads a 16x512 batch on every target (free on the laptop and in browsers). `r36 status` reports flushes
and draw calls per frame (counters patched into rlgl.h). Sprite-heavy frames are unaffected; texture switches
(one draw call each) stay the main cost there.

## S11 – 2D engines on the console: plain raylib vs a Phaser-style r36 layer vs Axmol (Dec 2026) — `gfx2d/`

Question: which 2D engine gives games good speed on the R36 without per-game tuning, on all three targets?
Scene (`gfx2d/common/scene.h`, shared by all versions): RoboChancler's street zone, at 1024x768. It has three
parallax layers of vector shapes (sky, sun and clouds; buildings with windows; lamps, signs, trees and hydrants),
brick platforms (32 px tiles), 40 walking robots and 30 spinning coins, six blinking outlined signs, and an
outlined HUD. The camera is scripted: every run and every version draws the same frames. Results are measured
over 20 s after 3 s of warmup.

### GPU limits (Mali-G31, r13p0 driver, `gfx2d/fill`, vsync off)

| Test (full 1024x768 screens per frame) | ms/frame |
|---|---|
| clear + text only | 3.7 |
| solid (no blending) x1 / x2 / x4 / x8 | 5.2 / 5.3 / 5.4 / 6.5 |
| blended x1 / x2 / x4 / x8 | 5.2 / 7.6 / 12.3 / 21.5 |
| blended x4 with a texture | 12.4 |
| blended x4 as 64x64 cells (12x16 quads per screen) | 14.7 |
| solid x8 with depth, back to front / front to back | 5.3 / 4.9 |
| render-target switches x2 / x8 / x16 | 6.9 / 9.3 / 15.0 |

- **Overlapping solid pixels cost almost nothing:** the GPU drops hidden solid pixels by itself, even back to
  front and without a depth buffer.
- **Each blended full screen costs about 2.3 ms**, so about 5 blended screens fit in a 60 fps frame. raylib draws
  every shape blended, even fully solid ones, so it never gets the free overlap.
- **Each render-target switch costs about 0.65 ms.**
- **Extensions:** GL_EXT_disjoint_timer_query (GPU timers for a profiler), GL_EXT_discard_framebuffer,
  GL_ARM_shader_framebuffer_fetch and GL_EXT_multisampled_render_to_texture are available.

### The scene in each version

| | A: plain raylib | B: r2d prototype | C: Axmol 2.11.8 |
|---|---|---|---|
| Console, 1024x768, vsync | 19.1 ms (52 fps) | **16.4 ms (60.8 fps, p95 16.7)** | does not run (see below) |
| Console, 1024x768, no vsync | 19.2 ms, CPU 8.6 ms | **12.0 ms (83 fps)**, CPU 5.1 ms | — |
| Console, 640x480 canvas, no vsync | 15.3 ms (65 fps) | 11.8 ms (85 fps) | — |
| B without the depth buffer | | 12.8 ms | |
| Start-up on the console | — | 2.1 s (caching the layers) | — |
| Laptop and headless Chrome | 60 fps | 60 fps | 60 fps |
| Console binary (stripped) | 1.38 MB | 1.45 MB | — (laptop build: 10.7 MB) |
| Web page (wasm + js + data) | 1.20 MB | 1.31 MB | 3.39 MB (wasm 2.35 MB) |
| Game code (non-blank lines) | 105 | 56 + 352 in the layer | 155 |

- **The pictures match.** On the console, A and B differ in 3% of the channels (text and sub-pixel positions).
  On the laptop, C against B differs in 4% (Axmol's TTF labels are slightly larger).
- **B is faster at full resolution than A at 640x480.** Lowering the resolution barely helps B: it is limited by
  CPU and driver work, about 5 ms for roughly 900 cell quads drawn one at a time through rlgl.
- **A is limited by both CPU and GPU:** 8.6 ms of CPU (shapes rebuilt every frame and text glyphs searched one by
  one) plus several blended screens.

### What the game author writes

A, plain raylib: everything is redrawn every frame.
```cpp
void Draw() {
    for (int layer = 0; layer < 3; layer++) { painter.ox = -camX * FACTOR[layer]; PaintLayer(layer, painter); }
    for (...) DrawTexture(brick, x - camX, y, WHITE);
    DrawTextureRec(robot, {frame * 48, 0, flip ? -48 : 48, 48}, {x - camX, y}, WHITE);
    OutlinedText("ARCADE", pos, 40, fill, outline);   // the text drawn 9 times
}
```
B, the r2d prototype: the scene is built once from objects, and each frame only moves them.
```cpp
void Init() {
    for (int l = 0; l < 3; l++) PaintLayer(l, world.AddLayer(FACTOR[l], LayerWidth(l), 768));   // cached once
    r2d::Sheet *robot = world.LoadSheet("assets/robot.png", 48, 48);
    robot->Add("walk", 0, 4, 8);
    world.AddSprite(robot, x, y)->Play("walk");
    world.AddText("ARCADE", 400, 250, {.size = 40, .fill = PINK});   // drawn once into a texture
    score = world.AddText("SCORE 00000", 24, 18, {.size = 30}, true);   // HUD
}
void Update(float dt) { world.cameraX = player->x - 400; score->Set(text); world.Update(dt); }
void Draw() { world.Draw(); }
```
C, Axmol: cocos2d-x nodes and actions (y points up).
```cpp
auto *node = DrawNode::create(); node->drawSolidRect(...); addChild(node);
auto *robot = Sprite::createWithSpriteFrame(frames.at(0)); world->addChild(robot);
robot->runAction(RepeatForever::create(Animate::create(Animation::createWithSpriteFrames(frames, 1 / 8.f))));
auto *sign = Label::createWithTTF(TTFConfig("font.ttf", 40), "ARCADE"); sign->enableOutline(Color4B::BLACK, 2);
// each frame: layers[l]->setPositionX(-cam * FACTOR[l]);
```

### How B works (r2d prototype, `gfx2d/b-r2d/src/r2d.*`)

- **Layers:** shapes recorded through a Phaser-like painter are drawn once into 256x256 tiles with premultiplied
  alpha. Each 64x64 cell is classed by its alpha as empty, solid or see-through.
- **Drawing order:** each frame draws only the visible, non-empty cells. Solid cells and the brick tiles go first,
  with blending off and depth writes on, front layer first. See-through cells follow, back to front, blended and
  tested against that depth. Then sprites (grouped by sheet) and the cached text quads.
- **Sprites and text:** sprite sheets have named animations. Outlined text is drawn once into a texture and
  redrawn only when it changes, so glyphs are never searched every frame.

### Axmol on the console: not feasible within a spike

It builds for the laptop (Linux x64, OpenGL 4.6) and the browser (Emscripten 3.1.74, WebGL 2), and both run. The
console needs an engine port:
1. **GTK and WebKit:** the Linux build requires GTK 3 and WebKit2GTK (for the web-view widget) and links X11. The
   console has none of them, so core/CMakeLists.txt would need patching.
2. **Desktop OpenGL only:** on Linux, Axmol uses desktop OpenGL through glad (only `glad/gl.h` ships). Its
   OpenGL ES path is wired for Android, the web and Windows-with-ANGLE; Mali has only OpenGL ES 3.2.
3. **No direct-to-screen backend:** windows and input go only through GLFW (X11 or Wayland), and the console has no
   compositor. The vendor Weston needs the mismatched Mali driver that caused GPU faults (S2). A custom DRM/GBM
   RenderView (plus input, device and controller code) would have to be written.
4. **x64-only prebuilts:** dependencies come as 1kdist downloads (zlib, libjpeg-turbo, curl, OpenSSL and others)
   that ship x64-only Linux builds, so ARM needs them built from source.

The tooling also needs PowerShell and CMake 4.2 (images in `gfx2d/c-axmol/docker`). Estimate: one to three days,
plus a fork to keep up to date. Its renderer draws DrawNode shapes blended every frame, like A, so without manual
render-texture caching its GPU cost on this scene should be close to A's (an inference, not measured).

### Recommendation

Build the r36 2D layer (B), not Axmol, and develop it from the prototype:
- keep: cached layers with empty, solid and see-through cells; the depth pass (it saves 0.8 ms here); sprite
  sheets with animations; text cached as textures; one code path for all three targets;
- next: draw cells and sprites from one vertex buffer instead of rlgl calls one quad at a time (B still spends
  about 5 ms of CPU per frame); draw solid shapes and sprites without blending wherever possible (free overlap);
  bake the layers in the background or on first view instead of 2 s at start; avoid render-target switches
  during the frame; a profiler using GL_EXT_disjoint_timer_query.

Open questions:
- **Memory:** the cache holds about 130 render textures of 256x256 (≈34 MB) for this scene, so longer levels need
  tiles streamed in as the camera approaches.
- **Changing scenery:** scenery that changes (animated water, destructible walls) needs its own uncached layer
  type.
- **Laptop simulator bug (studio, not fixed here):** when the game draws into the canvas, see-through shapes leave
  canvas alpha below 255, and the canvas is drawn blended onto the window. Plain-raylib games therefore look darker
  on the laptop (and in its screenshots) than on the console. Drawing the canvas with blending off fixes it.

## S12 – the r36 2D layer on the console (Dec 2026)

`studio/sdk/src/world2d.c` implements S11's design as a Phaser-like API (`r36_2d.h`, guide `studio/docs/2d.md`).
Measured with `r36 bench` (vsync off, ms per frame on the R36; 16.7 ms = 60 fps):

| Game | ms/frame | Notes |
|---|---|---|
| `examples/platformer`, first version (one texture per cached 256x256 layer piece, tiles drawn one by one) | 7.8 | 19 draw calls; the world's CPU drawing 2.7 ms |
| same, with layers and tile layers cached into shared 2064x2064 atlas pages | 6.9 | 8 draw calls, 1.5 screens, 45 objects |
| `examples/buttons` (draws almost nothing) | 7.8 | the console's floor: about 6 ms to put a 1024x768 frame on screen |
| `games/stars` (plain raylib, everything drawn every frame) | 14.8 | |

- Each draw call (texture switch) and each flush costs real CPU time in the Mali driver: packing cached scenery
  into atlas pages removed 11 draw calls and 0.9 ms.
- `GL_EXT_disjoint_timer_query` exists but returns nonsense on this driver (0.1 ms for full frames), so r36 does
  not report GPU time. The wait for a free screen buffer lands in whichever GL call comes first, so CPU draw
  timings with vsync on include it: use `r36 bench`.
