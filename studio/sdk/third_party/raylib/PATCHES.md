# Local changes to raylib 6.2

Upstream: https://github.com/raysan5/raylib tag 6.2 (commit in VERSION). Only `src/` and `LICENSE` are vendored.

1. `src/platforms/rcore_drm.c`, `SwapScreenBuffer()` (SUPPORT_DRM_CACHE path): wait for the pending page flip
   before presenting the next frame. Upstream drops the frame instead, so games run above the refresh rate and
   show only some of their frames. `R36_NOVSYNC=1` restores the upstream behaviour.

2. `src/platforms/rcore_drm.c`, `PollGamepadEvents()`: a gamepad key event with value 2 (autorepeat, sent by the
   R36's gamepad while a button is held) now counts as held. Upstream stored 2, which `IsGamepadButtonDown()` does
   not accept, so held buttons looked released after a moment (Start+Select never completed).

3. `src/platforms/rcore_drm.c`, gamepad axes: the min/range of each axis is stored by evdev axis code (the index
   `PollGamepadEvents()` reads it with). Upstream stored the wrong axis's range at another index, so the R36's right
   stick Y axis had range 0 and read +inf. An axis with range 0 is now ignored instead of dividing by zero.

4. `src/rlgl.h`, `rlDrawRenderBatch()`: two counters, `rlR36FlushCount` and `rlR36DrawCallCount`, count the
   batch flushes that draw something and their draw calls. The r36 library shows them per frame in its status
   file (`r36 status`), because on the console flushes are the expensive part (see the r36 library's
   performance notes).

5. `src/rlgl.h`, `rlR36ReadPixelsRGBA()` (new): reads the bound framebuffer with glReadPixels, keeping alpha. The 2D
   layer reads each freshly painted 256x256 scenery piece with it to find its empty and solid parts, while the
   piece's render texture is still bound. raylib's `rlReadTexturePixels()` creates and deletes a framebuffer for
   every read on GLES (the console), and `rlReadScreenPixels()` forces alpha to 255.

6. `src/rtext.c`, `rlR36SetFontDefault()` and `rlR36TextSize()` (new): the r36 library replaces the default font
   with the studio's pixel font (sdk/fonts, loaded by `src/text.c`), so `DrawText` and `MeasureText` in every
   game use it. With a size step (8), their sizes round to a multiple of it (ties down, at least the step) and the
   default font's extra spacing (size/10) is dropped. raylib unloads the replaced font as before. Shapes draw with
   the white pixel in the new atlas's bottom-right corner (raylib used the old font's), so shapes and text still
   share one texture and batch together; the old atlas is freed, and sampling it drew every shape dark.

Build-time options (not patches), set by `sdk/cmake/raylib.cmake` for the R36:
- `EGL_NO_GETPLATFORMDISPLAY_AVAILABLE`: the Mali r13p0 driver has no `eglGetPlatformDisplay`.
- `SUPPORT_DRM_CACHE`: asynchronous page flips. The default path calls drmModeSetCrtc every frame and halves fps.
