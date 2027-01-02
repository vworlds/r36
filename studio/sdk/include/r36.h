// r36.h - the R36 game library.
//
// One game, three places to play it: the R36 handheld, the laptop (in a window that looks like the console)
// and a web browser (computer or phone). The library sits on top of raylib (https://www.raylib.com), so every
// raylib function (DrawTexture, DrawText, LoadSound, DrawModel, ...) works as usual. What r36 adds:
//
//   * R36Run(): the game loop. You write init/update/draw functions; r36 calls them.
//   * Buttons named like the console's buttons, which work with the console's gamepad, a keyboard,
//     a USB/Bluetooth gamepad and the touch screen of a phone.
//   * A "canvas": the game draws at a fixed size (1024x768 unless you ask for less) and r36 scales it to the screen.
//   * Start+Select held for one second always goes back to the console's menu.
//   * Sound effects without sound files, fast 3D batches, screenshots and remote control for debugging.
//
// Minimal game:
//
//   #include "r36.h"
//   static Vector2 pos = {512, 384};
//   static void Update(float dt) { pos = Vector2Add(pos, Vector2Scale(R36Stick(0), 300 * dt)); }
//   static void Draw(void) { ClearBackground(DARKBLUE); DrawCircleV(pos, 40, YELLOW); }
//   int main(void) { return R36Run((R36Game){ .title = "Hello", .update = Update, .draw = Draw }); }

#ifndef R36_H
#define R36_H

#include "raylib.h"
#include "raymath.h"

#include <stdbool.h>

#include "cJSON.h"   // comes with the studio: JSON for saves (below) and a game's own data files

#ifdef __cplusplus
extern "C" {
#endif

// The console's screen size. The canvas is this size unless R36Game.width/height say otherwise.
#define R36_SCREEN_WIDTH 1024
#define R36_SCREEN_HEIGHT 768

// ---------------------------------------------------------------------------------------------------------------
// Game loop

typedef struct R36Game {
    const char *title;          // shown in the window title and the browser tab
    int width, height;          // canvas size (0 = 1024x768). Use e.g. 640x480 for heavy 3D: it is scaled up.
                                // Any shape works: a 16:9 canvas (e.g. 960x540) gets black bars on the 4:3 screen
    bool pixelArt;              // scale the canvas with sharp square pixels instead of smoothing (pixel-art games)
    void (*init)(void);         // called once, after the window and audio exist: load textures and sounds here
    void (*update)(float dt);   // called every frame with the seconds since the last frame (capped at 0.1)
    void (*draw)(void);         // draw the game into the canvas (call ClearBackground first)
    void (*drawHud)(void);      // optional: drawn on top at the full 1024x768, sharp even if the canvas is smaller
    void (*close)(void);        // optional: save progress (and unload things). In a browser it runs when the tab is
                                // hidden or closed, maybe more than once, and the game may continue afterwards:
                                // do not free what the game still uses there
    bool mouse;                 // a tool that also uses a mouse, if there is one (R36GetMouse). Not for games
} R36Game;

// Runs the game until the player quits. Returns the exit code for main().
int R36Run(R36Game game);

// Ask the game to stop after this frame (goes back to the console's menu). Does nothing in a browser.
void R36Quit(void);

// Where the game is running.
typedef enum R36Platform { R36_PLATFORM_CONSOLE, R36_PLATFORM_DESKTOP, R36_PLATFORM_WEB } R36Platform;
R36Platform R36GetPlatform(void);

// Size of the canvas (R36Game.width/height, or 1024x768): the coordinates `draw` uses. Use these, not raylib's
// GetScreenWidth()/GetScreenHeight(), which give the window (bigger on the laptop and in browsers).
int R36CanvasWidth(void);
int R36CanvasHeight(void);

// Frames since the game started (useful for animations and logs).
long R36FrameCount(void);

// ---------------------------------------------------------------------------------------------------------------
// Buttons
//
// Named after the labels on the console. On the laptop keyboard:
//   arrows = d-pad (and left stick), Z = A, X = B, A = X, S = Y, Q = L1, W = R1, 1 = L2, 2 = R2,
//   Enter = Start, Backspace or Right Shift = Select, C = L3, V = R3, I J K L = right stick, F12 = screenshot.
// A gamepad's buttons are matched by position (the button where A is on the R36 is R36_A).
// The R36 has no keyboard, mouse or touch screen: read input only through these functions, not with raylib's
// IsKeyDown/GetMousePosition (on the laptop and in browsers the mouse and touch press the drawn console buttons).

typedef enum R36Button {
    R36_UP, R36_DOWN, R36_LEFT, R36_RIGHT,
    R36_A, R36_B, R36_X, R36_Y,
    R36_L1, R36_R1, R36_L2, R36_R2,
    R36_SELECT, R36_START,
    R36_L3, R36_R3,               // pressing the sticks
    R36_BUTTON_COUNT
} R36Button;

bool R36ButtonDown(R36Button button);       // held down now
bool R36ButtonPressed(R36Button button);    // went down this frame
bool R36ButtonReleased(R36Button button);   // went up this frame
const char *R36ButtonName(R36Button button); // "A", "UP", "START", ...

// Stick position, each axis from -1 to 1 (y is down). stick 0 = left, 1 = right.
// The left stick also follows the d-pad, so games work without sticks.
Vector2 R36Stick(int stick);

// The mouse, for tools that set R36Game.mouse (an editor used on a laptop). The buttons must do everything too: most
// consoles have no mouse. Every R36DrawHint drawn on the 1024x768 screen can then be clicked: it presses its button.
typedef struct R36Mouse {
    bool active;     // there is one over the screen, and it was used after the buttons. False: ignore the rest
    float x, y;      // on the 1024x768 screen
    bool down;       // the left button (or a finger on a touch screen)
    bool pressed;    // it went down this frame
    float wheel;     // how far the wheel turned this frame (up: more than 0)
} R36Mouse;
R36Mouse R36GetMouse(void);
bool R36MouseOver(Rectangle r);      // it is active and in r
bool R36MouseClicked(Rectangle r);   // and it was pressed there this frame

// ---------------------------------------------------------------------------------------------------------------
// Text and button hints
//
// Every game uses the studio's font, Press Start 2P (a pixel font, sdk/fonts): DrawText and MeasureText use it,
// at sizes rounded to a multiple of 8 (8, 16, 24, 32...) where it is sharp, so pick those sizes. It is wide: a
// character is as wide as the size (16 px text: 16 px per letter). It has the accents of Spanish and other Latin
// languages (á é ñ ¿ ¡ ü).
//
// Show buttons with their official glyphs, the same in every game, never as letters or keyboard keys:
//   R36DrawHint("{A} jump   {LEFT}{RIGHT} move   {START} pause", x, y, 16, WHITE);
// Glyphs: {A} {B} {X} {Y} (white, with the letter in its colour, as on the console), {UP} {DOWN} {LEFT} {RIGHT}
// {DPAD}, {L1} {R1} {L2} {R2}, {START} {SELECT}, {L3} {R3}.
void R36DrawHint(const char *text, float x, float y, int size, Color color);   // y: the top of the text; the
                                                                               // glyphs are taller, centred on it
int R36MeasureHint(const char *text, int size);                                // its width in pixels
void R36DrawButtonGlyph(R36Button button, float x, float y, int textSize);     // one glyph (x, y: its top-left)
int R36ButtonGlyphWidth(R36Button button, int textSize);
int R36TextSize(int size);   // the size DrawText really uses for `size` (rounded to a multiple of 8)

// ---------------------------------------------------------------------------------------------------------------
// The on-screen keyboard: for names, passwords, anything typed. One call opens it where you want it (x, y: its
// top-left on the 1024x768 screen; R36KeyboardWidth/Height to place it). While it is open the SDK draws it on top
// of everything and it takes the buttons: the game's R36ButtonPressed sees nothing, so the game keeps updating
// and drawing behind it without reacting. Check R36KeyboardResult() each frame:
//   static char name[32] = "";
//   if (R36ButtonPressed(R36_A)) R36KeyboardOpen(name, sizeof name, 320, 200, 0);
//   if (R36KeyboardResult() == R36_KEYBOARD_DONE) StartGame(name);   // DONE/CANCELLED are reported once
// The player moves over the keys with the d-pad or stick and types with A; B deletes, X is shift (twice: caps),
// Y is space, L1/R1 switch to symbols, the right stick moves the text cursor (typing and B work there), START is OK,
// SELECT cancels (the text stays as it was).

typedef enum R36KeyboardState {
    R36_KEYBOARD_CLOSED,      // not open (and nothing new to report)
    R36_KEYBOARD_OPEN,        // the player is typing
    R36_KEYBOARD_DONE,        // OK: the text is in the buffer
    R36_KEYBOARD_CANCELLED,   // cancelled: the buffer is unchanged
} R36KeyboardState;

enum {
    R36_KEYBOARD_PASSWORD = 1,   // shows * (the last letter typed shows for a moment; L3/R3 shows it all)
    R36_KEYBOARD_NO_HINTS = 2,   // no button hints under the keys (smaller)
};

void R36KeyboardOpen(char *text, int capacity, float x, float y, int flags);   // text: the start and the result
R36KeyboardState R36KeyboardResult(void);
bool R36KeyboardIsOpen(void);
int R36KeyboardWidth(void);    // its size, to place it (the height depends on the flags it was last opened with)
int R36KeyboardHeight(void);

int R36FitText(const char *text, int size, int maxWidth);   // the largest size up to `size` at which it fits

// ---------------------------------------------------------------------------------------------------------------
// The game's own sounds: recipes in assets/sounds.ini (a [palette] that gives them one style, then a [section] per
// sound), made into sounds when the game starts. `r36 sound` plays, draws and checks them; docs: r36 docs sound.

// Plays a sound from assets/sounds.ini by its [name], once. An unknown name is written to the log (once).
void R36PlaySound(const char *name);
// Same, with a pitch multiplier (1 = normal, 2 = one octave up), e.g. higher for each coin in a row.
void R36PlaySoundPitch(const char *name, float pitch);
bool R36HasSound(const char *name);
// Loads another recipe file in place of assets/sounds.ini (loaded by itself when it exists). False on errors
// (they are in the log); the sounds loaded before stay.
bool R36LoadSounds(const char *path);

// ---------------------------------------------------------------------------------------------------------------
// Music: one tune at a time, an intro once and then its loop for ever, with no gap. It goes on while the game loads
// a level (in the browser it may stop meanwhile). `r36 music add` makes the files from a WAV, MP3, OGG or FLAC; docs: r36 docs music.

// Plays assets/music/meadow-intro.qoa once, then meadow-loop.qoa for ever, for the name "assets/music/meadow". With
// just meadow.qoa, all of it loops; with just an intro, it plays once (a jingle). Another tune first fades out over
// fadeSeconds (0: cut); nothing playing: starts at once. The tune that plays already goes on, so calling this at
// every level start is fine. Ends a pause. Call it before loading a level: the fade then covers the loading.
void R36PlayMusic(const char *name, float fadeSeconds);
void R36StopMusic(float fadeSeconds);    // the next R36PlayMusic starts its tune from the beginning
void R36PauseMusic(bool paused);         // it goes on from where it was
void R36SetMusicVolume(float volume);    // 0 to 1, at first 0.6 (under the sound effects); lower it while someone talks
bool R36MusicPlaying(void);              // false when stopped, or when a jingle is over (true while paused)

// ---------------------------------------------------------------------------------------------------------------
// Built-in sound effects, made on the fly (no files needed). Each call plays the sound once. For a game's own set
// of sounds in one style, use R36PlaySound and assets/sounds.ini instead.

typedef enum R36Sfx {
    R36_SFX_COIN, R36_SFX_JUMP, R36_SFX_HIT, R36_SFX_EXPLOSION, R36_SFX_POWERUP, R36_SFX_BLIP, R36_SFX_LASER,
    R36_SFX_COUNT
} R36Sfx;

void R36PlaySfx(R36Sfx sfx);
// Same, with a pitch multiplier (1 = normal, 2 = one octave up) for variety.
void R36PlaySfxPitch(R36Sfx sfx, float pitch);

// ---------------------------------------------------------------------------------------------------------------
// Fast 3D: batches
//
// Drawing many copies of a mesh one by one (DrawMesh, DrawModel, DrawCube) is slow on the console.
// A batch draws all copies of one mesh in a single GPU call, each with its own position and colour.
//   R36Batch *trees = R36BatchCreate(GenMeshCone(1, 3, 8), true);   // true: static, filled once
//   for (...) R36BatchAdd(trees, MatrixTranslate(x, 0, z), DARKGREEN);
//   ... in draw(), between BeginMode3D and EndMode3D:  R36BatchDraw(trees);
// For things that move, create the batch with isStatic = false, call R36BatchClear() every frame and add again.

typedef struct R36Batch R36Batch;

R36Batch *R36BatchCreate(Mesh mesh, bool isStatic);  // the mesh must be uploaded (GenMesh* functions do that)
void R36BatchAdd(R36Batch *batch, Matrix transform, Color color);
void R36BatchClear(R36Batch *batch);
void R36BatchSetTexture(R36Batch *batch, Texture2D texture);  // optional; uses the mesh's texture coordinates
void R36BatchDraw(R36Batch *batch);
int R36BatchCount(const R36Batch *batch);
void R36BatchFree(R36Batch *batch);   // also unloads the mesh

// Lighting and fog used by batches: a sun direction (towards the light), its colour and the ambient light.
void R36SetLight(Vector3 sunDirection, Color sun, Color ambient);
// Fog fades to this colour between start and end distance from the camera (end <= 0 turns fog off).
void R36SetFog(Color color, float start, float end);

// ---------------------------------------------------------------------------------------------------------------
// Vibration. The console has a vibration motor (on or off, no strength). In a browser, phones and gamepads with
// rumble vibrate; on the laptop and in browsers the drawn console shakes. Use short buzzes (0.1 to 0.5 seconds)
// for hits, crashes and big moments. A new call replaces the one still running; 0 stops it.

void R36Vibrate(float seconds);

// ---------------------------------------------------------------------------------------------------------------
// CPU power. How fast the console's CPU runs at least; the console goes faster by itself when it is busy. Every game starts
// with NORMAL, which is right for most of them. More power empties the battery sooner and warms the console, so go back
// when the heavy part is over. Change it at any time; calling it every frame with the same value costs nothing. It does
// nothing on the laptop and in browsers, and ends with the game, also when it crashes.

typedef enum R36Power {
    R36_POWER_LOW,      // 408 MHz: menus, pause, turn-based games. A game with much moving may miss frames
    R36_POWER_NORMAL,   // 1008 MHz
    R36_POWER_HIGH,     // 1512 MHz, the fastest: loading, or a game that NORMAL leaves below 60 fps
} R36Power;
void R36SetPower(R36Power power);

// ---------------------------------------------------------------------------------------------------------------
// Stick lights. Each stick has a ring of 8 RGB lights; both rings always show the same 8 colours. Light 0 is at
// about 8 o'clock, then clockwise, 45 degrees apart (1: 9 o'clock... 4: 1 o'clock, 6: 4 o'clock). Each light takes
// any colour; a darker colour is a dimmer light (Fade(RED, 0.3f): red at 30%). The ring blurs neighbours a little.
// Change them every frame if you like (they are sent only when they change). The drawn console on the laptop and
// in browsers shows them too. They turn off when the game ends. Ideas: flash on hits and coins, a colour per
// player or weapon, an effect while a power-up lasts, a light pointing where the ball is.

#define R36_STICK_LIGHTS 8
void R36SetStickLight(int index, Color color);   // one light (stops an effect; its look stays as the start)
void R36SetStickLights(const Color colors[R36_STICK_LIGHTS]);
void R36SetAllStickLights(Color color);
void R36StickLightsOff(void);                    // also stops an effect and a flash
// Light the side of the rings facing `direction` (screen directions: x right, y down; {0,-1}: up), fading
// towards the sides; the others go off. For a light pointing at the ball, the exit, the enemy, the stick.
// A zero direction turns them off.
void R36PointStickLights(Vector2 direction, Color color);

// Effects run by themselves, every frame, until another effect, R36SetStickLight(s) or R36StickLightsOff.
// `speed`: turns or cycles per second (0.5: one every 2 seconds). Starting the effect already running with the
// same colour does not restart it, so calling it every frame is fine.
typedef enum R36LightEffect {
    R36_LIGHTS_OFF,             // (no effect: the colours set with R36SetStickLight(s))
    R36_LIGHTS_SOLID,           // every light `color`
    R36_LIGHTS_SPIN,            // a light going round clockwise, with a fading tail
    R36_LIGHTS_BREATHE,         // all of them slowly brighter and dimmer
    R36_LIGHTS_RAINBOW,         // a turning rainbow (`color` is not used)
    R36_LIGHTS_BLINK,           // all on, all off
} R36LightEffect;
void R36StickLightEffect(R36LightEffect effect, Color color, float speed);

// A flash on top of whatever shows: every light `color` for `seconds`, off as long, `times` times; then what was
// there comes back. For hits, coins, explosions (0.08 to 0.2 seconds, 1 to 3 times). A new flash replaces one running.
void R36FlashStickLights(Color color, float seconds, int times);

void R36SetStickLightBrightness(float brightness);   // all of them, 0..1 (default 1)

// ---------------------------------------------------------------------------------------------------------------
// Saving (high scores, progress, what the player made...). A game has a folder of its own for it, saves/: on the
// console and the laptop it is next to the game (`r36 push` never touches it; on the laptop it is in
// build/desktop/dist, so `r36 clean` forgets it), in browsers it is kept in the browser. These functions are the way
// to write there. A name is letters, digits, _ - . and / for folders ("ghosts/track1.bin"), without "saves/".
// Writing takes time on the console's card: save when something changes (level done, checkpoint), never every frame.
//
// Most games keep everything in one JSON file. Keep the values in your own variables; to save, build the whole
// object again from them:
//
//     cJSON *save = R36LoadJson("save");                 // at the start. NULL: nothing saved yet
//     best = R36JsonInt(save, "best", 0);                // 0: what it is when there is no save, or no "best" in it
//     cJSON_Delete(save);                                // (fine with NULL)
//
//     cJSON *save = cJSON_CreateObject();                // when something changed
//     cJSON_AddNumberToObject(save, "best", best);
//     R36SaveJson("save", save);                         // writes saves/save.json and frees the object
//
// The rest of JSON (texts, arrays, objects inside objects) is cJSON's own API: cJSON.h. A save made by an older
// version of the game comes back too: expect missing things in it (R36JsonInt's fallback) and skip unknown ones.

bool R36SaveJson(const char *name, cJSON *object);   // saves/<name>.json. Frees the object, also when it fails (false)
cJSON *R36LoadJson(const char *name);                // NULL: not there, or not JSON. cJSON_Delete it
int R36JsonInt(const cJSON *object, const char *name, int fallback);   // the number (true: 1, false: 0), else fallback

// Files of any kind (a recorded run, a level the player built). A failed save (false) leaves the last one as it was.
bool R36SaveFile(const char *name, const void *data, int size);
void *R36LoadFile(const char *name, int *size);      // NULL: not there. A 0 follows the data, so a text is a string;
                                                     // size may be NULL. free() it
bool R36DeleteFile(const char *name);                // true: it is gone (also when it was not there)

// ---------------------------------------------------------------------------------------------------------------
// Language: the studio's own screens (the character editor) in the player's language. The game's own texts are the
// game's. "en" at the start; "es" is Spanish. A code the studio does not have shows English.
void R36SetLanguage(const char *code);
const char *R36Language(void);

// ---------------------------------------------------------------------------------------------------------------
// Online: fetching a file from a server, or sending it data and keeping its answer (a level made for this player).
//
// A game goes only to the addresses its game.toml lists, and the author agrees to each one:
//
//     online = ["https://levels.example.com/mygame/"]    # every address that starts like this
//
// Always https:// (http://localhost or http://127.0.0.1 also work on the laptop and in the browser, for a server you
// are making). The file lands in saves/, read with R36LoadFile or R36LoadJson. One at a time, and it never makes the
// game wait: start it, then ask R36Online() every frame while a "loading" screen shows.
//
//     R36Upload("https://levels.example.com/mygame/next", text, (int)strlen(text), "level.json");
//     ...
//     if (R36Online() == R36_ONLINE_DONE) { cJSON *level = R36LoadJson("level"); ... R36OnlineCancel(); }
//     if (R36Online() == R36_ONLINE_FAILED) ...          // play on without it: the console is often offline
//
// Send only what the game needs (its own state). Never a name, a place, a photo or anything else about the player,
// and no passwords or keys: anyone with the game can read them. An answer is at most 8 MB, an upload 1 MB, and it
// gives up after 2 minutes. What comes back is a stranger's file: check every value in it before using it.
// In a browser the server must also allow the game's page (CORS headers).

typedef enum R36OnlineState { R36_ONLINE_IDLE, R36_ONLINE_BUSY, R36_ONLINE_DONE, R36_ONLINE_FAILED } R36OnlineState;

bool R36Download(const char *url, const char *saveAs);   // GET. false: not started (not in the list, a bad name, busy)
// POST: sends the data (as JSON when it starts with { or [) and saves the answer as saves/<answerAs>
bool R36Upload(const char *url, const void *data, int size, const char *answerAs);
R36OnlineState R36Online(void);      // DONE: the file is in saves/. It stays DONE or FAILED until the next one starts
const char *R36OnlineError(void);    // after FAILED: "not allowed", "no network", "refused" (the server said no),
                                     // "too big", "too slow", "not safe", "no curl", "bad name" or "failed"
void R36OnlineCancel(void);          // stops the one going, if any, and returns to IDLE

// ---------------------------------------------------------------------------------------------------------------
// Debugging

// Print a line to the game's log (the console keeps it in /tmp/r36/<game>.log). printf-style.
void R36Log(const char *format, ...);

// Save a screenshot of the canvas (what the console screen shows) as a PNG file.
void R36Screenshot(const char *path);

#ifdef __cplusplus
}
#endif

// The 2D game layer (Phaser-style sprites, tilemaps, camera, physics, tweens...): see r36_2d.h.
#include "r36_2d.h"

// Characters made of parts, and the character editor: see r36_character.h.
#include "r36_character.h"

#endif // R36_H
