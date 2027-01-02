// r36_2d.h - the 2D game layer: scenes, sprites and animations, tilemaps from Tiled, a camera, arcade physics,
// tweens, timers, text and particles. Included by r36.h. If you know Phaser, this works the same way:
//
//   Phaser                                      r36
//   this.load.spritesheet('hero', 'hero.png',   R36LoadSheet("hero", "assets/hero.png", 32, 32);
//     {frameWidth: 32, frameHeight: 32})
//   this.anims.create({key: 'run', frames:      R36AddAnim("run", "hero", 0, 5, 10, R36_LOOP);
//     ..., frameRate: 10, repeat: -1})
//   hero = this.physics.add.sprite(x, y, 'hero')  hero = R36AddSprite(x, y, "hero"); R36EnableBody(hero);
//   hero.play('run'); hero.setVelocityX(160)      R36Play(hero, "run"); hero->body.vx = 160;
//   hero.body.blocked.down                        hero->body.blocked.down
//   this.physics.add.collider(hero, ground)       R36AddCollider(hero, ground, NULL);
//   this.cameras.main.startFollow(hero)           R36CameraFollow(hero, 0.1f);
//   this.add.text(x, y, 'Hi', {fontSize: 32})     R36AddText(x, y, "Hi", (R36TextStyle){.size = 32});
//   this.tweens.add({targets: coin, y: 100, ...}) R36TweenTo(&coin->y, 100, 0.5f, R36_EASE_SINE_IN_OUT);
//   this.time.delayedCall(1000, fn)               R36After(1.0f, fn, NULL);
//   this.scene.start('Game', {level: 2})          R36StartScene(&GameScene, &level);
//
// How it works: add objects once (usually in a scene's create function), change their fields in update, and
// r36 moves, animates, collides and draws them every frame by itself, in the order of their `depth`. Times are
// in seconds, angles in degrees, positions in world pixels (the game canvas, R36Game.width x height; the
// camera decides which part of the world is on screen). Everything also works in C++.
//
// Speed: on the console a frame has room for about two screens of see-through scenery plus sprites and text
// (R36GetStats().screens and `r36 status` show how much a game draws). r36 draws
// solid pixels first and skips what is hidden behind them, caches scenery that does not move (R36AddLayer,
// tile layers) and draws only the parts with something in them. So: paint big static scenery into a layer
// instead of drawing it every frame, keep sprites of the same sheet at the same depth, and see `r36 status`.
//
// Plain raylib drawing still works: draw() runs after the world, in canvas coordinates; R36AddDrawing() draws
// with raylib inside the world, at a depth, every frame.
//
// Just a renderer: games that keep their own rules (their own physics, clock and tests) can use only sprites,
// texts, layers and drawings and set x, y, frame... every frame. Sprites without a body cost no physics.
// Object pointers stay valid until R36Destroy (removed at the end of that frame); destroying while looping over
// a group is safe.
#ifndef R36_2D_H
#define R36_2D_H

#include "raylib.h"
#include <stdbool.h>

#if defined(__cplusplus)
extern "C" {
#endif

// ---------------------------------------------------------------------------------------------------------------
// Scenes: a title screen, the game, a game-over screen... Starting a scene removes every object, timer and tween
// of the one before, then calls its create(); its update(dt) runs every frame after R36Game.update.

typedef struct R36Scene {
    const char *name;
    void (*create)(void);
    void (*update)(float dt);
} R36Scene;

void R36StartScene(const R36Scene *scene, void *data);   // at the start of the next frame, before update (safe
                                                          // from anywhere; from init: before the first update);
void R36RestartScene(void);                               // data is for the scene: R36SceneData()
const R36Scene *R36CurrentScene(void);
void *R36SceneData(void);
// Pause stops r36's physics, animations, tweens, timers and particles, except for objects, tweens and timers
// with ignorePause (a pause menu or a dialog on top keeps moving). Games with their own clock just don't pause.
void R36Pause(bool paused);
bool R36Paused(void);
// Physics, tweens and timers advance in fixed steps of `seconds` (e.g. 1/60.0f) instead of the frame time,
// so a game plays the same on every machine. 0 (default): one step per frame.
void R36SetFixedStep(float seconds);

// ---------------------------------------------------------------------------------------------------------------
// Images and sprite sheets, loaded once by a name ("key"). Keys stay loaded across scenes.

void R36LoadSheet(const char *key, const char *path, int frameWidth, int frameHeight);   // 0, 0: one frame
void R36AddSheet(const char *key, Image image, int frameWidth, int frameHeight);         // from a made Image
// Shown at `scale` times the image size: drawings made at 2x for sharpness use 0.5 (sprites, particles).
void R36SetSheetScale(const char *key, float scale);
bool R36SheetFrameSize(const char *key, float *width, float *height);   // as shown (scaled); false: no sheet
// A .ttf/.otf for R36AddText, at `size` pixels (it is scaled for other sizes). Loads ASCII, Spanish and other
// Latin letters (á é ñ ¿ ¡ ü ç...), arrows ← → ↑ ↓ and bullets • ●, plus `extraChars` (UTF-8, or NULL).
// Characters missing from a font are taken from its `fallback` font (a key, or NULL).
void R36LoadFont(const char *key, const char *path, int size, const char *extraChars, const char *fallback);

// Animations: frames `first` to `last` of a sheet, `fps` frames per second, repeated `repeat` more times
// (R36_LOOP: forever; 0: play once and stop on the last frame).
#define R36_LOOP (-1)
void R36AddAnim(const char *key, const char *sheet, int first, int last, float fps, int repeat);
void R36AddAnimFrames(const char *key, const char *sheet, const int *frames, int count, float fps, int repeat);

typedef enum R36BlendMode { R36_BLEND_NORMAL, R36_BLEND_ADD } R36BlendMode;

// ---------------------------------------------------------------------------------------------------------------
// The fields every object has (sprites, texts, layers, tile layers, emitters, drawings).

#define R36_OBJECT_FIELDS                                                                                        \
    int kind_;                /* (internal) */                                                                   \
    float x, y;               /* position in the world (of the origin) */                                        \
    float angle;              /* degrees, clockwise */                                                            \
    float scaleX, scaleY;     /* 1: natural size */                                                              \
    float originX, originY;   /* the point x, y refers to: 0,0 top-left, 0.5,0.5 centre (sprites, texts) */     \
    float alpha;              /* 0 invisible .. 1 opaque */                                                       \
    Color tint;               /* WHITE: unchanged */                                                              \
    bool visible;             /* false: not drawn (still updated) */                                             \
    bool flipX, flipY;        /* mirror */                                                                        \
    int depth;                /* drawing order: higher is in front; equal: the order they were added */          \
    float scrollFactorX;      /* 1: moves with the world, 0: fixed on the screen (HUD), 0.3: far away */       \
    float scrollFactorY;      /* (parallax: e.g. X 0.3 and Y 1 for a background that only lags sideways) */    \
    R36BlendMode blend;       /* R36_BLEND_NORMAL or R36_BLEND_ADD (glow: adds light) */                         \
    bool ignorePause;         /* keeps animating while R36Pause(true) */                                          \
    int tag;                  /* free for the game (e.g. what kind of enemy) */                                 \
    void *data                /* free for the game */

// ---------------------------------------------------------------------------------------------------------------
// Sprites: an image or a frame of a sheet, with optional animation and physics body.

typedef struct R36Body {
    bool enabled;               // R36EnableBody turned it on
    float vx, vy;               // velocity, pixels per second (vy > 0 goes down)
    float ax, ay;               // acceleration
    float dragX, dragY;         // slows the velocity down when there is no acceleration (pixels/s²)
    float maxVx, maxVy;         // speed limits (0: none)
    float bounce;               // 0: stop at walls, 1: bounce back at full speed
    bool allowGravity;          // true by default
    bool immovable;             // not pushed by other bodies (moving platforms, walls)
    bool collideWorldBounds;    // stays inside R36SetWorldBounds
    float width, height;        // collision box (default: the frame size), and its offset from the top-left
    float offsetX, offsetY;     // of the frame
    struct { bool up, down, left, right; } blocked;    // against the world bounds or a solid tile this frame
    struct { bool up, down, left, right; } touching;   // against another body (a platform, a box) this frame
    bool onFloor;               // standing on something: blocked.down or touching.down
} R36Body;

struct R36Character;

typedef struct R36Sprite {
    R36_OBJECT_FIELDS;
    int frame;                  // frame of its sheet being shown
    const char *anim;           // key of the animation playing, or NULL
    bool active;                // false after R36Destroy (removed at the end of the frame)
    R36Body body;
    struct R36Character *character;   // what an actor (r36_character.h: R36AddActor) looks like; NULL: a plain sprite
} R36Sprite;

R36Sprite *R36AddSprite(float x, float y, const char *sheet);   // centred on x, y (origin 0.5, 0.5)
void R36SetSheet(R36Sprite *s, const char *sheet);
void R36Play(R36Sprite *s, const char *anim);   // keeps playing if it already plays this one
void R36StopAnim(R36Sprite *s);
bool R36AnimDone(const R36Sprite *s);           // a non-looping animation reached its end
void R36Destroy(void *object);                  // any object: sprite, text, emitter, layer...
float R36Width(const R36Sprite *s);             // as shown: frame size times scale
float R36Height(const R36Sprite *s);
void R36SetDisplaySize(R36Sprite *s, float width, float height);   // sets scaleX, scaleY

// Groups: lists of sprites (enemies, coins, bullets) to collide or loop over. Destroyed sprites leave them.
typedef struct R36Group R36Group;
R36Group *R36AddGroup(void);
void R36GroupAdd(R36Group *g, R36Sprite *s);
int R36GroupCount(const R36Group *g);
R36Sprite *R36GroupGet(const R36Group *g, int i);   // for (int i = 0; i < R36GroupCount(g); i++) ...
// (sprites destroyed this frame are still in the group until the frame ends: check s->active)

// ---------------------------------------------------------------------------------------------------------------
// Physics (like Phaser's Arcade physics): boxes that move, fall and collide. Bodies move after update().

void R36EnableBody(R36Sprite *s);
void R36SetBodySize(R36Sprite *s, float width, float height, float offsetX, float offsetY);
void R36SetGravity(float x, float y);                            // e.g. R36SetGravity(0, 900)
void R36SetWorldBounds(float x, float y, float width, float height);   // default: the canvas
// What happens when two things touch, checked every frame. `a` and `b` can each be a sprite, a group or a tile
// layer. A collider pushes them apart; an overlap only reports. onHit may be NULL; for a tile it gets b = NULL.
// An overlap with a tile layer calls onHit(sprite, NULL) once per step while the sprite's box touches any non-empty
// tile (hazards, ladders, water; R36TileAt tells which tile). A collider between two tile layers does nothing, and
// a collider with a tile layer needs a body on the sprite: both log a line once.
typedef void (*R36HitFn)(R36Sprite *a, R36Sprite *b);
void R36AddCollider(void *a, void *b, R36HitFn onHit);
void R36AddOverlap(void *a, void *b, R36HitFn onHit);
bool R36Overlaps(const R36Sprite *a, const R36Sprite *b);       // a one-off check
void R36ShowBodies(bool show);                                  // draws the collision boxes (debugging)
// An invisible, immovable box to collide with: walls and platforms drawn as rectangles in Tiled.
R36Sprite *R36AddZone(float x, float y, float width, float height);   // x, y: top-left

// ---------------------------------------------------------------------------------------------------------------
// Text, drawn once into a texture (with an outline if asked) and redrawn only when it changes.

typedef enum R36Align { R36_ALIGN_LEFT, R36_ALIGN_CENTER, R36_ALIGN_RIGHT } R36Align;

typedef struct R36TextStyle {
    float size;                 // pixels (default 24)
    Color color;                // default WHITE
    Color outline;              // outline colour (used when outlineWidth > 0)
    float outlineWidth;
    const char *font;           // key from R36LoadFont, or NULL
    float lineSpacing;          // for text with \n (default: size * 1.2)
    R36Align align;             // lines of a multi-line text: R36_ALIGN_LEFT, _CENTER or _RIGHT
} R36TextStyle;

typedef struct R36Text {
    R36_OBJECT_FIELDS;
    char text[256];             // read only: change it with R36SetText
} R36Text;

R36Text *R36AddText(float x, float y, const char *text, R36TextStyle style);   // origin: top-left
void R36SetText(R36Text *t, const char *format, ...);   // printf-style; redrawn only if it changed, so calling
                                                        // it every frame is fine
float R36TextWidth(const R36Text *t);                   // as shown; measuring only: safe to call anywhere, also while drawing
float R36TextHeight(const R36Text *t);

// ---------------------------------------------------------------------------------------------------------------
// Layers: big scenery painted once with raylib (rectangles, circles, textures...) and kept. paint() draws in
// the layer's own coordinates (0, 0 is its top-left, `self` is the layer: use self->data to tell layers
// apart); r36 calls it again for parts it needs to (re)paint, so it must draw the same picture every time.
// Only the parts on screen with something in them are drawn; parts with only the camera's background colour
// count as empty. A parallax layer (scrollFactorX < 1) is seen across R36ParallaxSize(levelWidth, factor).
// Layers use x, y, alpha, visible, depth, scrollFactorX/Y and blend (not angle, scale or flip).

typedef struct R36Layer {
    R36_OBJECT_FIELDS;
    float width, height;
} R36Layer;

R36Layer *R36AddLayer(float width, float height, void (*paint)(R36Layer *self));
void R36RepaintLayer(R36Layer *layer);   // the picture changed
// Only the part that changed (layer coordinates): cheaper for big layers with small changes (a HUD's numbers).
void R36RepaintLayerArea(R36Layer *layer, Rectangle area);
// Inside paint(): the part of the layer being painted (a 256x256 piece). Skip what is outside it, so a
// level-wide layer does not draw the whole level for each piece:
//   Rectangle area = R36PaintArea(); if (!CheckCollisionRecs(area, shapeBounds)) continue;
Rectangle R36PaintArea(void);
// The width a layer needs to fill the view while the camera crosses a level `levelSize` wide (or high).
float R36ParallaxSize(float levelSize, float scrollFactor);

// Drawings: raylib drawing every frame, in world coordinates, at a depth (things that change all the time).
typedef struct R36Drawing {
    R36_OBJECT_FIELDS;
    void (*draw)(struct R36Drawing *self);
} R36Drawing;

// draw() uses world coordinates, moved by the drawing's x, y and scrollFactor (0: screen coordinates); alpha,
// tint, angle and scale are not applied: use Fade() on the colours.
R36Drawing *R36AddDrawing(int depth, void (*draw)(R36Drawing *self));

// ---------------------------------------------------------------------------------------------------------------
// Tilemaps made with the Tiled editor (mapeditor.org), saved as JSON (.tmj; tilesets inside it or as .tsj).
// Tiles with a custom property `collides` = true are solid; R36SetTileCollision makes every tile solid.

typedef struct R36Tilemap {
    int width, height;          // in tiles
    int tileWidth, tileHeight;
    float widthPixels, heightPixels;
} R36Tilemap;

typedef struct R36TileLayer {
    R36_OBJECT_FIELDS;
    R36Tilemap *map;
} R36TileLayer;

typedef enum R36MapShape { R36_SHAPE_RECT, R36_SHAPE_POINT, R36_SHAPE_ELLIPSE, R36_SHAPE_POLYGON, R36_SHAPE_POLYLINE } R36MapShape;

typedef struct R36MapObject {   // from an object layer: where the player starts, enemies, coins, doors...
    char name[64];
    char className[64];         // Tiled's "Class" (older maps: "Type")
    R36MapShape shape;
    float x, y, width, height;  // the box before rotation: top-left and size (points: width = height = 0)
    float rotation;             // degrees, clockwise (Tiled's rotation), around the box's centre: the centre is
                                // always (x + width/2, y + height/2), turned or not. Polygons: around (x, y)
    int id;
    const void *props;          // its custom properties: read them with R36PropString/Int/...
                                // (a tile object also has its tile's, from the tileset; its own win)
    int tile;                   // a tile object (Insert Tile in Tiled): its tile number (0: not one). It takes
    bool flipX, flipY;          // the tile's class when it has none. R36AddMapSprite makes it a sprite.
    int pointCount;             // polygons (closed) and polylines (open, paths): their points in world pixels,
    const Vector2 *points;      // turned already (Tiled's rotation around x, y). They die with the map, like props.
} R36MapObject;

// A map lasts until the next scene starts (R36StartScene / R36RestartScene): load it in the scene's `create`, not in
// R36Game.init or a global. A map kept past that is refused (NULL/0 and a log line). R36MapObject copies and their
// `props` point into the map: they die with it too, so copy the values you need (R36PropInt...) while it lives.
// Tests load maps too (no window needed); there, everything the 2D layer holds is freed after each test by itself.
R36Tilemap *R36LoadTilemap(const char *path);
// A map that is not a file of the game (made while playing, or saved earlier: R36LoadFile gives its text): Tiled's
// JSON, as in a .tmj. Its tilesets' files and pictures are looked for from inFolder ("assets/levels": a tileset
// "../tiles/cave.tsj" is then assets/tiles/cave.tsj), as if the map were a file there.
R36Tilemap *R36LoadTilemapText(const char *json, const char *inFolder);
void R36UnloadTilemap(R36Tilemap *map);         // frees it now, with its tile layers (a tool or test that loads many
                                                // maps; a game seldom needs it: the next scene frees them)
R36TileLayer *R36AddTileLayer(R36Tilemap *map, const char *layerName);
void R36SetTileCollision(R36TileLayer *layer, bool allTiles);
int R36GetTile(const R36TileLayer *layer, int col, int row);           // tile number (0: empty)
void R36SetTile(R36TileLayer *layer, int col, int row, int tile);
int R36TileAt(const R36TileLayer *layer, float worldX, float worldY);  // the tile under a world position
bool R36TileSolid(const R36TileLayer *layer, int col, int row);       // stops bodies (`collides`, or all)
// A tile's own collision shape, drawn in Tiled's tile collision editor (in the tileset). A solid tile (`collides`)
// without shapes collides as its whole square. In the tile's pixels (0,0: its top-left), its flips applied.
#define R36_TILE_SHAPE_POINTS 8
typedef struct R36TileShape {
    R36MapShape shape;          // RECT, ELLIPSE or POLYGON
    float x, y, width, height;  // the bounds: the rectangle or ellipse itself
    int pointCount;             // POLYGON: its points (Box2D uses their convex hull)
    Vector2 points[R36_TILE_SHAPE_POINTS];
} R36TileShape;
int R36TileShapes(const R36TileLayer *layer, int col, int row, R36TileShape *out, int max);   // how many (0: the square)
int R36MapObjects(const R36Tilemap *map, const char *layerName, R36MapObject *out, int max);
bool R36FindMapObject(const R36Tilemap *map, const char *name, R36MapObject *out);
// Is the world point (x, y) inside the object? Rectangles and ellipses (turned or not) and polygons; points and
// polylines have no inside (false). For areas: a bee stays inside its polygon, a door opens in its rectangle.
bool R36MapObjectContains(const R36MapObject *obj, float x, float y);
// A sprite showing a tile object: centred on it, turned, flipped and sized as in Tiled, and playing the tile's
// animation if it has one. Tiles animated in Tiled's tileset also animate in tile layers, by themselves.
R36Sprite *R36AddMapSprite(R36Tilemap *map, const R36MapObject *tileObject);
// Custom properties of a map object, or of the map itself (R36MapProps(map)); `fallback` when missing.
const void *R36MapProps(const R36Tilemap *map);
const char *R36PropString(const void *props, const char *name, const char *fallback);
int R36PropInt(const void *props, const char *name, int fallback);
float R36PropFloat(const void *props, const char *name, float fallback);
bool R36PropBool(const void *props, const char *name, bool fallback);
// e.g. R36PropInt(enemy.props, "hp", 3), R36PropString(R36MapProps(map), "music", "song.ogg")
const char *R36PropName(const void *props, int index);   // the index-th property's name (NULL: no more)
const char *R36PropType(const void *props, const char *name);   // "string", "int", "float", "bool", "color"...

// ---------------------------------------------------------------------------------------------------------------
// The camera: which part of the world is on screen.

typedef struct R36Camera {
    float x, y;                 // world position of the screen's top-left (Phaser: scrollX, scrollY)
    float zoom;                 // 1: normal
    Color background;           // cleared to this before drawing (default BLACK)
    bool roundPixels;           // draw at whole pixels: no blur or seams while scrolling (default true)
} R36Camera;

R36Camera *R36MainCamera(void);
void R36CameraFollow(R36Sprite *target, float lerp);   // 1: stick to it, 0.1: smooth; NULL stops following
// The same with separate smoothing per axis, the target kept `offset` pixels from the centre, and a dead zone:
// a box in the middle of the screen where the target moves without the camera following (0, 0: none).
void R36CameraFollowEx(R36Sprite *target, float lerpX, float lerpY, float offsetX, float offsetY);
void R36CameraDeadzone(float width, float height);
void R36CameraBounds(float x, float y, float width, float height);   // never show outside this
void R36CameraShake(float seconds, float strength);   // strength in pixels
void R36CameraFlash(float seconds, Color color);
void R36CameraFade(float seconds, Color color);       // to the colour (fade out); R36CameraFadeIn back
void R36CameraFadeIn(float seconds, Color color);
Vector2 R36WorldToScreen(Vector2 world);
Vector2 R36ScreenToWorld(Vector2 screen);

// ---------------------------------------------------------------------------------------------------------------
// Tweens: change a number smoothly over time (position, alpha, scale, angle, any float).

typedef enum R36Ease {
    R36_EASE_LINEAR, R36_EASE_SINE_IN, R36_EASE_SINE_OUT, R36_EASE_SINE_IN_OUT, R36_EASE_QUAD_IN,
    R36_EASE_QUAD_OUT, R36_EASE_QUAD_IN_OUT, R36_EASE_CUBIC_OUT, R36_EASE_BACK_OUT, R36_EASE_BOUNCE_OUT,
    R36_EASE_ELASTIC_OUT
} R36Ease;

typedef struct R36Tween {
    float delay;                // seconds before it starts
    float hold;                 // seconds at the end value before going back (yoyo) or completing
    bool yoyo;                  // go back to the start value afterwards
    bool ignorePause;
    int repeat;                 // more times (R36_LOOP: forever)
    void (*onComplete)(void *data);
    void *data;
} R36Tween;

R36Tween *R36TweenTo(float *value, float to, float seconds, R36Ease ease);   // set its fields right after
void R36StopTweens(const void *object);   // the tweens changing this object's fields (or this float);
                                          // R36Destroy does it by itself

// Timers
typedef struct R36Timer R36Timer;
R36Timer *R36After(float seconds, void (*fn)(void *data), void *data);   // once
R36Timer *R36Every(float seconds, void (*fn)(void *data), void *data);   // again and again
void R36CancelTimer(R36Timer *timer);
void R36TimerIgnorePause(R36Timer *timer, bool ignore);

// ---------------------------------------------------------------------------------------------------------------
// Particles: sparks, smoke, confetti from a sheet frame.

typedef struct R36EmitterConfig {
    const char *sheet;          // image of one particle (frame 0, or a random frame if randomFrame);
    bool randomFrame;           // NULL: a plain rectangle of width x height (confetti, pixels)
    float width, height;        // without a sheet (default 6 x 6)
    float speedMin, speedMax;   // pixels per second
    float angleMin, angleMax;   // direction in degrees (0 right, 90 down); default 0..360
    float lifespan;             // seconds (default 1)
    float gravityY;
    float scaleStart, scaleEnd; // default 1 -> 1
    float alphaStart, alphaEnd; // default 1 -> 0
    Color tint;                 // default WHITE
    Color tints[8];             // or a random one of these (the first ones that are not BLANK)
    float spinMin, spinMax;     // rotation speed, degrees per second
    float frequency;            // seconds between particles when emitting; 0: only bursts
    int max;                    // particles alive at most (default 200)
} R36EmitterConfig;

typedef struct R36Emitter {
    R36_OBJECT_FIELDS;
    bool emitting;              // with frequency > 0
} R36Emitter;

R36Emitter *R36AddEmitter(float x, float y, R36EmitterConfig config);
void R36Burst(R36Emitter *e, int count);   // at the emitter's x, y

// ---------------------------------------------------------------------------------------------------------------
// Where the time goes (also in `r36 status`), averaged over the last second.

typedef struct R36Stats {
    float fps;
    float updateMs;             // CPU: the game's update, the scene and r36's physics, animations...
    float drawMs;               // drawing (on the console it includes waiting for the screen: see `r36 bench`)
    float screens;              // pixels the world drew, in screens (keep it near 2-3 for 60 fps on the console)
    int objects, drawCalls, flushes;
} R36Stats;

R36Stats R36GetStats(void);

#if defined(__cplusplus)
}
#endif

#endif
