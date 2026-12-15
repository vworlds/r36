# raylib 6.2 (vendored in sdk/third_party/raylib) as a static library for the selected R36 target.
set(_rl "${R36_SDK_DIR}/third_party/raylib/src")
set(_rl_sources rcore.c rshapes.c rtextures.c rtext.c rmodels.c raudio.c)
if(R36_TARGET STREQUAL "desktop")
  list(APPEND _rl_sources rglfw.c)
endif()
list(TRANSFORM _rl_sources PREPEND "${_rl}/")
add_library(raylib STATIC ${_rl_sources})
target_include_directories(raylib SYSTEM PUBLIC "${_rl}")
set_target_properties(raylib PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_compile_options(raylib PRIVATE -w -O2)   # third-party code: no warnings, always optimised

if(R36_TARGET STREQUAL "desktop")
  target_compile_definitions(raylib PUBLIC PLATFORM_DESKTOP_GLFW GRAPHICS_API_OPENGL_33)
  target_compile_definitions(raylib PRIVATE _GNU_SOURCE _GLFW_X11)
  target_include_directories(raylib PRIVATE "${_rl}/external/glfw/include")
  target_link_libraries(raylib PUBLIC X11 m pthread dl rt)
elseif(R36_TARGET STREQUAL "r36")
  target_compile_definitions(raylib PUBLIC PLATFORM_DRM GRAPHICS_API_OPENGL_ES3)
  # Mali r13p0 has no eglGetPlatformDisplay; SUPPORT_DRM_CACHE = asynchronous page flips (see PATCHES.md).
  target_compile_definitions(raylib PRIVATE _GNU_SOURCE EGL_NO_GETPLATFORMDISPLAY_AVAILABLE SUPPORT_DRM_CACHE)
  target_include_directories(raylib PRIVATE /usr/include/libdrm)
  target_link_libraries(raylib PUBLIC GLESv2 EGL drm gbm pthread rt m dl atomic)
elseif(R36_TARGET STREQUAL "web")
  target_compile_definitions(raylib PUBLIC PLATFORM_WEB GRAPHICS_API_OPENGL_ES3)
  target_link_options(raylib PUBLIC -sUSE_GLFW=3 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=1
    -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1048576)
endif()

# File formats on top of raylib's defaults (PNG, BMP, GIF, QOI, TTF, WAV, OGG, MP3, QOA, XM, MOD): JPG, which
# web games often use.
target_compile_definitions(raylib PRIVATE SUPPORT_FILEFORMAT_JPG=1)
