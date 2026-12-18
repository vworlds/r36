// world2d_internal.h - shared between world2d.c (objects, update, drawing) and tilemap.c (Tiled maps).
#ifndef R36_WORLD2D_INTERNAL_H
#define R36_WORLD2D_INTERNAL_H

#include "r36_internal.h"

#include <stdbool.h>
#include <stddef.h>

enum { K_SPRITE = 1, K_TEXT, K_LAYER, K_DRAWING, K_TILELAYER, K_EMITTER, K_GROUP };

typedef struct R36Object {
    R36_OBJECT_FIELDS;
} R36Object;

// Every object is allocated with this header in front of it (the public struct follows).
typedef struct ObjHeader {
    size_t size;        // of the public struct plus its private part
    long seq;           // order added (equal depths keep it)
    bool destroyed;
} ObjHeader;

#define HEADER(o) ((ObjHeader *)((char *)(o) - sizeof(ObjHeader)))

void *World2DNewObject(int kind, size_t size);   // zeroed, with the common defaults, added to the world

// Tilemaps (tilemap.c)
typedef struct Tileset {
    int firstGid, count, columns, tileW, tileH, margin, spacing;
    Texture2D texture;          // premultiplied alpha
    unsigned char *opaque;      // per tile: every pixel opaque (drawn in the solid pass)
    unsigned char *collides;    // per tile: custom property collides = true
    const void **shapes;           // per tile: its collision shapes (Tiled's objectgroup objects), or NULL
} Tileset;

typedef struct TileLayerData {
    char name[64];
    int *gids;                  // width * height, with Tiled's flip bits
    float offsetX, offsetY, opacity;
    bool visible;
} TileLayerData;

typedef struct ObjectLayerData {
    char name[64];
    R36MapObject *objects;
    int count;
} ObjectLayerData;

typedef struct TilemapImpl {
    R36Tilemap pub;
    bool dead;                  // freed by a scene start; the empty shell stays so stale uses can be told
    Tileset *tilesets;
    int tilesetCount;
    TileLayerData *layers;
    int layerCount;
    ObjectLayerData *objectLayers;
    int objectLayerCount;
} TilemapImpl;

// Painted scenery (layers and tile layers) is cached in 256x256 pieces of 4x4 cells (world2d.c).
#define LAYER_TILE 256
#define LAYER_CELL 64
#define CELLS_PER_TILE (LAYER_TILE / LAYER_CELL)

typedef struct LayerTile {
    int slot;                   // where it is in the atlas pages (-1: none)
    unsigned char cell[CELLS_PER_TILE * CELLS_PER_TILE];   // 0 empty, 1 see-through, 2 solid, 3 background colour
    Color bg;                   // the camera's background when painted (cells of kind 3 are that colour)
    bool painted;
    long usedFrame;
} LayerTile;

typedef struct LayerCache {
    LayerTile *tiles;
    int nx, ny;
} LayerCache;

typedef struct TileLayerImpl {
    R36TileLayer pub;
    int *gids;                  // its own copy (R36SetTile changes it)
    bool collideAll;
    LayerCache cache;
} TileLayerImpl;

void World2DTileLayerCreated(TileLayerImpl *layer);
void World2DTileChanged(TileLayerImpl *layer, int col, int row);

#define GID_FLIP_H 0x80000000u
#define GID_FLIP_V 0x40000000u
#define GID_FLIP_D 0x20000000u
#define GID_MASK 0x1fffffffu

const Tileset *TilesetFor(const TilemapImpl *map, int gid, int *local);
bool TileCollides(const TileLayerImpl *layer, int gid);
void TilemapFree(TilemapImpl *map);
void TilemapsClear(void);
void TilemapsReset(void);   // also the list itself


// ------------------------------------------------------------------------------------------------ the 2D layer's state

#define MAX_KEY 64
#define MAX_LAYER_TILES 192   // cached scenery pieces at once: 3 atlas pages of 64 (17 MB each)
#define SLOT (LAYER_TILE + 2)
#define PAGE_SLOTS 8                       // 8x8 slots per page
#define PAGE_SIZE (SLOT * PAGE_SLOTS)      // 2064 pixels, 17 MB
#define MAX_PAGES (MAX_LAYER_TILES / (PAGE_SLOTS * PAGE_SLOTS))

typedef struct Sheet {
    char key[MAX_KEY];
    Texture2D texture;
    int frameW, frameH, columns, frames;
    float scale;
} Sheet;

typedef struct Anim {
    char key[MAX_KEY];
    int sheet;
    int *frames;
    int count;
    float fps;
    int repeat;
} Anim;

typedef struct FontEntry {
    char key[MAX_KEY];
    Font font;
    char fallback[MAX_KEY];
} FontEntry;

typedef struct SpriteImpl {
    R36Sprite pub;
    int sheet;          // -1: none (zones)
    int anim;           // -1: none
    float animTime;
    bool animDone;
} SpriteImpl;

typedef struct TextImpl {
    R36Text pub;
    R36TextStyle style;
    RenderTexture2D rt;
    float w, h, pad;    // size of the text, and the outline margin around it in the texture
    bool dirty;         // the picture (rt) is out of date: drawn by RenderText, before any drawing starts
    bool measureDirty;  // w, h and pad are out of date: MeasureText (CPU only, safe to call anywhere)
    bool cutLogged;     // "the text is cut" was said for this text
} TextImpl;

typedef struct LayerImpl {
    R36Layer pub;
    void (*paint)(R36Layer *self);
    LayerCache cache;
} LayerImpl;

typedef struct Particle {
    float x, y, vx, vy, age, life, angle, spin;
    int frame;
    Color tint;
} Particle;

typedef struct EmitterImpl {
    R36Emitter pub;
    R36EmitterConfig cfg;
    int sheet;
    Particle *ps;
    int count;
    float carry;        // time towards the next particle
    int tintCount;
} EmitterImpl;

struct R36Group {
    int kind_;
    R36Sprite **items;
    int count, cap;
};

typedef struct Collider {
    void *a, *b;
    R36HitFn fn;
    bool overlapOnly;
    bool warned;                // a silent no-op of this collider was logged
} Collider;

typedef struct TweenImpl {
    R36Tween pub;
    float *value;
    float from, to, duration, t, holdLeft;
    R36Ease ease;
    int phase;          // 0 waiting (delay), 1 forward, 2 hold, 3 back
    bool dead;
} TweenImpl;

struct R36Timer {
    float left, interval;
    bool repeat, cancelled, ignorePause;
    void (*fn)(void *data);
    void *data;
};

// All of the 2D layer's state, in one place (World2DReset puts it back to a fresh start).
struct World2D {
    // assets (assets2d.c)
    Sheet *sheets;
    Anim *anims;
    FontEntry *fonts;
    int sheetCount, animCount, fontCount, sheetCap, animCap, fontCap;
    // objects, groups, colliders, scenes (objects2d.c)
    R36Object **objs;
    int objCount, objCap;
    long seqCounter;
    long generation;                // changes when every object is removed (a scene starts)
    R36Group **groups;
    int groupCount, groupCap;
    Collider *colliders;
    int colliderCount, colliderCap;
    bool anyDestroyed;
    const R36Scene *scene, *pendingScene;
    void *sceneData, *pendingData;
    bool scenePending, paused;
    float fixedStep, stepCarry;
    long frameNo;
    // physics (physics2d.c)
    Vector2 gravity;
    Rectangle worldBounds;          // width 0: the canvas
    bool showBodies;
    // tweens and timers (tween2d.c)
    TweenImpl **tweens;
    int tweenCount, tweenCap;
    R36Timer **timers;
    int timerCount, timerCap;
    // camera (camera2d.c)
    R36Camera cam;
    R36Sprite *followTarget;
    float followLerpX, followLerpY, followOffX, followOffY, deadW, deadH;
    bool hasCamBounds;
    Rectangle camBounds;
    float shakeLeft, shakeTime, shakeStrength;
    Vector2 shakeOffset;
    float flashLeft, flashTime;
    Color flashColor;
    float fadeLeft, fadeTime;
    Color fadeColor;
    int fadeDir;                    // 1 fading out (to the colour), -1 fading in, 0 none
    bool fadedOut;
    // cached scenery and drawing (scenery2d.c, render2d.c)
    RenderTexture2D pages[MAX_PAGES];
    bool slotUsed[MAX_PAGES * PAGE_SLOTS * PAGE_SLOTS];
    RenderTexture2D scratch;        // a piece is painted here first, to look at its pixels
    Rectangle paintArea;            // the part of the layer being painted (R36PaintArea)
    bool painting;
    bool sceneryFullLogged;         // "too much scenery" is said once per scene, not every frame
    float viewArea;
    double drawnArea;
    double statScreens;             // stats of the last drawn frame
    int statObjects;
    R36Object **sorted;
    int sortedCap;
    R36BlendMode currentBlend;
};

extern struct World2D W;

#endif
