// Shared between the r36 library's source files. Not part of the public API.
#ifndef R36_INTERNAL_H
#define R36_INTERNAL_H

#include "r36.h"

#ifdef __cplusplus
extern "C" {
#endif

// r36.c: `r36 ecs` asks a question by writing $R36_RUN/ecs.request; this function (set by the ECS module)
// answers it with a malloc'd string, written to ecs.json.
void R36InternalSetQueryHook(char *(*answer)(const char *request));

// skin.c: the console drawn around the game screen (laptop and browser), also used as touch controls.
// The window size with the skin: portrait, like the console (it can be resized).
#define R36_SKIN_WINDOW_W 680
#define R36_SKIN_WINDOW_H 1000
void R36SkinLayout(int windowWidth, int windowHeight);
Rectangle R36SkinScreenRect(void);               // where the 1024x768 screen goes in the window
void R36SkinDraw(void);                          // draws everything but the screen contents
void R36SkinTouch(Vector2 point, bool *buttons, Vector2 *sticks);  // touch/mouse point -> buttons and sticks
// All the fingers (or the mouse, id -1) on it this frame. A thumb that lands on the phone page's joystick keeps it until lifted.
typedef struct R36Finger { int id; Vector2 at; } R36Finger;
void R36SkinFingers(const R36Finger *fingers, int count, bool *buttons, Vector2 *sticks);
// The page for a phone held upright, instead of the console: the picture on top, big controls for two thumbs below.
void R36SkinSetPhone(bool phone);
void R36SkinDrawHelp(void);                      // keyboard help line

// r36.c
bool R36InternalSkinEnabled(void);
bool R36InternalPixelArt(void);
int R36InternalTraceLevel(void);   // raylib's log level as r36 set it

// objects2d.c: the 2D layer, run by R36Run every frame (after the game's update; drawn before the game's draw)
void R36World2DBeginFrame(void);   // starts a pending scene
long R36InternalWorldGeneration(void);   // changes when a scene start removed every object
int R36InternalObjectCount(void);        // the 2D layer's live objects
void R36World2DUpdate(float dt);
void R36World2DDraw(void);
bool R36World2DActive(void);
void R36World2DReset(void);   // frees everything and returns to a fresh start (the game ended; tests)
void R36World2DStats(float *screens, int *objects);

// lights.c
void R36InternalLightsUpdate(void);              // once a frame (R36Run)
void R36InternalLightsUpdateAt(double seconds);  // the same at a given time (tests)
const Color *R36InternalStickLights(void);       // the 8 colours shown now (the skin draws them)
unsigned char R36InternalLightGamma(unsigned char value);
void R36LightsClose(void);

// vibrate.c
bool R36InternalVibrating(void);
long R36InternalVibrationCount(void);
void R36VibrateClose(void);

// power.c: "low", "normal" or "high" (the status file)
const char *R36InternalPowerName(void);

// skin.c: called once a frame before drawing (the drawn console shakes while vibrating)
void R36SkinFrame(void);

// simwindow.c (laptop): the window's place among the other simulators
void R36InternalSimWindowOpen(const char *title);
void R36InternalSimWindowFrame(long frame);
void R36InternalSimWindowClose(void);

// sfx.c
void R36SfxInit(void);
void R36SfxClose(void);

// text.c, and raylib patch 6 (rtext.c)
void R36TextInit(void);

// r36.c: a full-screen part of the SDK that games may not use (the character editor), so r36.c must not refer to it (it
// would be linked into every game): it hands over its functions when it opens. update: as the keyboard's below.
typedef bool (*R36OverlayUpdate)(const bool *down, const bool *prev, Vector2 stick, float dt);
void R36InternalSetOverlay(R36OverlayUpdate update, void (*draw)(void));
void R36InternalOnClose(void (*close)(void));   // called once, before the window closes (up to 4 of them)
// Text files anywhere (the character maker's, the kept colours), written whole or not at all, making the folder. Load:
// malloc'd or NULL. Games save with r36.h's functions, which use the same writer inside saves/.
float R36InternalInView(const Vector2 *corners, float viewW, float viewH);   // how much of a quad's box shows, 0..1
float R36InternalBatchDepth(void);   // the depth of raylib's next 2D shape
bool R36InternalSaveText(const char *path, const char *text);
bool R36InternalSavePath(const char *name, char *out, size_t size);   // "saves/<name>" for a name a game gave, or false
// online.c: may a game go to this address? list: game.toml's `online`, NULL at its end. local: http://localhost too
bool R36InternalOnlineAllowed(const char *url, const char *const *list, bool local);
char *R36InternalLoadText(const char *path);


// r36.c, for tools with a mouse: asked when the player closes the window (NULL: it just closes). False: not yet (the page
// asks first, and calls R36Quit when it knows).
void R36InternalOnCloseWindow(bool (*mayClose)(void));

// mouse.c. A page of the SDK that covers the game calls R36InternalMousePage as it starts to draw: the mouse works on it
// in any game, and only its own hints can be clicked.
R36Mouse *R36InternalMouse(void);
void R36InternalMousePage(void);
void R36InternalMouseTarget(Rectangle at, R36Button button);
void R36InternalMouseUpdate(Vector2 point, bool down, float wheel, bool wanted, bool *buttons);
bool R36InternalMouseOver(Rectangle r);
void R36InternalMouseDraw(void);

// keyboard.c
void R36InternalKeyboardCancel(void);
void R36InternalKeyboardTyped(int key);   // a real keyboard's character, or '\b'
bool R36InternalKeyboardUpdate(const bool *down, const bool *prev, Vector2 stick, Vector2 rightStick, float dt);   // true: it has the buttons
void R36InternalKeyboardDraw(void);
void rlR36SetFontDefault(Font font, int sizeStep);
int rlR36TextSize(int fontSize);

// sounds.c
void R36SoundsInit(void);
void R36SoundsReload(void);
void R36SoundsClose(void);
void R36PlayAudition(const char *wavPath);

// music.c
void R36InternalMusicUpdate(void);         // once a frame
void R36InternalMusicSuspend(bool on);     // the browser tab is hidden
void R36InternalMusicClose(void);

// batch.c
void R36BatchSystemClose(void);

#ifdef __cplusplus
}
#endif

#endif
