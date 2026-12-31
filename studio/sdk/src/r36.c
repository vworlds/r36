// r36.c - game loop, canvas, buttons, debug hooks.
#include "r36_internal.h"
#include "rlgl.h"

#include <stdarg.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#include <execinfo.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#if !defined(R36_TARGET_CONSOLE) && !defined(R36_TARGET_DESKTOP) && !defined(R36_TARGET_WEB)
#error "Build r36 through sdk/cmake/r36.cmake (it defines R36_TARGET_CONSOLE, _DESKTOP or _WEB)"
#endif

// ---------------------------------------------------------------------------------------------------------------
// State

#define NATIVE_ONLY __attribute__((unused))   // used by the debug hooks, which browsers do not have

static R36Game G;
static int canvasW = R36_SCREEN_WIDTH, canvasH = R36_SCREEN_HEIGHT;
static bool useCanvas;            // draw into a render texture (false: straight to the screen, console at 1024x768)
static RenderTexture2D canvas;
static RenderTexture2D shotTarget;
static bool skin;
static bool showFps;
static volatile sig_atomic_t quitRequested NATIVE_ONLY;
static long frames;

static bool down[R36_BUTTON_COUNT], prevDown[R36_BUTTON_COUNT];
static bool keyboardHasInput;   // the on-screen keyboard is open: the game sees no buttons
static Vector2 sticks[2];
static R36OverlayUpdate overlayUpdate;   // the character editor, once a game opened it
static void (*overlayDraw)(void);
static void (*closers[4])(void);
static double comboStart = -1;

// Debug hooks (native only)
static char runDir[256] NATIVE_ONLY;
static bool shotPending, windowShotPending NATIVE_ONLY;

// The render batch. raylib's default (1 buffer of 8192 quads) is slow on the console's Mali GPU when a frame
// flushes it more than ~5 times (Camera2D, blend modes, scissor, render textures, shaders and textures all
// flush): each flush waits for the GPU to finish with the only buffer. 16 smaller buffers rotate instead.
// Measured on the R36, 20 flushes per frame: 39 ms with the default, 16.4 ms (60 fps) with this.
#define BATCH_BUFFERS 16
#define BATCH_QUADS 512
static rlRenderBatch batch;
float R36InternalBatchDepth(void) { return batch.currentDepth; }

static bool muted;   // R36_MUTE
extern int rlR36FlushCount, rlR36DrawCallCount;   // counted in rlgl.h (R36 patch)
static int flushesPerFrameAll, drawCallsPerFrameAll;   // averaged over the last second, for `r36 status`
static char volumeText[32];          // shown for a moment when the volume keys are used (r36-volumed)
static double volumeShownUntil;
static long volumeStamp NATIVE_ONLY = -1;
static long powerStamp NATIVE_ONLY = -1;
// The power menu, opened by the power button (r36-volumed rewrites $R36_RUN/power) or F10 on the laptop. While it
// is open the game is paused.
static bool powerOpen;
static int powerSel;
static char powerMsg[96];

static char shotPath[320];

typedef struct { char op; unsigned buttons; float seconds; int stick; Vector2 pos; } InputCmd;   // op: 'p' press/hold, 'w' wait, 's' stick, 'm' mouse there, 'c' click
#define MAX_INPUT_CMDS 128
static InputCmd cmds[MAX_INPUT_CMDS];
static int cmdCount, cmdIndex;
static double cmdStart = -1;
static bool injected[R36_BUTTON_COUNT];
static Vector2 injectedStick[2];
static char injectedMouse;           // 'm', 'c' or 0
static Vector2 injectedMouseAt;
NATIVE_ONLY static bool (*mayCloseWindow)(void);

static const char *BUTTON_NAMES[R36_BUTTON_COUNT] = {
    "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "SELECT", "START", "L3", "R3",
};

// Keyboard: up to two keys per button.
static const int KEYS[R36_BUTTON_COUNT][2] = {
    [R36_UP] = {KEY_UP, 0},       [R36_DOWN] = {KEY_DOWN, 0},
    [R36_LEFT] = {KEY_LEFT, 0},   [R36_RIGHT] = {KEY_RIGHT, 0},
    [R36_A] = {KEY_Z, 0},         [R36_B] = {KEY_X, 0},
    [R36_X] = {KEY_A, 0},         [R36_Y] = {KEY_S, 0},
    [R36_L1] = {KEY_Q, 0},        [R36_R1] = {KEY_W, 0},
    [R36_L2] = {KEY_ONE, 0},      [R36_R2] = {KEY_TWO, 0},
    [R36_SELECT] = {KEY_BACKSPACE, KEY_RIGHT_SHIFT},
    [R36_START] = {KEY_ENTER, KEY_KP_ENTER},
    [R36_L3] = {KEY_C, 0},        [R36_R3] = {KEY_V, 0},
};

// Gamepads. The R36 has A on the right, B at the bottom, X at the top and Y on the left.
// On the console, its gamepad driver reports the buttons by label (checked with examples/button-test), which raylib
// turns into: A = RIGHT_FACE_DOWN, B = RIGHT_FACE_RIGHT, X = RIGHT_FACE_LEFT, Y = RIGHT_FACE_UP.
// Other gamepads (laptop, browser) are matched by position, so the button where A is on the R36 is R36_A.
// R36_PADMAP="a,b,..." (16 raylib GamepadButton numbers in R36Button order) overrides this table.
static int PAD[R36_BUTTON_COUNT] = {
    [R36_UP] = GAMEPAD_BUTTON_LEFT_FACE_UP,       [R36_DOWN] = GAMEPAD_BUTTON_LEFT_FACE_DOWN,
    [R36_LEFT] = GAMEPAD_BUTTON_LEFT_FACE_LEFT,   [R36_RIGHT] = GAMEPAD_BUTTON_LEFT_FACE_RIGHT,
#if defined(R36_TARGET_CONSOLE)
    [R36_A] = GAMEPAD_BUTTON_RIGHT_FACE_DOWN,     [R36_B] = GAMEPAD_BUTTON_RIGHT_FACE_RIGHT,
    [R36_X] = GAMEPAD_BUTTON_RIGHT_FACE_LEFT,     [R36_Y] = GAMEPAD_BUTTON_RIGHT_FACE_UP,
#else
    [R36_A] = GAMEPAD_BUTTON_RIGHT_FACE_RIGHT,    [R36_B] = GAMEPAD_BUTTON_RIGHT_FACE_DOWN,
    [R36_X] = GAMEPAD_BUTTON_RIGHT_FACE_UP,       [R36_Y] = GAMEPAD_BUTTON_RIGHT_FACE_LEFT,
#endif
    [R36_L1] = GAMEPAD_BUTTON_LEFT_TRIGGER_1,     [R36_R1] = GAMEPAD_BUTTON_RIGHT_TRIGGER_1,
    [R36_L2] = GAMEPAD_BUTTON_LEFT_TRIGGER_2,     [R36_R2] = GAMEPAD_BUTTON_RIGHT_TRIGGER_2,
    [R36_SELECT] = GAMEPAD_BUTTON_MIDDLE_LEFT,    [R36_START] = GAMEPAD_BUTTON_MIDDLE_RIGHT,
    [R36_L3] = GAMEPAD_BUTTON_LEFT_THUMB,         [R36_R3] = GAMEPAD_BUTTON_RIGHT_THUMB,
};

// ---------------------------------------------------------------------------------------------------------------
// Small helpers

R36Platform R36GetPlatform(void) {
#if defined(R36_TARGET_CONSOLE)
    return R36_PLATFORM_CONSOLE;
#elif defined(R36_TARGET_WEB)
    return R36_PLATFORM_WEB;
#else
    return R36_PLATFORM_DESKTOP;
#endif
}

int R36CanvasWidth(void) { return canvasW; }
bool R36InternalPixelArt(void) { return G.pixelArt; }

static int traceLevel = LOG_INFO;
int R36InternalTraceLevel(void) { return traceLevel; }
int R36CanvasHeight(void) { return canvasH; }
long R36FrameCount(void) { return frames; }
bool R36InternalSkinEnabled(void) { return skin; }

void R36Quit(void) {
#if !defined(R36_TARGET_WEB)
    quitRequested = 1;
#endif
}

void R36Log(const char *format, ...) {
    va_list args;
    va_start(args, format);
    printf("[r36 %7.2f] ", GetTime());
    vprintf(format, args);
    printf("\n");
    fflush(stdout);
    va_end(args);
}

const char *R36ButtonName(R36Button button) {
    return (button >= 0 && button < R36_BUTTON_COUNT) ? BUTTON_NAMES[button] : "?";
}

NATIVE_ONLY static int ButtonFromName(const char *name) {
    for (int i = 0; i < R36_BUTTON_COUNT; i++) {
        if (TextIsEqual(TextToUpper(name), BUTTON_NAMES[i])) return i;
    }
    return -1;
}

bool R36ButtonDown(R36Button b) { return !keyboardHasInput && b >= 0 && b < R36_BUTTON_COUNT && down[b]; }
bool R36ButtonPressed(R36Button b) { return !keyboardHasInput && b >= 0 && b < R36_BUTTON_COUNT && down[b] && !prevDown[b]; }
bool R36ButtonReleased(R36Button b) { return !keyboardHasInput && b >= 0 && b < R36_BUTTON_COUNT && !down[b] && prevDown[b]; }
Vector2 R36Stick(int stick) { return keyboardHasInput ? (Vector2){0, 0} : sticks[stick == 1 ? 1 : 0]; }

// ---------------------------------------------------------------------------------------------------------------
// Where the time goes (R36GetStats, `r36 status`), averaged over 60 frames. The console's GPU cannot time
// itself (its timer queries return nonsense), and the wait for a free screen buffer lands in whichever GL
// call comes first, so on the console drawMs includes that wait: `r36 bench` runs without vsync for real costs.

static double statUpdate, statDraw, statStart = -1;
static int statFrames;
static R36Stats stats;

static void AddStats(double update, double draw) {
    statUpdate += update;
    statDraw += draw;
    if (statStart < 0) statStart = GetTime();
    if (++statFrames < 60) return;
    double now = GetTime();   // the frames of the last 60 really took this long (GetFPS() is a running average)
    stats.fps = now > statStart ? (float)(statFrames / (now - statStart)) : 0;
    statStart = now;
    stats.updateMs = (float)(statUpdate / statFrames * 1000);
    stats.drawMs = (float)(statDraw / statFrames * 1000);
    R36World2DStats(&stats.screens, &stats.objects);
    stats.drawCalls = drawCallsPerFrameAll;
    stats.flushes = flushesPerFrameAll;
    statUpdate = statDraw = 0;
    statFrames = 0;
}

R36Stats R36GetStats(void) { return stats; }

// ---------------------------------------------------------------------------------------------------------------
// Input

static Rectangle LetterboxRect(void);

static float DeadZone(float v) { return (v > -0.2f && v < 0.2f) ? 0.0f : v; }

static Vector2 ClampLength(Vector2 v) {
    float l = Vector2Length(v);
    return l > 1.0f ? Vector2Scale(v, 1.0f / l) : v;
}

#if !defined(R36_TARGET_WEB)
static void RunPath(char *out, size_t size, const char *name);
static char *(*queryHook)(const char *request);
void R36InternalSetQueryHook(char *(*answer)(const char *request)) { queryHook = answer; }
#else
void R36InternalSetQueryHook(char *(*answer)(const char *request)) { (void)answer; }   // browsers: no debug hooks
#endif

static void UpdateInjected(void) {
    memset(injected, 0, sizeof injected);
    memset(injectedStick, 0, sizeof injectedStick);
    injectedMouse = 0;
    double now = GetTime();
    while (cmdIndex < cmdCount) {
        InputCmd *c = &cmds[cmdIndex];
        if (cmdStart < 0) cmdStart = now;
        if (now - cmdStart < c->seconds) {
            for (int b = 0; c->op == 'p' && b < R36_BUTTON_COUNT; b++) injected[b] = (c->buttons >> b) & 1u;
            if (c->op == 's') injectedStick[c->stick] = c->pos;
            injectedMouse = c->op == 'm' || c->op == 'c' ? c->op : 0;
            if (injectedMouse) injectedMouseAt = c->pos;
            return;
        }
        cmdIndex++;
        cmdStart = -1;
    }
#if !defined(R36_TARGET_WEB)
    if (cmdCount > 0) {   // the injected input has all played: `r36 input`/`press` wait for this file
        char path[320];
        RunPath(path, sizeof path, "input.done");
        FILE *f = fopen(path, "w");
        if (f) fclose(f);
    }
#endif
    cmdIndex = cmdCount = 0;
}

static void UpdateMouse(void) {   // after the buttons: clicking a hint presses its button
    Rectangle s = skin ? R36SkinScreenRect() : LetterboxRect();
    Vector2 at = GetMousePosition();
    bool pressed = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    if (GetTouchPointCount() > 0) at = GetTouchPosition(0), pressed = pressed || R36GetPlatform() == R36_PLATFORM_WEB;
    at = (Vector2){(at.x - s.x) * R36_SCREEN_WIDTH / s.width, (at.y - s.y) * R36_SCREEN_HEIGHT / s.height};
    static bool wasInjected;
    if (injectedMouse) at = injectedMouseAt, pressed = injectedMouse == 'c', wasInjected = true;
    else if (wasInjected) {   // it stays where `r36 input` left it until a person moves it
        Vector2 d = GetMouseDelta();
        if (d.x != 0 || d.y != 0) wasInjected = false;
        else at = injectedMouseAt;
    }
    R36InternalMouseUpdate(at, pressed, injectedMouse ? 0 : GetMouseWheelMove(), G.mouse, down);
}

R36Mouse R36GetMouse(void) { return keyboardHasInput || !G.mouse ? (R36Mouse){0} : *R36InternalMouse(); }
bool R36MouseOver(Rectangle r) { return !keyboardHasInput && G.mouse && R36InternalMouseOver(r); }
bool R36MouseClicked(Rectangle r) { return R36MouseOver(r) && R36InternalMouse()->pressed; }

#if defined(R36_TARGET_WEB)
// The page (sdk/web/shell.html) says how big the picture of a phone held upright must be, 0 for the drawn console, and
// where the fingers are: raylib's own list keeps a finger when two leave at once or the phone cancels a touch.
EM_JS(int, R36WebPhone, (int *w, int *h), {
    var s = Module.r36PhoneSize;
    if (!s) return 0;
    HEAP32[w >> 2] = s[0];
    HEAP32[h >> 2] = s[1];
    return 1;
});
EM_JS(int, R36WebFingers, (int *id, float *x, float *y, int max), {
    var list = Module.r36Fingers || [], n = Math.min(list.length, max);
    for (var i = 0; i < n; i++) {
        HEAP32[(id >> 2) + i] = list[i].id;
        HEAPF32[(x >> 2) + i] = list[i].x * Module.canvas.width;
        HEAPF32[(y >> 2) + i] = list[i].y * Module.canvas.height;
    }
    return n;
});

static void FitPhone(void) {   // each frame: phones turn, and browsers show and hide their bars
    static int nowW, nowH;
    int w = 0, h = 0;
    if (!skin) return;
    bool phone = R36WebPhone(&w, &h);
    if (!phone) w = nowW ? R36_SKIN_WINDOW_W : 0, h = nowW ? R36_SKIN_WINDOW_H : 0;
    if (w == nowW && h == nowH) return;
    nowW = phone ? w : 0, nowH = phone ? h : 0;
    SetWindowSize(w, h);
    R36SkinSetPhone(phone);
    R36SkinLayout(w, h);
}
#endif

static int Fingers(R36Finger *out, int max) {
    int n = 0;
#if defined(R36_TARGET_WEB)
    int id[10];
    float x[10], y[10];
    n = R36WebFingers(id, x, y, max < 10 ? max : 10);
    for (int i = 0; i < n; i++) out[i] = (R36Finger){id[i], {x[i], y[i]}};
#else
    for (; n < GetTouchPointCount() && n < max; n++) out[n] = (R36Finger){GetTouchPointId(n), GetTouchPosition(n)};
#endif
    if (n < max && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) out[n++] = (R36Finger){-1, GetMousePosition()};
    return n;
}

static void UpdateInput(void) {
    memcpy(prevDown, down, sizeof down);
    memset(down, 0, sizeof down);
    Vector2 st[2] = {0};

    bool typing = G.mouse && R36KeyboardIsOpen();   // a tool on a laptop: a real keyboard types instead
    if (typing) {
        for (int c; (c = GetCharPressed()) != 0;) R36InternalKeyboardTyped(c);
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) R36InternalKeyboardTyped('\b');
        if (IsKeyPressed(KEY_ESCAPE)) R36InternalKeyboardCancel();
    }
    for (int b = 0; b < R36_BUTTON_COUNT; b++) {
        if (typing && b != R36_UP && b != R36_DOWN && b != R36_LEFT && b != R36_RIGHT && b != R36_START) continue;
        for (int k = 0; k < 2; k++) {
            if (KEYS[b][k] && IsKeyDown(KEYS[b][k])) down[b] = true;
        }
    }
    // Keyboard right stick: I J K L
    if (!typing && IsKeyDown(KEY_J)) st[1].x -= 1;
    if (!typing && IsKeyDown(KEY_L)) st[1].x += 1;
    if (!typing && IsKeyDown(KEY_I)) st[1].y -= 1;
    if (!typing && IsKeyDown(KEY_K)) st[1].y += 1;

    for (int g = 0; g < 4; g++) {
        if (!IsGamepadAvailable(g)) continue;
        for (int b = 0; b < R36_BUTTON_COUNT; b++) {
            if (PAD[b] > 0 && IsGamepadButtonDown(g, PAD[b])) down[b] = true;
        }
        st[0].x += DeadZone(GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_X));
        st[0].y += DeadZone(GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_Y));
        st[1].x += DeadZone(GetGamepadAxisMovement(g, GAMEPAD_AXIS_RIGHT_X));
        st[1].y += DeadZone(GetGamepadAxisMovement(g, GAMEPAD_AXIS_RIGHT_Y));
    }

    if (skin) {
        R36Finger fingers[10];
        R36SkinFingers(fingers, Fingers(fingers, 10), down, st);
    }

    UpdateInjected();
    for (int b = 0; b < R36_BUTTON_COUNT; b++) down[b] = down[b] || injected[b];
    UpdateMouse();
    st[0] = Vector2Add(st[0], injectedStick[0]);
    st[1] = Vector2Add(st[1], injectedStick[1]);

    // The d-pad also moves the left stick, so stick-driven games work with arrows and d-pads.
    if (Vector2Length(st[0]) < 0.01f) {
        st[0].x = (down[R36_RIGHT] ? 1.0f : 0.0f) - (down[R36_LEFT] ? 1.0f : 0.0f);
        st[0].y = (down[R36_DOWN] ? 1.0f : 0.0f) - (down[R36_UP] ? 1.0f : 0.0f);
    }
    sticks[0] = ClampLength(st[0]);
    sticks[1] = ClampLength(st[1]);

    // Start + Select held for a second: back to the console's menu.
    if (down[R36_START] && down[R36_SELECT]) {
        if (comboStart < 0) comboStart = GetTime();
        if (GetTime() - comboStart > 1.0) R36Quit();
    } else {
        comboStart = -1;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Debug hooks: files in $R36_RUN that agents write over SSH

#if !defined(R36_TARGET_WEB)
static void RunPath(char *out, size_t size, const char *name) { snprintf(out, size, "%s/%s", runDir, name); }

static void ParseInputFile(char *text) {
    char *lineSave = NULL;
    for (char *line = strtok_r(text, "\n", &lineSave); line; line = strtok_r(NULL, "\n", &lineSave)) {
        char op[16] = {0}, arg[64] = {0}, *save = NULL;
        float secs = 0;
        int n = sscanf(line, "%15s %63s %f", op, arg, &secs);
        if (n < 1 || cmdCount >= MAX_INPUT_CMDS) continue;
        if (strcmp(op, "wait") == 0) {
            cmds[cmdCount++] = (InputCmd){'w', 0, (float)atof(arg)};
        } else if (strcmp(op, "stick") == 0) {   // stick left|right <x> <y> [seconds]
            float x = 0, y = 0, s = 0.5f;
            int m = sscanf(line, "%*s %*s %f %f %f", &x, &y, &s);
            bool right = strcmp(arg, "right") == 0 || strcmp(arg, "1") == 0;
            if (m < 2 || !(right || strcmp(arg, "left") == 0 || strcmp(arg, "0") == 0)) {
                R36Log("input: use stick left|right <x> <y> [seconds], x and y from -1 to 1");
                continue;
            }
            cmds[cmdCount++] = (InputCmd){'s', 0, s, right ? 1 : 0, {Clamp(x, -1, 1), Clamp(y, -1, 1)}};
        } else if (strcmp(op, "click") == 0 || strcmp(op, "mouse") == 0) {   // click <x> <y>, mouse <x> <y> [seconds]
            float x = 0, y = 0, s = 0.15f;
            if (sscanf(line, "%*s %f %f %f", &x, &y, &s) < 2) {
                R36Log("input: use click <x> <y> or mouse <x> <y> [seconds], on the 1024x768 screen");
                continue;
            }
            cmds[cmdCount++] = (InputCmd){'m', 0, op[0] == 'm' ? s : 0.06f, 0, {x, y}};   // there first, then down
            if (op[0] == 'c' && cmdCount + 1 < MAX_INPUT_CMDS) {
                cmds[cmdCount++] = (InputCmd){'c', 0, s, 0, {x, y}};
                cmds[cmdCount++] = (InputCmd){'m', 0, 0.06f, 0, {x, y}};
            }
        } else if (strcmp(op, "press") == 0 || strcmp(op, "hold") == 0) {
            unsigned mask = 0;   // "start+select" presses both at once
            bool ok = true;
            for (char *name = strtok_r(arg, "+", &save); name; name = strtok_r(NULL, "+", &save)) {
                int b = ButtonFromName(name);
                if (b < 0) { R36Log("input: unknown button '%s'", name); ok = false; break; }
                mask |= 1u << b;
            }
            if (ok) cmds[cmdCount++] = (InputCmd){'p', mask, n >= 3 ? secs : 0.15f};
            // "press" lets go briefly afterwards, so "press a" twice is two presses ("hold" does not)
            if (ok && strcmp(op, "press") == 0 && cmdCount < MAX_INPUT_CMDS) cmds[cmdCount++] = (InputCmd){'w', 0, 0.06f};
        } else {
            R36Log("input: unknown command '%s' (use press/hold <button> [seconds], stick left|right <x> <y> [seconds], click <x> <y>, wait <seconds>)", op);
        }
    }
}

static char *ReadAndRemove(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char *buf;
    static size_t cap;
    size_t n = 0;
    for (;;) {   // all of it, whatever its length
        if (n + 1 >= cap) {
            char *bigger = realloc(buf, cap ? cap * 2 : 8192);
            if (!bigger) { R36Log("input: out of memory reading %s", path); break; }
            buf = bigger;
            cap = cap ? cap * 2 : 8192;
        }
        size_t got = fread(buf + n, 1, cap - n - 1, f);
        if (got == 0) break;
        n += got;
    }
    if (!buf) { fclose(f); remove(path); return NULL; }
    buf[n] = 0;
    fclose(f);
    remove(path);
    return buf;
}

// The stick lights for the status file: 8 colours as rrggbb (000000: off), so agents can see them over SSH.
static const char *LightsText(void) {
    static char text[R36_STICK_LIGHTS * 7 + 1];
    const Color *c = R36InternalStickLights();
    for (int i = 0; i < R36_STICK_LIGHTS; i++) snprintf(text + i * 7, 8, "%02x%02x%02x%s", c[i].r, c[i].g, c[i].b, i < R36_STICK_LIGHTS - 1 ? "," : "");
    return text;
}

static void PollHooks(void) {
    char path[320];
    RunPath(path, sizeof path, "shot.request");
    char *req = ReadAndRemove(path);
    if (req) {
        shotPending = true;
        windowShotPending = skin;
        RunPath(shotPath, sizeof shotPath, "shot.png");
    }
    // r36-volumed writes the level when the volume keys are pressed: show it.
    RunPath(path, sizeof path, "volume");
    struct stat st;
    if (stat(path, &st) == 0) {
        long stamp = (long)st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
        if (volumeStamp >= 0 && stamp != volumeStamp) {
            FILE *f = fopen(path, "r");
            char level[16] = {0};
            if (f) {
                if (fgets(level, sizeof level, f)) level[strcspn(level, "\n")] = 0;
                fclose(f);
            }
            snprintf(volumeText, sizeof volumeText, "%s", strcmp(level, "muted") == 0 ? "muted" : level);
            volumeShownUntil = GetTime() + 1.5;
        }
        volumeStamp = stamp;
    } else {
        volumeStamp = 0;
    }
    RunPath(path, sizeof path, "power");
    if (stat(path, &st) == 0) {
        long stamp = (long)st.st_mtim.tv_sec * 1000 + st.st_mtim.tv_nsec / 1000000;
        if (powerStamp >= 0 && stamp != powerStamp) {
            powerOpen = !powerOpen;   // a second press closes it
            powerSel = 0;
            powerMsg[0] = 0;
        }
        powerStamp = stamp;
    } else {
        powerStamp = 0;
    }

    RunPath(path, sizeof path, "input");
    char *in = ReadAndRemove(path);
    if (in) ParseInputFile(in);

    RunPath(path, sizeof path, "sounds.reload");   // r36 sound reload: assets/sounds.ini changed
    char *reload = ReadAndRemove(path);
    if (reload) R36SoundsReload();
    RunPath(path, sizeof path, "play.request");    // r36 sound play --console: a WAV to play now
    char *play = ReadAndRemove(path);
    if (play) {
        play[strcspn(play, "\n")] = 0;
        R36PlayAudition(play);
    }

    RunPath(path, sizeof path, "ecs.request");
    char *question = ReadAndRemove(path);
    if (question) {   // r36 ecs: answer into ecs.json (written whole, then renamed)
        question[strcspn(question, "\n")] = 0;
        char *answer = queryHook ? queryHook(question) : NULL;
        char tmp[340], out[320];
        RunPath(out, sizeof out, "ecs.json");
        snprintf(tmp, sizeof tmp, "%s.tmp", out);
        FILE *f = fopen(tmp, "w");
        if (f) {
            fputs(answer ? answer : "{\"error\": \"this game has no Flecs world (r36_ecs.hpp)\"}", f);
            fputc('\n', f);
            fclose(f);
            rename(tmp, out);
        }
        free(answer);
    }

#if defined(R36_TARGET_DESKTOP)
    R36InternalSimWindowFrame(frames);
#endif
    if (frames % 60 == 0) {
        RunPath(path, sizeof path, "status");
        FILE *f = fopen(path, "w");
        if (f) {
            fprintf(f, "title=%s\nframe=%ld\nfps=%d\ncanvas=%dx%d\npid=%d\nvibrations=%ld\nflushes=%d\ndrawcalls=%d\n"
                       "update_ms=%.2f\ndraw_ms=%.2f\nscreens=%.2f\nobjects=%d\nlights=%s\npower=%s\n",
                    G.title ? G.title : "", frames, (int)(stats.fps + 0.5f), canvasW, canvasH, (int)getpid(),
                    R36InternalVibrationCount(), flushesPerFrameAll, drawCallsPerFrameAll, stats.updateMs, stats.drawMs,
                    stats.screens, stats.objects, LightsText(), R36InternalPowerName());
            fclose(f);
        }
    }
}

static void ExportAtomically(Image img, const char *path) {
    char tmp[340];
    snprintf(tmp, sizeof tmp, "%s.tmp.png", path);
    if (ExportImage(img, tmp)) rename(tmp, path);
}

static const char *SignalName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV (bad memory access)";
        case SIGBUS: return "SIGBUS (bad memory access)";
        case SIGFPE: return "SIGFPE (division by zero?)";
        case SIGILL: return "SIGILL (illegal instruction)";
        case SIGABRT: return "SIGABRT (abort/assert)";
        default: return "signal";
    }
}

static char crashPath[320];

static void OnCrash(int sig) {
    void *trace[64];
    int n = backtrace(trace, 64);
    char msg[256];
    int len = snprintf(msg, sizeof msg, "CRASH: %s in frame %ld\nBacktrace (use: addr2line -f -e game <+offset>):\n",
                       SignalName(sig), frames);
    int fd = open(crashPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        if (write(fd, msg, len) < 0) {}
        backtrace_symbols_fd(trace, n, fd);
        close(fd);
    }
    if (write(STDERR_FILENO, msg, len) < 0) {}
    backtrace_symbols_fd(trace, n, STDERR_FILENO);
    signal(sig, SIG_DFL);
    raise(sig);
}

static void OnTerminate(int sig) { (void)sig; quitRequested = 1; }

static void InstallSignalHandlers(void) {
    RunPath(crashPath, sizeof crashPath, "crash.log");
    int crashes[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
    for (unsigned i = 0; i < sizeof crashes / sizeof crashes[0]; i++) signal(crashes[i], OnCrash);
    signal(SIGTERM, OnTerminate);
    signal(SIGINT, OnTerminate);
}
#endif

void R36Screenshot(const char *path) {
    shotPending = true;
    snprintf(shotPath, sizeof shotPath, "%s", path);
}

// ---------------------------------------------------------------------------------------------------------------
// Saved numbers, going away (see R36SaveJson below): "name=value" lines in save.txt (native) or localStorage (web)

static bool ValidName(const char *name) {
    bool ok = name && *name && strlen(name) <= 64;
    for (const char *p = name; ok && *p; p++) ok = isalnum((unsigned char)*p) || *p == '_';
    if (!ok) R36Log("save: '%s' is not a valid name (letters, digits and _ only)", name ? name : "(null)");
    return ok;
}

#if defined(R36_TARGET_WEB)
// Keyed by the page's path (the closest thing to the game's folder on the console), not by the title, which every
// game made from the template shares. A save under the old title key is read once and moved to the new key.
EM_JS(void, R36WebSaveInit, (void), {
    if (Module.r36Key) return;
    Module.r36Key = function (name) {
        let path = location.pathname;
        if (path.endsWith("index.html")) path = path.slice(0, -10);
        return "r36:" + path + ":" + name;
    };
    Module.r36Get = function (name) {
        const k = Module.r36Key(name);
        let v = localStorage.getItem(k);
        if (v === null) {
            const old = "r36:" + document.title + ":" + name;
            v = localStorage.getItem(old);
            if (v !== null) { localStorage.setItem(k, v); localStorage.removeItem(old); }
        }
        return v;
    };
});

void R36SaveNumber(const char *name, int value) {
    if (!ValidName(name)) return;
    R36WebSaveInit();
    EM_ASM({ try { localStorage.setItem(Module.r36Key(UTF8ToString($0)), String($1)); } catch (e) {} },
           name, value);
}

int R36LoadNumber(const char *name, int fallback) {
    if (!ValidName(name)) return fallback;
    R36WebSaveInit();
    return EM_ASM_INT({
        try { const v = Module.r36Get(UTF8ToString($0));
              return v === null ? $1 : (parseInt(v, 10) | 0); } catch (e) { return $1; }
    }, name, fallback);
}
#else
#define SAVE_FILE "save.txt"
#define MAX_SAVED 64

static int ReadSaved(char names[][65], int *values) {
    FILE *f = fopen(SAVE_FILE, "r");
    if (!f) return 0;
    int n = 0;
    char line[160];
    while (n < MAX_SAVED && fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        snprintf(names[n], 65, "%.64s", line);
        values[n++] = atoi(eq + 1);
    }
    fclose(f);
    return n;
}

void R36SaveNumber(const char *name, int value) {
    if (!ValidName(name)) return;
    static char names[MAX_SAVED][65];
    static int values[MAX_SAVED];
    int n = ReadSaved(names, values), i = 0;
    while (i < n && strcmp(names[i], name) != 0) i++;
    if (i == n) {
        if (n == MAX_SAVED) {
            R36Log("save: already %d names saved, '%s' is not saved", MAX_SAVED, name);
            return;
        }
        snprintf(names[n++], 65, "%s", name);
    }
    values[i] = value;
    FILE *f = fopen(SAVE_FILE ".tmp", "w");
    if (!f) {
        R36Log("save: cannot write %s (read-only folder or disk full?): '%s' is not saved", SAVE_FILE ".tmp", name);
        return;
    }
    for (int k = 0; k < n; k++) fprintf(f, "%s=%d\n", names[k], values[k]);
    if (fclose(f) != 0) {
        R36Log("save: cannot write %s (disk full?): '%s' is not saved", SAVE_FILE ".tmp", name);
        remove(SAVE_FILE ".tmp");
        return;
    }
    rename(SAVE_FILE ".tmp", SAVE_FILE);
}

int R36LoadNumber(const char *name, int fallback) {
    if (!ValidName(name)) return fallback;   // as in browsers (and no crash on NULL)
    static char names[MAX_SAVED][65];
    static int values[MAX_SAVED];
    int n = ReadSaved(names, values);
    for (int i = 0; i < n; i++) {
        if (strcmp(names[i], name) == 0) return values[i];
    }
    return fallback;
}
#endif

// Saving: files in saves/. Native: a folder next to the game. Web: the same folder, kept in the browser's database (it
// is an IDBFS folder that web/saves.js loads before main and stores after every change). All of it is written by
// WriteWhole: to a .tmp file that then takes the old one's place, so a crash keeps the last save.

static bool WriteWhole(const char *path, const void *data, size_t size) {
    char tmp[512];
    bool ok = snprintf(tmp, sizeof tmp, "%s", path) < (int)sizeof tmp - 4;
    char *slash = ok ? strrchr(tmp, '/') : NULL;
    if (slash && slash != tmp) {
        *slash = 0;
        MakeDirectory(tmp);
    }
    FILE *f = NULL;
    if (ok) {
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        f = fopen(tmp, "wb");
    }
    ok = f && (size == 0 || (data && fwrite(data, 1, size, f) == size));
    if (f && fclose(f) != 0) ok = false;
    ok = ok && rename(tmp, path) == 0;
    if (!ok) {
        R36Log("save: cannot write %s (read-only folder or disk full?)", path);
        if (f) remove(tmp);
    }
    return ok;
}

// The whole file and a 0 after it (so a text is a string), or NULL. free() it.
static char *ReadWhole(const char *path, int *size) {
    if (size) *size = 0;
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return NULL;
    char *data = NULL;
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (n >= 0 && n < 0x7fffffff && fseek(f, 0, SEEK_SET) == 0) data = (char *)malloc((size_t)n + 1);
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (!data) {
        R36Log("save: cannot read %s", path);
        return NULL;
    }
    data[n] = 0;
    if (size) *size = (int)n;
    return data;
}

// Files anywhere (the character maker's, the kept colours): the studio's own use.
bool R36InternalSaveText(const char *path, const char *text) { return path && text && WriteWhole(path, text, strlen(text)); }
char *R36InternalLoadText(const char *path) { return path && FileExists(path) ? ReadWhole(path, NULL) : NULL; }

// "saves/<name><ext>" for a name a game gave: letters, digits, _ - . and / for folders; never out of saves/.
static bool SavePath(const char *name, const char *ext, char *out, size_t size) {
    size_t n = name ? strlen(name) : 0, e = ext ? strlen(ext) : 0;
    bool ok = n > 0 && n <= 96 && name[0] != '/' && name[n - 1] != '/' && !strstr(name, "..") && !strstr(name, "//") &&
              !(n >= 4 && strcmp(name + n - 4, ".tmp") == 0);
    for (const char *p = name; ok && *p; p++) ok = isalnum((unsigned char)*p) || strchr("_-./", *p);
    if (!ok) {
        R36Log("save: '%s' is not a file name (letters, digits, _ - . and / for folders)", name ? name : "(null)");
        return false;
    }
    bool has = e > 0 && n > e && strcmp(name + n - e, ext) == 0;
    snprintf(out, size, "saves/%s%s", name, e > 0 && !has ? ext : "");
    return true;
}

bool R36SaveFile(const char *name, const void *data, int size) {
    char path[128];
    if (!SavePath(name, NULL, path, sizeof path)) return false;
    if (size < 0 || (size > 0 && !data)) {
        R36Log("save: nothing to write in %s", path);
        return false;
    }
    return WriteWhole(path, data, (size_t)size);
}

void *R36LoadFile(const char *name, int *size) {
    char path[128];
    if (size) *size = 0;
    if (!SavePath(name, NULL, path, sizeof path) || !FileExists(path)) return NULL;
    return ReadWhole(path, size);
}

bool R36DeleteFile(const char *name) {
    char path[128];
    if (!SavePath(name, NULL, path, sizeof path)) return false;
    if (!FileExists(path) || remove(path) == 0) return true;
    R36Log("save: cannot remove %s (read-only folder?)", path);
    return false;
}

bool R36SaveJson(const char *name, cJSON *object) {
    char path[128];
    char *text = object ? cJSON_Print(object) : NULL;
    cJSON_Delete(object);
    bool ok = text && SavePath(name, ".json", path, sizeof path) && WriteWhole(path, text, strlen(text));
    if (!text) R36Log("save: there is no JSON to write in '%s'", name ? name : "(null)");
    free(text);
    return ok;
}

cJSON *R36LoadJson(const char *name) {
    char path[128];
    if (!SavePath(name, ".json", path, sizeof path) || !FileExists(path)) return NULL;
    char *text = ReadWhole(path, NULL);
    cJSON *object = text ? cJSON_Parse(text) : NULL;
    if (text && !object) R36Log("save: %s is not JSON (a broken save?)", path);
    free(text);
    return object;
}

int R36JsonInt(const cJSON *object, const char *name, int fallback) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    if (cJSON_IsNumber(item)) return item->valueint;
    if (cJSON_IsBool(item)) return cJSON_IsTrue(item) ? 1 : 0;
    return fallback;
}

// Going away (R36SaveText, R36SaveNumber above): kept until every game saves with the functions above.
#define TEXT_FILE "saves/%s.save"

bool R36SaveText(const char *name, const char *text) {
    if (!ValidName(name)) return false;
    char path[96];
    snprintf(path, sizeof path, TEXT_FILE, name);
    if (text && *text) return R36InternalSaveText(path, text);
    if (!FileExists(path) || remove(path) == 0) return true;
    R36Log("save: cannot remove %s (read-only folder?)", path);
    return false;
}

char *R36LoadText(const char *name) {
    if (!ValidName(name)) return NULL;
    char path[96];
    snprintf(path, sizeof path, TEXT_FILE, name);
    return R36InternalLoadText(path);
}

// ---------------------------------------------------------------------------------------------------------------
// Frame

void R36InternalSetOverlay(R36OverlayUpdate update, void (*draw)(void)) {
    overlayUpdate = update;
    overlayDraw = draw;
}

void R36InternalOnCloseWindow(bool (*mayClose)(void)) { mayCloseWindow = mayClose; }

void R36InternalOnClose(void (*close)(void)) {
    for (int i = 0; i < 4; i++) {
        if (closers[i] == close) return;
        if (!closers[i]) {
            closers[i] = close;
            return;
        }
    }
}

static Rectangle LetterboxRect(void) {
    float sw = (float)GetScreenWidth(), sh = (float)GetScreenHeight();
    float scale = fminf(sw / R36_SCREEN_WIDTH, sh / R36_SCREEN_HEIGHT);
    float w = R36_SCREEN_WIDTH * scale, h = R36_SCREEN_HEIGHT * scale;
    return (Rectangle){(sw - w) / 2, (sh - h) / 2, w, h};
}

// Draws the canvas into `dest` (the 4:3 screen area), as big as fits without stretching: a canvas with another
// shape (e.g. 16:9) gets black bars. dest has been cleared to black.
static void DrawCanvas(Rectangle dest) {
    float scale = fminf(dest.width / canvasW, dest.height / canvasH);
    float w = canvasW * scale, h = canvasH * scale;
    Rectangle fit = {dest.x + (dest.width - w) / 2, dest.y + (dest.height - h) / 2, w, h};
    if (fit.width < dest.width - 0.5f || fit.height < dest.height - 0.5f) DrawRectangleRec(dest, BLACK);
    // The canvas is the finished picture: copy it opaque. Blended, its alpha (below 255 wherever see-through
    // shapes were drawn) let the background through and made the laptop and browser darker than the console.
    rlDrawRenderBatchActive();
    rlDisableColorBlend();
    DrawTexturePro(canvas.texture, (Rectangle){0, 0, (float)canvasW, -(float)canvasH}, fit, (Vector2){0, 0}, 0,
                   WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
}

// --- Power menu

enum { POWER_BACK, POWER_RESTART, POWER_OFF, POWER_ITEMS };
static const char *const POWER_LABELS[POWER_ITEMS] = {"Keep playing", "Restart", "Turn off"};

// Restarts or turns off the console with the system's root helper (the image lets dev run it with sudo).
static void PowerDo(int item) {
#if defined(R36_TARGET_CONSOLE)
    const char *helper = "/usr/lib/r36/bin/r36-bootmode";
    char line[160] = "";
    FILE *p = access(helper, X_OK) == 0 ? popen(TextFormat("sudo -n %s %s 2>&1", helper, item == POWER_OFF ? "off" : "restart"), "r") : NULL;
    if (p) {
        if (!fgets(line, sizeof line, p)) line[0] = 0;
        pclose(p);
    }
    if (strncmp(line, "ok", 2) == 0) {
        snprintf(powerMsg, sizeof powerMsg, "%s", item == POWER_OFF ? "Turning off..." : "Restarting...");
        R36Log("power menu: %s", item == POWER_OFF ? "turning off" : "restarting");
    } else {
        snprintf(powerMsg, sizeof powerMsg, "This card's system is too old: hold the button");
    }
#else
    snprintf(powerMsg, sizeof powerMsg, "%s", item == POWER_OFF ? "(laptop: the console would turn off)" : "(laptop: the console would restart)");
#endif
}

static const Rectangle POWER_BOX = {262, 194, 500, 380};
static Rectangle PowerItem(int i) { return (Rectangle){POWER_BOX.x + 40, POWER_BOX.y + 90 + i * 72.0f, POWER_BOX.width - 80, 58}; }

// Runs the open power menu for this frame. The game sees no buttons and does not update.
static void PowerUpdate(void) {
    bool pressed[R36_BUTTON_COUNT];
    for (int i = 0; i < R36_BUTTON_COUNT; i++) pressed[i] = down[i] && !prevDown[i];
    if (strcmp(powerMsg, "Turning off...") == 0 || strcmp(powerMsg, "Restarting...") == 0) return;   // going down
    for (int i = 0; i < POWER_ITEMS; i++) {
        if (!R36InternalMouseOver(PowerItem(i))) continue;
        powerSel = i;
        if (R36InternalMouse()->pressed) pressed[R36_A] = true;
    }
    if (pressed[R36_UP]) powerSel = (powerSel + POWER_ITEMS - 1) % POWER_ITEMS;
    if (pressed[R36_DOWN]) powerSel = (powerSel + 1) % POWER_ITEMS;
    if (pressed[R36_B] || (pressed[R36_A] && powerSel == POWER_BACK)) {
        powerOpen = false;
        powerMsg[0] = 0;
    } else if (pressed[R36_A]) {
        PowerDo(powerSel);
    }
}

static void PowerDraw(void) {
    DrawRectangle(0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT, Fade(BLACK, 0.6f));
    Rectangle box = POWER_BOX;
    R36InternalMousePage();
    DrawRectangleRounded(box, 0.08f, 8, (Color){24, 26, 38, 245});
    DrawRectangleRoundedLinesEx(box, 0.08f, 8, 3, (Color){90, 96, 130, 255});
    DrawText("Power", (int)box.x + 40, (int)box.y + 32, 24, RAYWHITE);
    for (int i = 0; i < POWER_ITEMS; i++) {
        Rectangle r = PowerItem(i);
        bool sel = i == powerSel;
        DrawRectangleRounded(r, 0.25f, 8, sel ? (Color){48, 52, 72, 255} : (Color){34, 36, 52, 255});
        if (sel) DrawRectangleRoundedLinesEx(r, 0.25f, 8, 3, GOLD);
        DrawText(POWER_LABELS[i], (int)r.x + 24, (int)r.y + 21, 16, RAYWHITE);
    }
    if (powerMsg[0]) DrawText(powerMsg, (int)box.x + 40, (int)(box.y + box.height - 58), R36FitText(powerMsg, 16, (int)box.width - 80), GOLD);
    else R36DrawHint("{A} choose  {B} back", box.x + 40, box.y + box.height - 58, 16, (Color){170, 175, 200, 255});
}

// Draws the HUD layer (game HUD, exit hint, fps) in 1024x768 coordinates mapped onto `screen`.
static void DrawHud(Rectangle screen) {
    bool scaled = screen.x != 0 || screen.y != 0 || screen.width != R36_SCREEN_WIDTH;
    if (scaled) {
        rlDrawRenderBatchActive();
        rlPushMatrix();
        rlTranslatef(screen.x, screen.y, 0);
        rlScalef(screen.width / R36_SCREEN_WIDTH, screen.height / R36_SCREEN_HEIGHT, 1);
    }
    if (G.drawHud) G.drawHud();
    if (overlayDraw) overlayDraw();
    R36InternalKeyboardDraw();
    if (comboStart >= 0) {
        float t = (float)fmin((GetTime() - comboStart) / 1.0, 1.0);
        DrawRectangle(312, 20, 400, 56, Fade(BLACK, 0.75f));
        DrawText("Back to the menu...", 332, 30, 16, RAYWHITE);
        DrawRectangle(332, 56, (int)(360 * t), 10, GOLD);
    }
    if (GetTime() < volumeShownUntil) {
        bool muted = strcmp(volumeText, "muted") == 0;
        int level = muted ? 0 : atoi(volumeText);
        DrawRectangleRounded((Rectangle){312, 680, 400, 56}, 0.4f, 8, Fade(BLACK, 0.75f));
        DrawText(muted ? "Sound off" : "Volume", 332, 700, 16, RAYWHITE);
        DrawRectangle(492, 700, 198, 16, Fade(RAYWHITE, 0.25f));
        DrawRectangle(492, 700, (int)(198 * level / 100.0f), 16, GOLD);
    }
    if (powerOpen) PowerDraw();
    if (showFps) DrawFPS(8, 8);
#if defined(R36_TARGET_CONSOLE)
    R36InternalMouseDraw();
#endif
    if (scaled) {
        rlDrawRenderBatchActive();
        rlPopMatrix();
    }
}

static void CaptureCanvasComposite(void) {
    if (shotTarget.id == 0) shotTarget = LoadRenderTexture(R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT);
    BeginTextureMode(shotTarget);
    ClearBackground(BLACK);
    DrawCanvas((Rectangle){0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT});
    DrawHud((Rectangle){0, 0, R36_SCREEN_WIDTH, R36_SCREEN_HEIGHT});
    EndTextureMode();
    Image img = LoadImageFromTexture(shotTarget.texture);
    ImageFlipVertical(&img);
#if defined(R36_TARGET_WEB)
    ExportImage(img, shotPath);
#else
    ExportAtomically(img, shotPath);
#endif
    UnloadImage(img);
    R36Log("screenshot %s", shotPath);
}

static void Frame(void) {
    float dt = GetFrameTime();
    if (dt > 0.1f) dt = 0.1f;

#if defined(R36_TARGET_WEB)
    FitPhone();
#endif
    UpdateInput();
#if !defined(R36_TARGET_WEB)
    if (IsKeyPressed(KEY_F10)) {   // the laptop's power button
        powerOpen = !powerOpen;
        powerSel = 0;
        powerMsg[0] = 0;
    }
#endif
    if (powerOpen) PowerUpdate();
    keyboardHasInput = powerOpen || R36InternalKeyboardUpdate(down, prevDown, sticks[0], sticks[1], dt) ||
                       (overlayUpdate && overlayUpdate(down, prevDown, sticks[0], dt));
#if !defined(R36_TARGET_WEB)
    if (frames % 10 == 0) PollHooks();
    if (IsKeyPressed(KEY_F12)) {
        shotPending = true;
        windowShotPending = skin;
        RunPath(shotPath, sizeof shotPath, "shot.png");
    }
#endif
    if (skin && IsWindowResized()) R36SkinLayout(GetScreenWidth(), GetScreenHeight());

    double tUpdate = GetTime();
    if (!powerOpen) {   // the power menu pauses the game
        R36World2DBeginFrame();   // a scene started last frame (or in init) is created before update runs
        if (G.update) G.update(dt);
        R36World2DUpdate(dt);
    }
    R36InternalLightsUpdate();
    if (muted) SetMasterVolume(0);   // (every frame: the game may set its own)
    R36InternalMusicUpdate();
    double tDraw = GetTime();

    bool world = R36World2DActive();
    if (useCanvas) {
        BeginTextureMode(canvas);
        if (world) R36World2DDraw();
        if (G.draw) G.draw();
        EndTextureMode();
        if (shotPending) {
            CaptureCanvasComposite();
            shotPending = false;
        }
    }

    BeginDrawing();
    if (skin) R36SkinFrame();
    Rectangle screen = skin ? R36SkinScreenRect() : LetterboxRect();
    if (skin) R36SkinDraw();
    else if (useCanvas) ClearBackground(BLACK);

    if (useCanvas) DrawCanvas(screen);
    else {
        if (world) R36World2DDraw();
        if (G.draw) G.draw();
    }

    if (skin) BeginScissorMode((int)screen.x, (int)screen.y, (int)screen.width, (int)screen.height);
    DrawHud(screen);
    if (skin) EndScissorMode();

    if (shotPending || windowShotPending) rlDrawRenderBatchActive();   // finish raylib's queued shapes first
    if (shotPending) {   // drawing straight to the screen (console): read it back
        Image img = LoadImageFromScreen();
#if defined(R36_TARGET_WEB)
        ExportImage(img, shotPath);
#else
        ExportAtomically(img, shotPath);
#endif
        UnloadImage(img);
        R36Log("screenshot %s", shotPath);
        shotPending = false;
    }
#if !defined(R36_TARGET_WEB)
    if (windowShotPending) {
        char path[320];
        RunPath(path, sizeof path, "window.png");
        Image img = LoadImageFromScreen();
        ExportAtomically(img, path);
        UnloadImage(img);
        windowShotPending = false;
    }
#endif
    rlDrawRenderBatchActive();
    double tEnd = GetTime();
    EndDrawing();
    frames++;
    AddStats(tDraw - tUpdate, tEnd - tDraw);
    if (frames % 60 == 0) {   // flushes and draw calls per frame, averaged over 60 frames (`r36 status`)
        flushesPerFrameAll = (rlR36FlushCount + 30) / 60;
        drawCallsPerFrameAll = (rlR36DrawCallCount + 30) / 60;
        rlR36FlushCount = rlR36DrawCallCount = 0;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Run

static bool EnvFlag(const char *name, bool fallback) {
    const char *v = getenv(name);
    if (!v || !*v) return fallback;
    return !(strcmp(v, "0") == 0 || strcmp(v, "false") == 0 || strcmp(v, "no") == 0);
}

static void ReadPadMap(void) {
    const char *map = getenv("R36_PADMAP");
    if (!map) return;
    int b = 0;
    for (const char *p = map; *p && b < R36_BUTTON_COUNT; b++) {
        PAD[b] = atoi(p);
        while (*p && *p != ',') p++;
        if (*p == ',') p++;
    }
}

#if defined(R36_TARGET_WEB)
// The tab is going away or hidden (pagehide, visibilitychange): the only chance to save. Once per hide; it may
// run again after the page was shown again, and the game keeps running, so close must not free what is in use.
static int webClosed;
static void WebHide(void) {
    if (webClosed) return;
    webClosed = 1;
    R36InternalMusicSuspend(true);   // no frames run while hidden, so no music either
    if (G.close) G.close();
}
static void WebShow(void) {
    webClosed = 0;
    R36InternalMusicSuspend(false);
}
EM_JS_DEPS(r36_web_hooks, "$getWasmTableEntry");   // used below: declared, so the build always includes it
EM_JS(void, R36WebHooks, (int hide, int show), {
    const call = (f) => getWasmTableEntry(f)();
    window.addEventListener('pagehide', () => call(hide));
    window.addEventListener('pageshow', () => call(show));
    document.addEventListener('visibilitychange', () => call(document.visibilityState === 'hidden' ? hide : show));
});
#else
static void Shutdown(void) {
#if defined(R36_TARGET_DESKTOP)
    R36InternalSimWindowClose();
#endif
    if (G.close) G.close();
    R36World2DReset();   // before the window goes: it frees textures
    R36VibrateClose();
    R36LightsClose();
    rlDrawRenderBatchActive();
    rlSetRenderBatchActive(NULL);   // back to raylib's own batch, which CloseWindow() unloads
    rlUnloadRenderBatch(batch);
    for (int i = 0; i < 4 && closers[i]; i++) closers[i]();
    memset(closers, 0, sizeof closers);
    R36InternalSetOverlay(NULL, NULL);
    R36BatchSystemClose();
    R36InternalMusicClose();
    R36SfxClose();
    R36SoundsClose();
    if (canvas.id) UnloadRenderTexture(canvas);
    if (shotTarget.id) UnloadRenderTexture(shotTarget);
    if (IsAudioDeviceReady()) CloseAudioDevice();
    CloseWindow();
}
#endif

int R36Run(R36Game game) {
    G = game;
    if (G.width > 0 && G.height > 0) {
        canvasW = G.width;
        canvasH = G.height;
    }
    const char *title = G.title ? G.title : "R36 game";

    const char *level = getenv("R36_LOG");
    traceLevel = level && strcmp(level, "warning") == 0 ? LOG_WARNING : LOG_INFO;
    SetTraceLogLevel(traceLevel);
    showFps = EnvFlag("R36_SHOW_FPS", false);
    ReadPadMap();

#if defined(R36_TARGET_WEB)
    skin = !EM_ASM_INT({ return location.search.indexOf('noskin') >= 0 ? 1 : 0; });
    if (EM_ASM_INT({ return location.search.indexOf('fps') >= 0 ? 1 : 0; })) showFps = true;
    int winW = skin ? R36_SKIN_WINDOW_W : R36_SCREEN_WIDTH, winH = skin ? R36_SKIN_WINDOW_H : R36_SCREEN_HEIGHT;
    snprintf(shotPath, sizeof shotPath, "shot.png");
#else
    ChangeDirectory(GetApplicationDirectory());   // games load "assets/..." relative to their own folder
    const char *run = getenv("R36_RUN");
    snprintf(runDir, sizeof runDir, "%s", run && *run ? run : "/tmp/r36");
    mkdir(runDir, 0775);
    InstallSignalHandlers();
#if defined(R36_TARGET_CONSOLE)
    skin = false;
    int winW = R36_SCREEN_WIDTH, winH = R36_SCREEN_HEIGHT;
#else
    skin = EnvFlag("R36_SKIN", true);
    int winW = skin ? R36_SKIN_WINDOW_W : R36_SCREEN_WIDTH, winH = skin ? R36_SKIN_WINDOW_H : R36_SCREEN_HEIGHT;
    // Agents drive the game from the command line while the window is minimized or covered, so it must keep
    // running: raylib pauses minimized windows unless ALWAYS_RUN, and a vsynced swap can block on a covered
    // window (no frame callbacks from the compositor). A 60 fps timer paces the laptop build instead.
    // It opens hidden: R36InternalSimWindowOpen puts it in its place and shows it without taking the keyboard.
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_ALWAYS_RUN | FLAG_WINDOW_HIDDEN);
#endif
#endif

    InitWindow(winW, winH, title);
    if (!IsWindowReady()) {
        R36Log("cannot open a window (no display?): the game does not start");
        return 1;
    }
    R36TextInit();
#if !defined(R36_TARGET_CONSOLE) && !defined(R36_TARGET_WEB)
    SetTargetFPS(60);
    R36InternalSimWindowOpen(title);
#endif
    SetExitKey(KEY_NULL);
    // raylib's default 3D range (0.05 to 4000) wastes depth precision: far surfaces flicker (z-fighting).
    // Games can change it with rlSetClipPlanes(near, far) from rlgl.h.
    rlSetClipPlanes(0.1, 1000.0);
    batch = rlLoadRenderBatch(BATCH_BUFFERS, BATCH_QUADS);
    rlSetRenderBatchActive(&batch);
    if (skin) R36SkinLayout(GetScreenWidth(), GetScreenHeight());

    InitAudioDevice();
    if (!IsAudioDeviceReady()) R36Log("no audio device: the game runs without sound");
    const char *mute = getenv("R36_MUTE");   // (r36 run --bg: simulators started by agents)
    muted = mute && *mute && strcmp(mute, "0") != 0;
    if (muted) R36Log("the sound is off (R36_MUTE; r36 run --sound turns it on)");
    R36SfxInit();
    R36SoundsInit();

    useCanvas = !(R36GetPlatform() == R36_PLATFORM_CONSOLE && canvasW == R36_SCREEN_WIDTH &&
                  canvasH == R36_SCREEN_HEIGHT);
    if (useCanvas) {
        canvas = LoadRenderTexture(canvasW, canvasH);
        SetTextureFilter(canvas.texture, G.pixelArt ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    }

    if (G.init) G.init();
    static const char *PLATFORM_NAMES[] = {"console", "desktop", "web"};
    R36Log("started \"%s\" on %s, canvas %dx%d%s", title, PLATFORM_NAMES[R36GetPlatform()], canvasW, canvasH,
           skin ? ", skin" : "");

#if defined(R36_TARGET_WEB)
    R36WebHooks((int)(intptr_t)WebHide, (int)(intptr_t)WebShow);
    emscripten_set_main_loop(Frame, 0, 1);
#else
    while (!quitRequested && !(WindowShouldClose() && (!mayCloseWindow || !G.mouse || mayCloseWindow()))) Frame();
    R36Log("stopping after %ld frames", frames);
    Shutdown();
#endif
    return 0;
}
