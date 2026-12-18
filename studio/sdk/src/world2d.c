// world2d.c - the 2D game layer (r36_2d.h): objects, scenes, physics, tweens, timers, camera, particles and the
// renderer. Tiled maps are in tilemap.c.
//
// Drawing, made for the console's Mali GPU (spikes/SPIKES.md S11): it can overlap solid pixels almost for free
// but only about two screens of blended ones per frame. So every frame:
//   1. solid pass: the opaque parts of layers and tile layers, front to back, blending off, writing depth;
//   2. blended pass: everything else back to front, testing depth, so pixels hidden by solid ones are skipped.
// Each object gets a depth value from its place in the drawing order. Layers are cached in 256x256 tiles
// (painted when they come near the screen) and drawn as 64x64 cells, skipping empty ones. All textures are
// premultiplied, so the whole world draws with one blend mode (no extra batch flushes).
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_KEY 64

// Stores a key; a key that does not fit is logged (it would be cut, and then never found by its full name).
static void StoreKey(char *dst, const char *key, const char *what) {
    if (key && strlen(key) >= MAX_KEY) R36Log("2d: %s: key '%.20s...' is longer than %d characters and is cut", what, key, MAX_KEY - 1);
    snprintf(dst, MAX_KEY, "%s", key ? key : "");
}
#define MAX_LAYER_TILES 192   // cached scenery pieces at once: 3 atlas pages of 64 (17 MB each)

// ------------------------------------------------------------------------------------------------ assets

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

static Sheet *sheets;
static int sheetCount;
static Anim *anims;
static int animCount;
static FontEntry *fonts;
static int fontCount;

static int FindSheet(const char *key) {
    for (int i = 0; key && i < sheetCount; i++)
        if (strcmp(sheets[i].key, key) == 0) return i;
    return -1;
}

static int FindAnim(const char *key) {
    for (int i = 0; key && i < animCount; i++)
        if (strcmp(anims[i].key, key) == 0) return i;
    return -1;
}

static int FindFontIndex(const char *key) {
    for (int i = 0; key && i < fontCount; i++)
        if (strcmp(fonts[i].key, key) == 0) return i;
    return -1;
}

static const FontEntry *FindFont(const char *key) {
    int i = FindFontIndex(key);
    return i < 0 ? NULL : &fonts[i];
}

static void *Grow(void *array, int count, int *capacity, size_t item) {
    if (count < *capacity) return array;
    *capacity = *capacity ? *capacity * 2 : 16;
    return realloc(array, (size_t)*capacity * item);
}

static int sheetCap, animCap, fontCap;

// Takes the image (and unloads it).
static void AddSheetTexture(const char *key, Image img, int fw, int fh) {
    if (!img.data) {
        R36Log("2d: sheet '%s': no image", key);
        return;
    }
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    ImageAlphaPremultiply(&img);
    int i = FindSheet(key);
    if (i < 0) {
        sheets = Grow(sheets, sheetCount, &sheetCap, sizeof(Sheet));
        i = sheetCount++;
        memset(&sheets[i], 0, sizeof(Sheet));
        StoreKey(sheets[i].key, key, "sheet");
        sheets[i].scale = 1;
    } else if (sheets[i].texture.id) {
        UnloadTexture(sheets[i].texture);
    }
    Sheet *s = &sheets[i];
    if (IsWindowReady()) {
        s->texture = LoadTextureFromImage(img);
        SetTextureFilter(s->texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    } else {   // no window (tests): only the size, for frames and body sizes
        s->texture = (Texture2D){0, img.width, img.height, 1, img.format};
    }
    s->frameW = fw > 0 ? fw : img.width;
    s->frameH = fh > 0 ? fh : img.height;
    s->columns = img.width / s->frameW;
    if (s->columns < 1) s->columns = 1;
    s->frames = s->columns * (img.height / s->frameH);
    if (s->frames < 1) s->frames = 1;
    UnloadImage(img);
}

void R36LoadSheet(const char *key, const char *path, int frameWidth, int frameHeight) {
    Image img = LoadImage(path);
    if (!img.data) {
        R36Log("2d: cannot load sheet '%s' from %s", key, path);
        return;
    }
    AddSheetTexture(key, img, frameWidth, frameHeight);
}

void R36AddSheet(const char *key, Image image, int frameWidth, int frameHeight) {
    AddSheetTexture(key, ImageCopy(image), frameWidth, frameHeight);
}

bool R36SheetFrameSize(const char *key, float *width, float *height) {
    int i = FindSheet(key);
    if (i < 0) return false;
    if (width) *width = sheets[i].frameW * sheets[i].scale;
    if (height) *height = sheets[i].frameH * sheets[i].scale;
    return true;
}

void R36SetSheetScale(const char *key, float scale) {
    int i = FindSheet(key);
    if (i >= 0 && scale > 0) sheets[i].scale = scale;
    else if (i < 0) R36Log("2d: R36SetSheetScale: no sheet '%s'", key);
}

void R36LoadFont(const char *key, const char *path, int size, const char *extraChars, const char *fallback) {
    if (!IsWindowReady()) return;   // no window (tests): texts are not drawn
    // ASCII, Latin-1 and Latin Extended-A (Spanish and most European letters), arrows, bullets, ellipsis, euro
    int cps[1024], n = 0;
    for (int c = 32; c < 127; c++) cps[n++] = c;
    for (int c = 160; c < 384; c++) cps[n++] = c;
    const int more[] = {0x2190, 0x2191, 0x2192, 0x2193, 0x2022, 0x25CF, 0x2026, 0x20AC, 0x2605, 0x2665, 0x00D7};
    for (size_t i = 0; i < sizeof more / sizeof more[0]; i++) cps[n++] = more[i];
    if (extraChars) {
        int count = 0;
        int *extra = LoadCodepoints(extraChars, &count);
        for (int i = 0; i < count && n < 1024; i++) {
            bool have = false;
            for (int j = 0; j < n && !have; j++) have = cps[j] == extra[i];
            if (!have) cps[n++] = extra[i];
        }
        UnloadCodepoints(extra);
    }
    if (fallback && fallback[0]) SetTraceLogLevel(LOG_ERROR);   // missing glyphs come from the fallback: no warning
    Font f = LoadFontEx(path, size, cps, n);
    SetTraceLogLevel(R36InternalTraceLevel());
    if (f.texture.id == 0 || f.glyphCount == 0) {
        R36Log("2d: cannot load font '%s' from %s", key, path);
        return;
    }
    SetTextureFilter(f.texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    int fi = FindFontIndex(key);
    FontEntry *e;
    if (fi >= 0) {   // loaded already: replaced in place (like R36LoadSheet)
        e = &fonts[fi];
        UnloadFont(e->font);
    } else {
        fonts = Grow(fonts, fontCount, &fontCap, sizeof(FontEntry));
        e = &fonts[fontCount++];
    }
    memset(e, 0, sizeof *e);
    StoreKey(e->key, key, "R36LoadFont");
    StoreKey(e->fallback, fallback, "R36LoadFont");
    e->font = f;
}

static void AddAnim(const char *key, const char *sheet, const int *frames, int count, float fps, int repeat) {
    int si = FindSheet(sheet);
    if (si < 0) {
        R36Log("2d: animation '%s': no sheet '%s' (load it first)", key, sheet ? sheet : "(null)");
        return;
    }
    int i = FindAnim(key);
    if (i < 0) {
        anims = Grow(anims, animCount, &animCap, sizeof(Anim));
        i = animCount++;
        memset(&anims[i], 0, sizeof(Anim));
    } else {
        free(anims[i].frames);
    }
    Anim *a = &anims[i];
    StoreKey(a->key, key, "animation");
    a->sheet = si;
    a->frames = malloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
    a->count = count > 0 ? count : 1;
    for (int k = 0; k < a->count; k++) a->frames[k] = count > 0 ? frames[k] : 0;
    a->fps = fps > 0 ? fps : 10;
    a->repeat = repeat;
}

void R36AddAnim(const char *key, const char *sheet, int first, int last, float fps, int repeat) {
    int step = last >= first ? 1 : -1, count = abs(last - first) + 1;
    int *frames = malloc(sizeof(int) * (size_t)count);
    for (int i = 0; i < count; i++) frames[i] = first + i * step;
    AddAnim(key, sheet, frames, count, fps, repeat);
    free(frames);
}

void R36AddAnimFrames(const char *key, const char *sheet, const int *frames, int count, float fps, int repeat) {
    AddAnim(key, sheet, frames, count, fps, repeat);
}

// ------------------------------------------------------------------------------------------------ objects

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

static R36Object **objs;
static int objCount, objCap;
static long seqCounter;
static R36Group **groups;
static int groupCount, groupCap;
static Collider *colliders;
static int colliderCount, colliderCap;
static TweenImpl **tweens;
static int tweenCount, tweenCap;
static R36Timer **timers;
static int timerCount, timerCap;
static bool anyDestroyed;

static const R36Scene *scene, *pendingScene;
static void *sceneData, *pendingData;
static bool scenePending, paused;
static float fixedStep, stepCarry;

static Vector2 gravity;
static Rectangle worldBounds;   // width 0: the canvas
static bool showBodies;
static long frameNo;
static bool sceneryFullLogged;   // "too much scenery" is said once per scene, not every frame

// stats of the last drawn frame
static double statScreens;
static int statObjects;

void *World2DNewObject(int kind, size_t size) {
    ObjHeader *h = calloc(1, sizeof(ObjHeader) + size);
    h->size = size;
    h->seq = ++seqCounter;
    R36Object *o = (R36Object *)(h + 1);
    o->kind_ = kind;
    o->scaleX = o->scaleY = 1;
    o->alpha = 1;
    o->tint = WHITE;
    o->visible = true;
    o->scrollFactorX = o->scrollFactorY = 1;
    objs = Grow(objs, objCount, &objCap, sizeof(R36Object *));
    objs[objCount++] = o;
    return o;
}

static bool IsGroup(const void *p) { return p && ((const R36Group *)p)->kind_ == K_GROUP; }
static void CacheFree(LayerCache *c);

static void FreeObject(R36Object *o) {
    switch (o->kind_) {
        case K_TEXT: {
            TextImpl *t = (TextImpl *)o;
            if (t->rt.id) UnloadRenderTexture(t->rt);
            break;
        }
        case K_LAYER: CacheFree(&((LayerImpl *)o)->cache); break;
        case K_EMITTER: free(((EmitterImpl *)o)->ps); break;
        case K_TILELAYER:
            CacheFree(&((TileLayerImpl *)o)->cache);
            free(((TileLayerImpl *)o)->gids);
            break;
        default: break;
    }
    free(HEADER(o));
}

static R36Sprite *followTarget;

void R36Destroy(void *object) {
    if (!object) return;
    if (IsGroup(object)) {   // a group: just the list (its sprites stay)
        for (int i = 0; i < groupCount; i++)
            if (groups[i] == object) {
                for (int c = colliderCount - 1; c >= 0; c--)
                    if (colliders[c].a == object || colliders[c].b == object) colliders[c] = colliders[--colliderCount];
                free(groups[i]->items);
                free(groups[i]);
                groups[i] = groups[--groupCount];
                return;
            }
        return;
    }
    R36Object *o = object;
    ObjHeader *h = HEADER(o);
    if (h->destroyed) return;
    h->destroyed = true;
    anyDestroyed = true;
    if (o->kind_ == K_SPRITE) ((R36Sprite *)o)->active = false;
    R36StopTweens(o);
    if (followTarget == object) followTarget = NULL;
}

// Removes destroyed objects (end of the frame).
static void Sweep(void) {
    if (!anyDestroyed) return;
    anyDestroyed = false;
    for (int g = 0; g < groupCount; g++) {
        R36Group *gr = groups[g];
        int n = 0;
        for (int i = 0; i < gr->count; i++)
            if (!HEADER(gr->items[i])->destroyed) gr->items[n++] = gr->items[i];
        gr->count = n;
    }
    for (int c = colliderCount - 1; c >= 0; c--) {
        void *a = colliders[c].a, *b = colliders[c].b;
        bool dead = (!IsGroup(a) && HEADER(a)->destroyed) || (!IsGroup(b) && HEADER(b)->destroyed);
        if (dead) colliders[c] = colliders[--colliderCount];
    }
    int n = 0;
    for (int i = 0; i < objCount; i++) {
        if (HEADER(objs[i])->destroyed) FreeObject(objs[i]);
        else objs[n++] = objs[i];
    }
    objCount = n;
}

static long generation;   // changes when every object is removed (a scene starts)
long R36InternalWorldGeneration(void) { return generation; }

static void ClearWorld(void) {
    generation++;
    for (int i = 0; i < objCount; i++) FreeObject(objs[i]);
    objCount = 0;
    for (int i = 0; i < groupCount; i++) {
        free(groups[i]->items);
        free(groups[i]);
    }
    groupCount = 0;
    colliderCount = 0;
    for (int i = 0; i < tweenCount; i++) free(tweens[i]);
    tweenCount = 0;
    for (int i = 0; i < timerCount; i++) free(timers[i]);
    timerCount = 0;
    anyDestroyed = false;
    sceneryFullLogged = false;
    TilemapsClear();
}

// ------------------------------------------------------------------------------------------------ scenes

void R36StartScene(const R36Scene *s, void *data) {
    pendingScene = s;
    pendingData = data;
    scenePending = true;
}

void R36RestartScene(void) { R36StartScene(scene, sceneData); }
const R36Scene *R36CurrentScene(void) { return scene; }
void *R36SceneData(void) { return sceneData; }
void R36Pause(bool p) { paused = p; }
bool R36Paused(void) { return paused; }
void R36SetFixedStep(float seconds) { fixedStep = seconds > 0 ? seconds : 0; }

// ------------------------------------------------------------------------------------------------ camera

static R36Camera cam = {0, 0, 1, {0, 0, 0, 255}, true};
static float followLerpX = 1, followLerpY = 1, followOffX, followOffY, deadW, deadH;
static bool hasCamBounds;
static Rectangle camBounds;
static float shakeLeft, shakeTime, shakeStrength;
static Vector2 shakeOffset;
static float flashLeft, flashTime;
static Color flashColor;
static float fadeLeft, fadeTime;
static Color fadeColor;
static int fadeDir;    // 1 fading out (to the colour), -1 fading in, 0 none
static bool fadedOut;

static void ResetCamera(void) {
    cam = (R36Camera){0, 0, 1, {0, 0, 0, 255}, true};
    followTarget = NULL;
    followLerpX = followLerpY = 1;
    followOffX = followOffY = deadW = deadH = 0;
    hasCamBounds = false;
    shakeLeft = flashLeft = fadeLeft = 0;
    fadeDir = 0;
    fadedOut = false;
}

R36Camera *R36MainCamera(void) { return &cam; }

void R36CameraFollowEx(R36Sprite *target, float lerpX, float lerpY, float offsetX, float offsetY) {
    followTarget = target;
    followLerpX = lerpX <= 0 ? 1 : fminf(lerpX, 1);
    followLerpY = lerpY <= 0 ? 1 : fminf(lerpY, 1);
    followOffX = offsetX;
    followOffY = offsetY;
}

void R36CameraFollow(R36Sprite *target, float lerp) { R36CameraFollowEx(target, lerp, lerp, 0, 0); }
void R36CameraDeadzone(float width, float height) { deadW = width; deadH = height; }

void R36CameraBounds(float x, float y, float width, float height) {
    hasCamBounds = width > 0 && height > 0;
    camBounds = (Rectangle){x, y, width, height};
}

void R36CameraShake(float seconds, float strength) {
    shakeLeft = shakeTime = seconds;
    shakeStrength = strength;
}

void R36CameraFlash(float seconds, Color color) {
    flashLeft = flashTime = seconds;
    flashColor = color;
}

void R36CameraFade(float seconds, Color color) {
    fadeLeft = fadeTime = fmaxf(seconds, 0.001f);
    fadeColor = color;
    fadeDir = 1;
}

void R36CameraFadeIn(float seconds, Color color) {
    fadeLeft = fadeTime = fmaxf(seconds, 0.001f);
    fadeColor = color;
    fadeDir = -1;
    fadedOut = false;
}

static float ViewW(void) { return (float)R36CanvasWidth(); }
static float ViewH(void) { return (float)R36CanvasHeight(); }

// screen = world * zoom + offset, for an object with these scroll factors
static Vector2 ViewOffset(float sfX, float sfY) {
    float w = ViewW(), h = ViewH(), z = cam.zoom > 0 ? cam.zoom : 1;
    Vector2 o = {(-cam.x * sfX - w / 2) * z + w / 2 + shakeOffset.x, (-cam.y * sfY - h / 2) * z + h / 2 + shakeOffset.y};
    if (cam.roundPixels) {
        o.x = roundf(o.x);
        o.y = roundf(o.y);
    }
    return o;
}

Vector2 R36WorldToScreen(Vector2 p) {
    Vector2 o = ViewOffset(1, 1);
    float z = cam.zoom > 0 ? cam.zoom : 1;
    return (Vector2){p.x * z + o.x, p.y * z + o.y};
}

Vector2 R36ScreenToWorld(Vector2 p) {
    Vector2 o = ViewOffset(1, 1);
    float z = cam.zoom > 0 ? cam.zoom : 1;
    return (Vector2){(p.x - o.x) / z, (p.y - o.y) / z};
}

static void StepCamera(float dt) {
    float w = ViewW(), h = ViewH(), z = cam.zoom > 0 ? cam.zoom : 1;
    if (followTarget && followTarget->active) {
        // Phaser: scroll = target - offset - half the view
        float tx = followTarget->x - followOffX - w / 2, ty = followTarget->y - followOffY - h / 2;
        if (deadW > 0 || deadH > 0) {   // only move when the target leaves the box around the centre
            float dx = tx - cam.x, dy = ty - cam.y;
            float hx = deadW / 2 / z, hy = deadH / 2 / z;
            tx = cam.x + (dx > hx ? dx - hx : dx < -hx ? dx + hx : 0);
            ty = cam.y + (dy > hy ? dy - hy : dy < -hy ? dy + hy : 0);
        }
        float kx = 1 - powf(1 - followLerpX, dt * 60), ky = 1 - powf(1 - followLerpY, dt * 60);
        if (followLerpX >= 1) kx = 1;
        if (followLerpY >= 1) ky = 1;
        cam.x += (tx - cam.x) * kx;
        cam.y += (ty - cam.y) * ky;
    }
    if (hasCamBounds) {   // the visible part (view / zoom, centred) stays inside the bounds
        float vw = w / z, vh = h / z, mx = (w - vw) / 2, my = (h - vh) / 2;
        float minX = camBounds.x - mx, maxX = camBounds.x + camBounds.width - vw - mx;
        float minY = camBounds.y - my, maxY = camBounds.y + camBounds.height - vh - my;
        cam.x = maxX < minX ? (minX + maxX) / 2 : fminf(fmaxf(cam.x, minX), maxX);
        cam.y = maxY < minY ? (minY + maxY) / 2 : fminf(fmaxf(cam.y, minY), maxY);
    }
    shakeOffset = (Vector2){0, 0};
    if (shakeLeft > 0) {
        shakeLeft -= dt;
        float k = shakeStrength * fmaxf(shakeLeft, 0) / fmaxf(shakeTime, 0.001f);
        shakeOffset = (Vector2){((float)GetRandomValue(-1000, 1000) / 1000) * k, ((float)GetRandomValue(-1000, 1000) / 1000) * k};
    }
    if (flashLeft > 0) flashLeft -= dt;
    if (fadeDir != 0) {
        fadeLeft -= dt;
        if (fadeLeft <= 0) {
            fadedOut = fadeDir > 0;
            fadeDir = 0;
        }
    }
}

// ------------------------------------------------------------------------------------------------ sprites

static float FrameW(const SpriteImpl *s) { return s->sheet >= 0 ? sheets[s->sheet].frameW * sheets[s->sheet].scale : s->pub.body.width; }
static float FrameH(const SpriteImpl *s) { return s->sheet >= 0 ? sheets[s->sheet].frameH * sheets[s->sheet].scale : s->pub.body.height; }

R36Sprite *R36AddSprite(float x, float y, const char *sheet) {
    SpriteImpl *s = World2DNewObject(K_SPRITE, sizeof(SpriteImpl));
    s->pub.x = x;
    s->pub.y = y;
    s->pub.originX = s->pub.originY = 0.5f;
    s->pub.active = true;
    s->anim = -1;
    s->sheet = FindSheet(sheet);
    if (s->sheet < 0 && sheet) R36Log("2d: R36AddSprite: no sheet '%s' (load it first)", sheet);
    s->pub.body.allowGravity = true;
    return &s->pub;
}

void R36SetSheet(R36Sprite *sp, const char *sheet) {
    SpriteImpl *s = (SpriteImpl *)sp;
    int i = FindSheet(sheet);
    if (i < 0) R36Log("2d: R36SetSheet: no sheet '%s'", sheet ? sheet : "(null)");
    else s->sheet = i;
}

void R36Play(R36Sprite *sp, const char *key) {
    SpriteImpl *s = (SpriteImpl *)sp;
    int a = FindAnim(key);
    if (a < 0) {
        R36Log("2d: R36Play: no animation '%s'", key ? key : "(null)");
        return;
    }
    if (a == s->anim && !s->animDone) return;
    s->anim = a;
    s->animTime = 0;
    s->animDone = false;
    s->sheet = anims[a].sheet;
    sp->anim = anims[a].key;
    sp->frame = anims[a].frames[0];
}

void R36StopAnim(R36Sprite *sp) {
    SpriteImpl *s = (SpriteImpl *)sp;
    s->anim = -1;
    sp->anim = NULL;
}

bool R36AnimDone(const R36Sprite *sp) { return ((const SpriteImpl *)sp)->animDone; }

float R36Width(const R36Sprite *sp) { return FrameW((const SpriteImpl *)sp) * fabsf(sp->scaleX); }
float R36Height(const R36Sprite *sp) { return FrameH((const SpriteImpl *)sp) * fabsf(sp->scaleY); }

void R36SetDisplaySize(R36Sprite *sp, float width, float height) {
    const SpriteImpl *s = (const SpriteImpl *)sp;
    float fw = FrameW(s), fh = FrameH(s);
    if (fw > 0) sp->scaleX = width / fw;
    if (fh > 0) sp->scaleY = height / fh;
}

static void UpdateAnim(SpriteImpl *s, float dt) {
    if (s->anim < 0 || s->animDone) return;
    const Anim *a = &anims[s->anim];
    s->animTime += dt;
    int step = (int)(s->animTime * a->fps);
    int total = a->repeat < 0 ? -1 : a->count * (a->repeat + 1);
    if (total >= 0 && step >= total) {
        s->pub.frame = a->frames[a->count - 1];
        s->animDone = true;
        return;
    }
    s->pub.frame = a->frames[step % a->count];
}

R36Group *R36AddGroup(void) {
    R36Group *g = calloc(1, sizeof *g);
    g->kind_ = K_GROUP;
    groups = Grow(groups, groupCount, &groupCap, sizeof(R36Group *));
    groups[groupCount++] = g;
    return g;
}

void R36GroupAdd(R36Group *g, R36Sprite *s) {
    if (!g || !s) return;
    for (int i = 0; i < g->count; i++)
        if (g->items[i] == s) return;
    g->items = Grow(g->items, g->count, &g->cap, sizeof(R36Sprite *));
    g->items[g->count++] = s;
}

int R36GroupCount(const R36Group *g) { return g ? g->count : 0; }
R36Sprite *R36GroupGet(const R36Group *g, int i) { return g && i >= 0 && i < g->count ? g->items[i] : NULL; }

// ------------------------------------------------------------------------------------------------ physics

void R36EnableBody(R36Sprite *sp) {
    SpriteImpl *s = (SpriteImpl *)sp;
    sp->body.enabled = true;
    if (sp->body.width <= 0) sp->body.width = FrameW(s) * fabsf(sp->scaleX);
    if (sp->body.height <= 0) sp->body.height = FrameH(s) * fabsf(sp->scaleY);
}

void R36SetBodySize(R36Sprite *sp, float width, float height, float offsetX, float offsetY) {
    sp->body.width = width;
    sp->body.height = height;
    sp->body.offsetX = offsetX;
    sp->body.offsetY = offsetY;
}

void R36SetGravity(float x, float y) { gravity = (Vector2){x, y}; }
void R36SetWorldBounds(float x, float y, float width, float height) { worldBounds = (Rectangle){x, y, width, height}; }
void R36ShowBodies(bool show) { showBodies = show; }

R36Sprite *R36AddZone(float x, float y, float width, float height) {
    R36Sprite *z = R36AddSprite(x, y, NULL);
    z->originX = z->originY = 0;
    z->visible = false;
    z->body.width = width;
    z->body.height = height;
    z->body.enabled = true;
    z->body.immovable = true;
    z->body.allowGravity = false;
    return z;
}

// The collision box in the world: the displayed frame's top-left plus the body offset.
static Rectangle BodyBox(const R36Sprite *sp) {
    const SpriteImpl *s = (const SpriteImpl *)sp;
    float w = FrameW(s) * fabsf(sp->scaleX), h = FrameH(s) * fabsf(sp->scaleY);
    if (s->sheet < 0) w = sp->body.width, h = sp->body.height;
    return (Rectangle){sp->x - sp->originX * w + sp->body.offsetX, sp->y - sp->originY * h + sp->body.offsetY,
                       sp->body.width, sp->body.height};
}

static Rectangle DisplayBox(const R36Sprite *sp) {
    if (sp->body.enabled) return BodyBox(sp);
    float w = R36Width(sp), h = R36Height(sp);
    return (Rectangle){sp->x - sp->originX * w, sp->y - sp->originY * h, w, h};
}

bool R36Overlaps(const R36Sprite *a, const R36Sprite *b) {
    if (!a || !b || !a->active || !b->active) return false;
    return CheckCollisionRecs(DisplayBox(a), DisplayBox(b));
}

void R36AddCollider(void *a, void *b, R36HitFn onHit) {
    if (!a || !b) return;
    colliders = Grow(colliders, colliderCount, &colliderCap, sizeof(Collider));
    colliders[colliderCount++] = (Collider){a, b, onHit, false, false};
}

void R36AddOverlap(void *a, void *b, R36HitFn onHit) {
    if (!a || !b) return;
    colliders = Grow(colliders, colliderCount, &colliderCap, sizeof(Collider));
    colliders[colliderCount++] = (Collider){a, b, onHit, true, false};
}

static bool SideHas(void *side, R36Sprite *s) {
    if (side == s) return true;
    if (!IsGroup(side)) return false;
    R36Group *g = side;
    for (int i = 0; i < g->count; i++)
        if (g->items[i] == s) return true;
    return false;
}

static bool IsTileLayer(void *p) { return p && !IsGroup(p) && ((R36Object *)p)->kind_ == K_TILELAYER; }

// Pushes the sprite out of solid tiles along one axis after it moved `delta` along it.
static void CollideTilesAxis(R36Sprite *sp, TileLayerImpl *tl, bool xAxis, float delta, R36HitFn fn) {
    if (delta == 0) return;
    const R36Tilemap *m = tl->pub.map;
    float tw = (float)m->tileWidth, th = (float)m->tileHeight, lx = tl->pub.x, ly = tl->pub.y;
    Rectangle b = BodyBox(sp);
    int c0 = (int)floorf((b.x - lx) / tw), c1 = (int)floorf((b.x + b.width - 0.001f - lx) / tw);
    int r0 = (int)floorf((b.y - ly) / th), r1 = (int)floorf((b.y + b.height - 0.001f - ly) / th);
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 >= m->width) c1 = m->width - 1;
    if (r1 >= m->height) r1 = m->height - 1;
    float push = 0;
    bool hit = false;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            int gid = tl->gids[r * m->width + c];
            if (!TileCollides(tl, gid)) continue;
            float tx = lx + c * tw, ty = ly + r * th, p;
            if (xAxis) p = delta > 0 ? (b.x + b.width) - tx : -((tx + tw) - b.x);
            else p = delta > 0 ? (b.y + b.height) - ty : -((ty + th) - b.y);
            if (!hit || fabsf(p) > fabsf(push)) push = p;
            hit = true;
        }
    if (!hit) return;
    R36Body *body = &sp->body;
    if (xAxis) {
        sp->x -= push;
        if (delta > 0) body->blocked.right = true;
        else body->blocked.left = true;
        body->vx = -body->vx * body->bounce;
    } else {
        sp->y -= push;
        if (delta > 0) body->blocked.down = true;
        else body->blocked.up = true;
        body->vy = -body->vy * body->bounce;
    }
    if (fn) fn(sp, NULL);
}

static void CollideTiles(R36Sprite *sp, bool xAxis, float delta) {
    for (int c = 0; c < colliderCount; c++) {
        Collider *k = &colliders[c];
        if (k->overlapOnly) continue;
        if (IsTileLayer(k->b) && SideHas(k->a, sp)) CollideTilesAxis(sp, (TileLayerImpl *)k->b, xAxis, delta, k->fn);
        else if (IsTileLayer(k->a) && SideHas(k->b, sp)) CollideTilesAxis(sp, (TileLayerImpl *)k->a, xAxis, delta, k->fn);
    }
}

static void KeepInBounds(R36Sprite *sp) {
    Rectangle wb = worldBounds.width > 0 ? worldBounds : (Rectangle){0, 0, ViewW(), ViewH()};
    Rectangle b = BodyBox(sp);
    R36Body *body = &sp->body;
    if (b.x < wb.x) { sp->x += wb.x - b.x; body->blocked.left = true; body->vx = -body->vx * body->bounce; }
    if (b.x + b.width > wb.x + wb.width) { sp->x -= b.x + b.width - wb.x - wb.width; body->blocked.right = true; body->vx = -body->vx * body->bounce; }
    if (b.y < wb.y) { sp->y += wb.y - b.y; body->blocked.up = true; body->vy = -body->vy * body->bounce; }
    if (b.y + b.height > wb.y + wb.height) { sp->y -= b.y + b.height - wb.y - wb.height; body->blocked.down = true; body->vy = -body->vy * body->bounce; }
}

static float Approach(float v, float target, float amount) {
    if (v < target) return fminf(v + amount, target);
    return fmaxf(v - amount, target);
}

// Separates two overlapping bodies along the axis where they overlap least.
static void Separate(R36Sprite *a, R36Sprite *b) {
    Rectangle ra = BodyBox(a), rb = BodyBox(b);
    float ox = fminf(ra.x + ra.width, rb.x + rb.width) - fmaxf(ra.x, rb.x);
    float oy = fminf(ra.y + ra.height, rb.y + rb.height) - fmaxf(ra.y, rb.y);
    if (ox <= 0 || oy <= 0) return;
    bool ia = a->body.immovable, ib = b->body.immovable;
    if (ia && ib) return;
    float shareA = ia ? 0 : ib ? 1 : 0.5f, shareB = 1 - shareA;
    if (ox < oy) {
        float dir = ra.x + ra.width / 2 < rb.x + rb.width / 2 ? -1 : 1;   // a is left of b: a goes left
        a->x += dir * ox * shareA;
        b->x -= dir * ox * shareB;
        if (dir < 0) { a->body.touching.right = true; b->body.touching.left = true; }
        else { a->body.touching.left = true; b->body.touching.right = true; }
        if (!ia) a->body.vx = ib ? b->body.vx - a->body.vx * a->body.bounce : (a->body.vx + b->body.vx) / 2;
        if (!ib) b->body.vx = ia ? a->body.vx - b->body.vx * b->body.bounce : a->body.vx;
    } else {
        float dir = ra.y + ra.height / 2 < rb.y + rb.height / 2 ? -1 : 1;   // a above b: a goes up
        a->y += dir * oy * shareA;
        b->y -= dir * oy * shareB;
        if (dir < 0) { a->body.touching.down = true; b->body.touching.up = true; }
        else { a->body.touching.up = true; b->body.touching.down = true; }
        if (!ia) a->body.vy = ib ? b->body.vy - a->body.vy * a->body.bounce : (a->body.vy + b->body.vy) / 2;
        if (!ib) b->body.vy = ia ? a->body.vy - b->body.vy * b->body.bounce : a->body.vy;
    }
}

// The sprites of a collider's side: a group's, or the sprite itself. Read one at a time: a hit callback may add
// sprites to the group, which moves its list.
static int MemberCount(void *side) {
    if (IsGroup(side)) return ((R36Group *)side)->count;
    return side && ((R36Object *)side)->kind_ == K_SPRITE ? 1 : 0;
}

static R36Sprite *MemberAt(void *side, int i) {
    if (!IsGroup(side)) return side;
    const R36Group *g = side;
    return i < g->count ? g->items[i] : NULL;
}

static bool Live(const R36Sprite *s) { return s->active && !HEADER(s)->destroyed; }

// Whether the sprite's box touches any non-empty tile of the layer (an overlap with a tile layer).
static bool OverlapsAnyTile(const R36Sprite *sp, const TileLayerImpl *tl) {
    const R36Tilemap *m = tl->pub.map;
    float tw = (float)m->tileWidth, th = (float)m->tileHeight;
    Rectangle b = DisplayBox(sp);
    int c0 = (int)floorf((b.x - tl->pub.x) / tw), c1 = (int)floorf((b.x + b.width - 0.001f - tl->pub.x) / tw);
    int r0 = (int)floorf((b.y - tl->pub.y) / th), r1 = (int)floorf((b.y + b.height - 0.001f - tl->pub.y) / th);
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 >= m->width) c1 = m->width - 1;
    if (r1 >= m->height) r1 = m->height - 1;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++)
            if (tl->gids[r * m->width + c] & GID_MASK) return true;
    return false;
}

// A collider or overlap with a tile layer on a side: overlaps report once per step for each sprite touching a
// non-empty tile (onHit(sprite, NULL)); colliders run in CollideTiles, here only their silent no-ops are logged.
static void StepTileCollider(int c) {
    Collider k = colliders[c];
    void *layerSide = IsTileLayer(k.a) ? k.a : k.b, *other = layerSide == k.a ? k.b : k.a;
    if (IsTileLayer(other)) {
        if (!colliders[c].warned) R36Log("2d: a collider between two tile layers does nothing: put a sprite on one side");
        colliders[c].warned = true;
        return;
    }
    const TileLayerImpl *tl = layerSide;
    int n = MemberCount(other);
    for (int i = 0; i < n; i++) {
        R36Sprite *sp = MemberAt(other, i);   // read again each time: onHit may change the group
        if (!sp || !Live(sp)) continue;
        if (k.overlapOnly) {
            if (!k.fn || !OverlapsAnyTile(sp, tl)) continue;
            k.fn(sp, NULL);
            if (c >= colliderCount || colliders[c].a != k.a || colliders[c].b != k.b || colliders[c].fn != k.fn) return;
        } else if (!sp->body.enabled && !colliders[c].warned) {
            R36Log("2d: a collider with a tile layer needs a body on the sprite (R36EnableBody): it does nothing without");
            colliders[c].warned = true;
        }
    }
}

static void StepPhysics(float h) {
    bool any = false;
    for (int i = 0; i < objCount && !any; i++)
        any = objs[i]->kind_ == K_SPRITE && ((R36Sprite *)objs[i])->body.enabled;
    if (!any && colliderCount == 0) return;   // games that only draw pay nothing
    for (int i = 0; i < objCount; i++) {
        if (objs[i]->kind_ != K_SPRITE) continue;
        R36Sprite *s = (R36Sprite *)objs[i];
        R36Body *b = &s->body;
        if (!b->enabled || !Live(s) || (paused && !s->ignorePause)) continue;
        memset(&b->blocked, 0, sizeof b->blocked);
        memset(&b->touching, 0, sizeof b->touching);
        if (b->immovable && b->vx == 0 && b->vy == 0 && b->ax == 0 && b->ay == 0) continue;
        float gx = b->allowGravity && !b->immovable ? gravity.x : 0, gy = b->allowGravity && !b->immovable ? gravity.y : 0;
        b->vx += (b->ax + gx) * h;
        b->vy += (b->ay + gy) * h;
        if (b->ax == 0 && b->dragX > 0) b->vx = Approach(b->vx, 0, b->dragX * h);
        if (b->ay == 0 && b->dragY > 0) b->vy = Approach(b->vy, 0, b->dragY * h);
        if (b->maxVx > 0) b->vx = fminf(fmaxf(b->vx, -b->maxVx), b->maxVx);
        if (b->maxVy > 0) b->vy = fminf(fmaxf(b->vy, -b->maxVy), b->maxVy);
        float dx = b->vx * h, dy = b->vy * h;
        s->x += dx;
        CollideTiles(s, true, dx);
        s->y += dy;
        CollideTiles(s, false, dy);
        if (b->collideWorldBounds) KeepInBounds(s);
    }
    for (int c = 0; c < colliderCount; c++) {
        Collider k = colliders[c];
        if (IsTileLayer(k.a) || IsTileLayer(k.b)) {
            StepTileCollider(c);
            continue;
        }
        // The callbacks may change what is being looped over: sprites added to a group start colliding next step
        // (the counts are taken now, the lists read again each time), and when the collider itself is gone
        // (R36Destroy of its group, which frees the group) the loop stops.
        int na = MemberCount(k.a), nb = MemberCount(k.b);
        bool gone = false;
        for (int i = 0; i < na && !gone; i++)
            for (int j = 0; j < nb && !gone; j++) {
                R36Sprite *a = MemberAt(k.a, i), *b = MemberAt(k.b, j);
                if (!a || !b || a == b || !Live(a) || !Live(b)) continue;
                bool hit = false;
                if (k.overlapOnly) {
                    hit = CheckCollisionRecs(DisplayBox(a), DisplayBox(b));
                } else if (a->body.enabled && b->body.enabled && CheckCollisionRecs(BodyBox(a), BodyBox(b))) {
                    Separate(a, b);
                    hit = true;
                }
                if (!hit || !k.fn) continue;
                k.fn(a, b);
                gone = c >= colliderCount || colliders[c].a != k.a || colliders[c].b != k.b || colliders[c].fn != k.fn;
            }
        if (gone) c--;   // another collider took this place in the list
    }
    for (int i = 0; i < objCount; i++)
        if (objs[i]->kind_ == K_SPRITE) {
            R36Body *b = &((R36Sprite *)objs[i])->body;
            b->onFloor = b->blocked.down || b->touching.down;
        }
}

// ------------------------------------------------------------------------------------------------ tweens, timers

static float Ease(R36Ease e, float p) {
    const float c1 = 1.70158f, c3 = c1 + 1;
    switch (e) {
        case R36_EASE_SINE_IN: return 1 - cosf(p * PI / 2);
        case R36_EASE_SINE_OUT: return sinf(p * PI / 2);
        case R36_EASE_SINE_IN_OUT: return -(cosf(PI * p) - 1) / 2;
        case R36_EASE_QUAD_IN: return p * p;
        case R36_EASE_QUAD_OUT: return 1 - (1 - p) * (1 - p);
        case R36_EASE_QUAD_IN_OUT: return p < 0.5f ? 2 * p * p : 1 - powf(-2 * p + 2, 2) / 2;
        case R36_EASE_CUBIC_OUT: return 1 - powf(1 - p, 3);
        case R36_EASE_BACK_OUT: return 1 + c3 * powf(p - 1, 3) + c1 * powf(p - 1, 2);
        case R36_EASE_BOUNCE_OUT: {
            const float n = 7.5625f, d = 2.75f;
            if (p < 1 / d) return n * p * p;
            if (p < 2 / d) { p -= 1.5f / d; return n * p * p + 0.75f; }
            if (p < 2.5f / d) { p -= 2.25f / d; return n * p * p + 0.9375f; }
            p -= 2.625f / d;
            return n * p * p + 0.984375f;
        }
        case R36_EASE_ELASTIC_OUT:
            if (p <= 0 || p >= 1) return p;
            return powf(2, -10 * p) * sinf((p * 10 - 0.75f) * (2 * PI / 3)) + 1;
        default: return p;
    }
}

R36Tween *R36TweenTo(float *value, float to, float seconds, R36Ease ease) {
    if (!value) return NULL;
    for (int i = 0; i < objCount; i++) {   // a field of an object already destroyed: it would be freed under the tween
        const char *lo = (const char *)objs[i], *v = (const char *)value;
        if (HEADER(objs[i])->destroyed && v >= lo && v < lo + HEADER(objs[i])->size) {
            R36Log("2d: R36TweenTo: the object was destroyed; no tween made");
            return NULL;
        }
    }
    TweenImpl *t = calloc(1, sizeof *t);
    t->value = value;
    t->to = to;
    t->duration = fmaxf(seconds, 0.0001f);
    t->ease = ease;
    tweens = Grow(tweens, tweenCount, &tweenCap, sizeof(TweenImpl *));
    tweens[tweenCount++] = t;
    return &t->pub;
}

void R36StopTweens(const void *object) {
    if (!object) return;
    const char *lo = object, *hi = lo + sizeof(float);
    for (int i = 0; i < objCount; i++)   // a known object: every field of it
        if (objs[i] == object) {
            hi = lo + HEADER(objs[i])->size;
            break;
        }
    for (int i = 0; i < tweenCount; i++) {
        const char *v = (const char *)tweens[i]->value;
        if (v >= lo && v < hi) tweens[i]->dead = true;
    }
}

static void StepTweens(float h) {
    for (int i = 0; i < tweenCount; i++) {
        TweenImpl *t = tweens[i];
        if (t->dead || (paused && !t->pub.ignorePause)) continue;
        float left = h;
        if (t->phase == 0) {
            t->pub.delay -= left;
            if (t->pub.delay > 0) continue;
            left = -t->pub.delay;
            t->from = *t->value;
            t->phase = 1;
            t->t = 0;
        }
        if (t->phase == 1 || t->phase == 3) {
            t->t += left;
            float p = fminf(t->t / t->duration, 1);
            float e = Ease(t->ease, p);
            *t->value = t->phase == 1 ? t->from + (t->to - t->from) * e : t->to + (t->from - t->to) * e;
            if (p < 1) continue;
            if (t->phase == 1) {
                t->phase = 2;
                t->holdLeft = t->pub.hold;
                continue;
            }
        }
        if (t->phase == 2) {
            t->holdLeft -= left;
            if (t->holdLeft > 0) continue;
            if (t->pub.yoyo) {
                t->phase = 3;
                t->t = 0;
                continue;
            }
        }
        // one round done (forward, hold, maybe back)
        if (t->pub.repeat != 0) {
            if (t->pub.repeat > 0) t->pub.repeat--;
            *t->value = t->from;
            t->phase = 1;
            t->t = 0;
            continue;
        }
        t->dead = true;
        if (t->pub.onComplete) t->pub.onComplete(t->pub.data);
    }
    int n = 0;
    for (int i = 0; i < tweenCount; i++) {
        if (tweens[i]->dead) free(tweens[i]);
        else tweens[n++] = tweens[i];
    }
    tweenCount = n;
}

static R36Timer *AddTimer(float seconds, bool repeat, void (*fn)(void *), void *data) {
    R36Timer *t = calloc(1, sizeof *t);
    t->left = t->interval = fmaxf(seconds, 0);
    t->repeat = repeat;
    t->fn = fn;
    t->data = data;
    timers = Grow(timers, timerCount, &timerCap, sizeof(R36Timer *));
    timers[timerCount++] = t;
    return t;
}

R36Timer *R36After(float seconds, void (*fn)(void *), void *data) { return AddTimer(seconds, false, fn, data); }
R36Timer *R36Every(float seconds, void (*fn)(void *), void *data) { return AddTimer(fmaxf(seconds, 0.001f), true, fn, data); }
void R36CancelTimer(R36Timer *t) { if (t) t->cancelled = true; }
void R36TimerIgnorePause(R36Timer *t, bool ignore) { if (t) t->ignorePause = ignore; }

static void StepTimers(float h) {
    int count = timerCount;   // timers added by callbacks start next step
    for (int i = 0; i < count; i++) {
        R36Timer *t = timers[i];
        if (t->cancelled || (paused && !t->ignorePause)) continue;
        t->left -= h;
        while (t->left <= 0 && !t->cancelled) {
            if (t->fn) t->fn(t->data);
            if (!t->repeat) {
                t->cancelled = true;
                break;
            }
            t->left += t->interval;
        }
    }
    int n = 0;
    for (int i = 0; i < timerCount; i++) {
        if (timers[i]->cancelled) free(timers[i]);
        else timers[n++] = timers[i];
    }
    timerCount = n;
}

// ------------------------------------------------------------------------------------------------ text

// The font that has this character (the style's font, its fallback chain, or the style's font's '?').
static const Font *FontFor(const FontEntry *e, int cp, Font *def) {
    for (int depth = 0; e && depth < 4; depth++) {
        int gi = GetGlyphIndex(e->font, cp);
        if (e->font.glyphs[gi].value == cp) return &e->font;
        e = e->fallback[0] ? FindFont(e->fallback) : NULL;
    }
    return def;
}

typedef struct TextLine {
    const char *start;
    int bytes;
    float width;
} TextLine;

static int SplitLines(TextImpl *t, const FontEntry *fe, Font *base, float size, TextLine *lines, int max) {
    int n = 0;
    const char *p = t->pub.text;
    while (n < max) {
        TextLine *l = &lines[n++];
        l->start = p;
        l->width = 0;
        while (*p && *p != '\n') {
            int len = 0, cp = GetCodepointNext(p, &len);
            const Font *f = FontFor(fe, cp, base);
            int gi = GetGlyphIndex(*f, cp);
            float scale = size / (float)f->baseSize;
            float adv = f->glyphs[gi].advanceX ? (float)f->glyphs[gi].advanceX : f->recs[gi].width;
            l->width += adv * scale;
            p += len;
        }
        l->bytes = (int)(p - l->start);
        if (*p != '\n') break;
        p++;
        if (n == max && *p && !t->cutLogged) {
            t->cutLogged = true;
            R36Log("2d: text has more than %d lines: the rest is not shown", max);
        }
    }
    return n;
}

static void PremultipliedPaint(void) {
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

typedef struct TextLayout {
    const FontEntry *fe;
    Font base;
    float size;
    TextLine lines[32];
    int n;
} TextLayout;

// Lines and size of a text (no GPU work: safe while drawing). Sets t->w, t->h, t->pad.
static void LayoutText(TextImpl *t, TextLayout *L) {
    const R36TextStyle *st = &t->style;
    L->fe = FindFont(st->font);
    L->base = L->fe ? L->fe->font : GetFontDefault();
    L->size = L->fe ? st->size : (float)R36TextSize((int)st->size);   // the pixel font: sharp sizes
    L->n = SplitLines(t, L->fe, &L->base, L->size, L->lines, 32);
    float w = 0;
    for (int i = 0; i < L->n; i++) w = fmaxf(w, L->lines[i].width);
    t->w = w;
    t->h = L->size + (L->n - 1) * st->lineSpacing;
    t->pad = ceilf(st->outlineWidth) + 1;
    t->measureDirty = false;
}

// R36TextWidth/Height: measuring only, never renders (rendering switches render targets, which ends the canvas).
static void MeasureTextObject(TextImpl *t) {
    if (!t->measureDirty || !IsWindowReady()) return;   // no window (tests): no fonts, texts have no size
    TextLayout L;
    LayoutText(t, &L);
}

static void RenderText(TextImpl *t) {
    t->dirty = false;
    if (!IsWindowReady()) return;
    const R36TextStyle *st = &t->style;
    TextLayout L;
    LayoutText(t, &L);
    const FontEntry *fe = L.fe;
    Font base = L.base;
    float size = L.size, gap = st->lineSpacing, o = st->outlineWidth, w = t->w;
    TextLine *lines = L.lines;
    int n = L.n;
    int rw = (int)ceilf(w + 2 * t->pad), rh = (int)ceilf(t->h + 2 * t->pad);
    if (rw < 1 || rh < 1 || !t->pub.text[0]) {
        if (t->rt.id) UnloadRenderTexture(t->rt);
        t->rt = (RenderTexture2D){0};
        return;
    }
    if (!t->rt.id || t->rt.texture.width < rw || t->rt.texture.height < rh || t->rt.texture.width > rw * 2) {
        if (t->rt.id) UnloadRenderTexture(t->rt);
        t->rt = LoadRenderTexture(rw, rh);
        SetTextureFilter(t->rt.texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
    }
    BeginTextureMode(t->rt);
    ClearBackground(BLANK);
    PremultipliedPaint();
    int passes = o > 0 ? 2 : 1;
    for (int pass = 0; pass < passes; pass++) {
        bool outline = passes == 2 && pass == 0;
        for (int i = 0; i < n; i++) {
            float x = t->pad, y = t->pad + i * gap;
            if (st->align == R36_ALIGN_CENTER) x += (w - lines[i].width) / 2;
            else if (st->align == R36_ALIGN_RIGHT) x += w - lines[i].width;
            const char *p = lines[i].start, *end = p + lines[i].bytes;
            while (p < end) {
                int len = 0, cp = GetCodepointNext(p, &len);
                const Font *f = FontFor(fe, cp, &base);
                int gi = GetGlyphIndex(*f, cp);
                float scale = size / (float)f->baseSize;
                if (cp != ' ') {
                    if (outline) {
                        int dirs = o > 2 ? 16 : 8;
                        for (int d = 0; d < dirs; d++) {
                            float a = 2 * PI * d / dirs;
                            DrawTextCodepoint(*f, cp, (Vector2){x + cosf(a) * o, y + sinf(a) * o}, size, st->outline);
                        }
                    } else {
                        DrawTextCodepoint(*f, cp, (Vector2){x, y}, size, st->color);
                    }
                }
                float adv = f->glyphs[gi].advanceX ? (float)f->glyphs[gi].advanceX : f->recs[gi].width;
                x += adv * scale;
                p += len;
            }
        }
    }
    EndBlendMode();
    EndTextureMode();
}

// Copies text into the object's buffer. What does not fit is cut at a character boundary, and said once per text.
static void StoreText(TextImpl *t, const char *src) {
    size_t cap = sizeof t->pub.text, len = strlen(src);
    if (len >= cap) {
        len = cap - 1;
        while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80) len--;   // not inside a UTF-8 character
        if (!t->cutLogged) {
            t->cutLogged = true;
            R36Log("2d: text is longer than %d bytes and is cut: '%.24s...'", (int)cap - 1, src);
        }
    }
    memcpy(t->pub.text, src, len);
    t->pub.text[len] = 0;
}

R36Text *R36AddText(float x, float y, const char *text, R36TextStyle style) {
    TextImpl *t = World2DNewObject(K_TEXT, sizeof(TextImpl));
    t->pub.x = x;
    t->pub.y = y;
    if (style.size <= 0) style.size = 24;
    if (style.color.a == 0 && style.color.r == 0 && style.color.g == 0 && style.color.b == 0) style.color = WHITE;
    if (style.outline.a == 0 && style.outline.r == 0 && style.outline.g == 0 && style.outline.b == 0) style.outline = BLACK;
    if (style.lineSpacing <= 0) style.lineSpacing = style.size * 1.2f;
    if (style.font && !FindFont(style.font)) R36Log("2d: R36AddText: no font '%s' (R36LoadFont first)", style.font);
    t->style = style;
    StoreText(t, text ? text : "");
    t->dirty = t->measureDirty = true;
    return &t->pub;
}

void R36SetText(R36Text *tp, const char *format, ...) {
    char buf[1024];   // longer than the text: what does not fit in the text is cut (and said) by StoreText
    va_list ap;
    va_start(ap, format);
    vsnprintf(buf, sizeof buf, format, ap);
    va_end(ap);
    TextImpl *t = (TextImpl *)tp;
    char old[sizeof tp->text];
    memcpy(old, tp->text, sizeof old);
    StoreText(t, buf);
    if (memcmp(old, tp->text, sizeof old) == 0) return;
    ((TextImpl *)tp)->dirty = ((TextImpl *)tp)->measureDirty = true;
}

float R36TextWidth(const R36Text *tp) {
    TextImpl *t = (TextImpl *)tp;
    MeasureTextObject(t);
    return t->w * fabsf(tp->scaleX);
}

float R36TextHeight(const R36Text *tp) {
    TextImpl *t = (TextImpl *)tp;
    MeasureTextObject(t);
    return t->h * fabsf(tp->scaleY);
}

// ------------------------------------------------------------------------------------------------ layers

// Layers and tile layers are cached as 256x256 pieces, painted when they come near the screen. The pieces are
// packed into a few big "atlas" textures, so all the scenery draws with one or two draw calls (each texture
// change costs a draw call, and those are slow on the console). A piece takes a 258x258 slot: the picture
// plus a 1-pixel border copied from its edges, so smoothed (zoomed) drawing shows no seams between pieces.
// A piece with nothing in it takes no slot.

#define SLOT (LAYER_TILE + 2)
#define PAGE_SLOTS 8                       // 8x8 slots per page
#define PAGE_SIZE (SLOT * PAGE_SLOTS)      // 2064 pixels, 17 MB
#define MAX_PAGES (MAX_LAYER_TILES / (PAGE_SLOTS * PAGE_SLOTS))

static RenderTexture2D pages[MAX_PAGES];
static bool slotUsed[MAX_PAGES * PAGE_SLOTS * PAGE_SLOTS];
static RenderTexture2D scratch;            // a piece is painted here first, to look at its pixels
static Rectangle paintArea;                // the part of the layer being painted (R36PaintArea)
static bool painting;

static void Quad(unsigned tex, const Vector2 *p, float u0, float v0, float u1, float v1, float z, Color c);
static void RectQuad(unsigned tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float z, Color c);
static void QuadUV(unsigned tex, const Vector2 *p, const Vector2 *uv, float z, Color c);

static void CacheInit(LayerCache *c, float width, float height) {
    c->nx = (int)ceilf(width / LAYER_TILE);
    c->ny = (int)ceilf(height / LAYER_TILE);
    if (c->nx < 1) c->nx = 1;
    if (c->ny < 1) c->ny = 1;
    c->tiles = calloc((size_t)(c->nx * c->ny), sizeof(LayerTile));
    for (int i = 0; i < c->nx * c->ny; i++) c->tiles[i].slot = -1;
}

static void CacheFree(LayerCache *c) {
    for (int i = 0; c->tiles && i < c->nx * c->ny; i++)
        if (c->tiles[i].slot >= 0) slotUsed[c->tiles[i].slot] = false;
    free(c->tiles);
    c->tiles = NULL;
}

static void CacheInvalidate(LayerCache *c) {
    for (int i = 0; c->tiles && i < c->nx * c->ny; i++) c->tiles[i].painted = false;
}

static LayerCache *CacheOf(R36Object *o) {
    if (o->kind_ == K_LAYER) return &((LayerImpl *)o)->cache;
    if (o->kind_ == K_TILELAYER) return &((TileLayerImpl *)o)->cache;
    return NULL;
}

// A free slot: an unused one, else the one of the piece unseen for longest (not one on screen now).
static int AllocSlot(void) {
    for (int i = 0; i < MAX_PAGES * PAGE_SLOTS * PAGE_SLOTS; i++) {
        if (slotUsed[i]) continue;
        int page = i / (PAGE_SLOTS * PAGE_SLOTS);
        if (!pages[page].id) {
            pages[page] = LoadRenderTexture(PAGE_SIZE, PAGE_SIZE);
            SetTextureFilter(pages[page].texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
        }
        slotUsed[i] = true;
        return i;
    }
    LayerTile *oldest = NULL;
    for (int i = 0; i < objCount; i++) {
        LayerCache *c = CacheOf(objs[i]);
        for (int k = 0; c && k < c->nx * c->ny; k++) {
            LayerTile *t = &c->tiles[k];
            if (t->slot >= 0 && t->usedFrame < frameNo && (!oldest || t->usedFrame < oldest->usedFrame)) oldest = t;
        }
    }
    if (!oldest) return -1;
    int slot = oldest->slot;
    oldest->slot = -1;
    oldest->painted = false;
    return slot;
}

static void SlotOrigin(int slot, float *x, float *y) {   // top-left of the picture inside the slot, in its page
    int i = slot % (PAGE_SLOTS * PAGE_SLOTS);
    *x = (float)((i % PAGE_SLOTS) * SLOT + 1);
    *y = (float)((i / PAGE_SLOTS) * SLOT + 1);
}

// Paints the tiles of a tile layer that touch the piece at (tx, ty), in the piece's coordinates.
static void PaintTiles(const TileLayerImpl *tl, int tx, int ty) {
    const R36Tilemap *m = tl->pub.map;
    const TilemapImpl *map = (const TilemapImpl *)m;
    float tw = (float)m->tileWidth, th = (float)m->tileHeight, x0 = (float)tx * LAYER_TILE, y0 = (float)ty * LAYER_TILE;
    int tallest = m->tileHeight;
    for (int i = 0; i < map->tilesetCount; i++)
        if (map->tilesets[i].tileH > tallest) tallest = map->tilesets[i].tileH;
    int widest = m->tileWidth;
    for (int i = 0; i < map->tilesetCount; i++)
        if (map->tilesets[i].tileW > widest) widest = map->tilesets[i].tileW;
    // tiles sit on the bottom-left of their cell: tall ones reach up from rows below, wide ones right from the left
    int c0 = (int)floorf((x0 - (widest - tw)) / tw), c1 = (int)floorf((x0 + LAYER_TILE - 1) / tw);
    int r0 = (int)floorf(y0 / th), r1 = (int)floorf((y0 + LAYER_TILE - 1 + (tallest - th)) / th);
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 >= m->width) c1 = m->width - 1;
    if (r1 >= m->height) r1 = m->height - 1;
    for (int r = r0; r <= r1; r++)
        for (int col = c0; col <= c1; col++) {
            unsigned gid = (unsigned)tl->gids[r * m->width + col];
            if ((gid & GID_MASK) == 0) continue;
            int local;
            const Tileset *ts = TilesetFor(map, (int)(gid & GID_MASK), &local);
            if (!ts) continue;
            int sx = ts->margin + (local % ts->columns) * (ts->tileW + ts->spacing);
            int sy = ts->margin + (local / ts->columns) * (ts->tileH + ts->spacing);
            float ttw = (float)ts->texture.width, tth = (float)ts->texture.height;
            float u0 = sx / ttw, v0 = sy / tth, u1 = (sx + ts->tileW) / ttw, v1 = (sy + ts->tileH) / tth;
            // corners: top-left, bottom-left, bottom-right, top-right. Tiled's order: diagonal (swap the top-right and
            // bottom-left corners), then horizontal, then vertical.
            Vector2 uv[4] = {{u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}}, k;
            if (gid & GID_FLIP_D) { k = uv[1]; uv[1] = uv[3]; uv[3] = k; }
            if (gid & GID_FLIP_H) { k = uv[0]; uv[0] = uv[3]; uv[3] = k; k = uv[1]; uv[1] = uv[2]; uv[2] = k; }
            if (gid & GID_FLIP_V) { k = uv[0]; uv[0] = uv[1]; uv[1] = k; k = uv[3]; uv[3] = uv[2]; uv[2] = k; }
            float qw = (float)ts->tileW, qh = (float)ts->tileH;
            if (gid & GID_FLIP_D) { qw = (float)ts->tileH; qh = (float)ts->tileW; }   // a turned wide tile is tall
            float qx = col * tw - x0, qy = (r + 1) * th - qh - y0;
            const Vector2 p[4] = {{qx, qy}, {qx, qy + qh}, {qx + qw, qy + qh}, {qx + qw, qy}};
            QuadUV(ts->texture.id, p, uv, 0, WHITE);
        }
}

static void PaintPiece(R36Object *o, LayerCache *c, int tx, int ty) {
    LayerTile *t = &c->tiles[ty * c->nx + tx];
    if (!scratch.id) scratch = LoadRenderTexture(LAYER_TILE, LAYER_TILE);
    BeginTextureMode(scratch);
    // Cleared by drawing, not glClear: Intel's driver (Mesa iris) skips a glClear of a texture that was cleared,
    // drawn and read back before, leaving ghosts of the previous piece.
    rlDisableColorBlend();
    DrawRectangle(0, 0, LAYER_TILE, LAYER_TILE, BLANK);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    if (o->kind_ == K_LAYER) {   // raylib drawing (straight alpha) made premultiplied
        LayerImpl *l = (LayerImpl *)o;
        PremultipliedPaint();
        Camera2D cam2 = {0};
        cam2.target = (Vector2){(float)tx * LAYER_TILE, (float)ty * LAYER_TILE};
        cam2.zoom = 1;
        BeginMode2D(cam2);
        paintArea = (Rectangle){(float)tx * LAYER_TILE, (float)ty * LAYER_TILE, LAYER_TILE, LAYER_TILE};
        painting = true;
        if (l->paint) l->paint(&l->pub);
        painting = false;
        EndMode2D();
        EndBlendMode();
    } else {                     // tiles (premultiplied already)
        rlSetBlendMode(RL_BLEND_ALPHA_PREMULTIPLY);
        PaintTiles((const TileLayerImpl *)o, tx, ty);
        rlDrawRenderBatchActive();
        rlSetBlendMode(RL_BLEND_ALPHA);
    }
    // class each 64x64 cell by its pixels (read from the framebuffer: bottom row first)
    rlDrawRenderBatchActive();
    unsigned char *px = rlR36ReadPixelsRGBA(LAYER_TILE, LAYER_TILE);
    EndTextureMode();
    Color bg = cam.background;
    t->bg = bg;
    bool any = false;
    for (int cy = 0; cy < CELLS_PER_TILE; cy++)
        for (int cx = 0; cx < CELLS_PER_TILE; cx++) {
            int lo = 255, hi = 0;
            bool allBg = true;
            for (int y = 0; y < LAYER_CELL; y++) {
                const unsigned char *row = px + ((LAYER_TILE - 1 - (cy * LAYER_CELL + y)) * LAYER_TILE + cx * LAYER_CELL) * 4;
                for (int x = 0; x < LAYER_CELL; x++, row += 4) {
                    int a = row[3];
                    if (a < lo) lo = a;
                    if (a > hi) hi = a;
                    if (allBg && (a != 255 || row[0] != bg.r || row[1] != bg.g || row[2] != bg.b)) allBg = false;
                }
            }
            int k = hi == 0 ? 0 : allBg ? 3 : lo == 255 ? 2 : 1;
            t->cell[cy * CELLS_PER_TILE + cx] = (unsigned char)k;
            any |= k != 0;
        }
    free(px);
    t->painted = true;
    if (!any) {   // nothing there: no slot needed
        if (t->slot >= 0) slotUsed[t->slot] = false;
        t->slot = -1;
        return;
    }
    if (t->slot < 0) t->slot = AllocSlot();
    if (t->slot < 0) {
        if (!sceneryFullLogged) R36Log("2d: too much scenery on screen at once (more than %d pieces of 256x256)", MAX_LAYER_TILES);
        sceneryFullLogged = true;
        t->painted = false;
        return;
    }
    // copy it into its slot, exactly (no blending), with the 1-pixel border
    float x, y, h = 0.5f / LAYER_TILE;
    SlotOrigin(t->slot, &x, &y);
    BeginTextureMode(pages[t->slot / (PAGE_SLOTS * PAGE_SLOTS)]);
    rlDisableColorBlend();
    unsigned id = scratch.texture.id;
    RectQuad(id, x, y, LAYER_TILE, LAYER_TILE, 0, 1, 1, 0, 0, WHITE);
    RectQuad(id, x - 1, y, 1, LAYER_TILE, h, 1, h, 0, 0, WHITE);                       // left
    RectQuad(id, x + LAYER_TILE, y, 1, LAYER_TILE, 1 - h, 1, 1 - h, 0, 0, WHITE);      // right
    RectQuad(id, x, y - 1, LAYER_TILE, 1, 0, 1 - h, 1, 1 - h, 0, WHITE);               // top
    RectQuad(id, x, y + LAYER_TILE, LAYER_TILE, 1, 0, h, 1, h, 0, WHITE);              // bottom
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    EndTextureMode();
}

R36Layer *R36AddLayer(float width, float height, void (*paint)(R36Layer *self)) {
    LayerImpl *l = World2DNewObject(K_LAYER, sizeof(LayerImpl));
    l->pub.width = width;
    l->pub.height = height;
    l->paint = paint;
    CacheInit(&l->cache, width, height);
    return &l->pub;
}

void R36RepaintLayer(R36Layer *lp) { CacheInvalidate(&((LayerImpl *)lp)->cache); }

void R36RepaintLayerArea(R36Layer *lp, Rectangle area) {
    LayerCache *c = &((LayerImpl *)lp)->cache;
    int x0 = (int)floorf(area.x / LAYER_TILE), x1 = (int)floorf((area.x + area.width - 0.001f) / LAYER_TILE);
    int y0 = (int)floorf(area.y / LAYER_TILE), y1 = (int)floorf((area.y + area.height - 0.001f) / LAYER_TILE);
    for (int ty = y0 < 0 ? 0 : y0; ty <= y1 && ty < c->ny; ty++)
        for (int tx = x0 < 0 ? 0 : x0; tx <= x1 && tx < c->nx; tx++) c->tiles[ty * c->nx + tx].painted = false;
}

Rectangle R36PaintArea(void) { return painting ? paintArea : (Rectangle){-1e9f, -1e9f, 2e9f, 2e9f}; }

void World2DTileLayerCreated(TileLayerImpl *tl) { CacheInit(&tl->cache, tl->pub.map->widthPixels, tl->pub.map->heightPixels); }

void World2DTileChanged(TileLayerImpl *tl, int col, int row) {   // repaint the pieces the tile is in
    const R36Tilemap *m = tl->pub.map;
    LayerCache *c = &tl->cache;
    if (!c->tiles) return;
    float x0 = (float)col * m->tileWidth, y1 = (float)(row + 1) * m->tileHeight;
    int tx0 = (int)(x0 / LAYER_TILE), tx1 = (int)((x0 + 4 * m->tileWidth) / LAYER_TILE);   // (wide tiles)
    int ty0 = (int)((y1 - 4 * m->tileHeight) / LAYER_TILE), ty1 = (int)((y1 - 1) / LAYER_TILE);   // (tall tiles)
    for (int ty = ty0 < 0 ? 0 : ty0; ty <= ty1 && ty < c->ny; ty++)
        for (int tx = tx0; tx <= tx1 && tx < c->nx; tx++) c->tiles[ty * c->nx + tx].painted = false;
}

float R36ParallaxSize(float levelSize, float factor) {
    float view = ViewW();
    return view + fmaxf(levelSize - view, 0) * factor;
}

// The part of a layer on screen, in pieces (with `margin` pieces more around it).
static bool PieceRange(const R36Object *o, const LayerCache *c, int margin, int *x0, int *x1, int *y0, int *y1) {
    float z = cam.zoom > 0 ? cam.zoom : 1;
    Vector2 off = ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float lx0 = (0 - off.x) / z - o->x, lx1 = (ViewW() - off.x) / z - o->x;
    float ly0 = (0 - off.y) / z - o->y, ly1 = (ViewH() - off.y) / z - o->y;
    *x0 = (int)floorf(lx0 / LAYER_TILE) - margin;
    *x1 = (int)floorf(lx1 / LAYER_TILE) + margin;
    *y0 = (int)floorf(ly0 / LAYER_TILE) - margin;
    *y1 = (int)floorf(ly1 / LAYER_TILE) + margin;
    if (*x0 < 0) *x0 = 0;
    if (*y0 < 0) *y0 = 0;
    if (*x1 >= c->nx) *x1 = c->nx - 1;
    if (*y1 >= c->ny) *y1 = c->ny - 1;
    return *x0 <= *x1 && *y0 <= *y1;
}

// Paints the pieces on screen now, and up to two more near the screen per frame (so scrolling finds them ready).
static void PrepareLayers(void) {
    int budget = 2;
    for (int i = 0; i < objCount; i++) {
        R36Object *o = objs[i];
        LayerCache *c = CacheOf(o);
        if (!c || !c->tiles || !o->visible || HEADER(o)->destroyed) continue;
        int x0, x1, y0, y1;
        if (PieceRange(o, c, 0, &x0, &x1, &y0, &y1))
            for (int ty = y0; ty <= y1; ty++)
                for (int tx = x0; tx <= x1; tx++) {
                    LayerTile *t = &c->tiles[ty * c->nx + tx];
                    t->usedFrame = frameNo;
                    if (!t->painted) PaintPiece(o, c, tx, ty);
                }
        if (PieceRange(o, c, 1, &x0, &x1, &y0, &y1))
            for (int ty = y0; ty <= y1 && budget > 0; ty++)
                for (int tx = x0; tx <= x1 && budget > 0; tx++) {
                    LayerTile *t = &c->tiles[ty * c->nx + tx];
                    if (t->painted) continue;
                    t->usedFrame = frameNo;
                    PaintPiece(o, c, tx, ty);
                    budget--;
                }
    }
}

// ------------------------------------------------------------------------------------------------ drawings, emitters

R36Drawing *R36AddDrawing(int depth, void (*draw)(R36Drawing *self)) {
    R36Drawing *d = World2DNewObject(K_DRAWING, sizeof(R36Drawing));
    d->depth = depth;
    d->draw = draw;
    return d;
}

R36Emitter *R36AddEmitter(float x, float y, R36EmitterConfig c) {
    EmitterImpl *e = World2DNewObject(K_EMITTER, sizeof(EmitterImpl));
    e->pub.x = x;
    e->pub.y = y;
    if (c.angleMin == 0 && c.angleMax == 0) c.angleMax = 360;
    if (c.lifespan <= 0) c.lifespan = 1;
    if (c.scaleStart == 0 && c.scaleEnd == 0) c.scaleStart = c.scaleEnd = 1;
    if (c.alphaStart == 0 && c.alphaEnd == 0) c.alphaStart = 1;
    if (c.tint.a == 0 && c.tint.r == 0 && c.tint.g == 0 && c.tint.b == 0) c.tint = WHITE;
    if (c.width <= 0) c.width = 6;
    if (c.height <= 0) c.height = 6;
    if (c.max <= 0) c.max = 200;
    for (int i = 0; i < 8 && (c.tints[i].a || c.tints[i].r || c.tints[i].g || c.tints[i].b); i++) e->tintCount++;
    e->cfg = c;
    e->sheet = c.sheet ? FindSheet(c.sheet) : -1;
    if (c.sheet && e->sheet < 0) R36Log("2d: R36AddEmitter: no sheet '%s'", c.sheet);
    e->ps = calloc((size_t)c.max, sizeof(Particle));
    e->pub.emitting = c.frequency > 0;
    return &e->pub;
}

static float Rand(float lo, float hi) { return lo + (hi - lo) * (float)GetRandomValue(0, 10000) / 10000.0f; }

static void Emit(EmitterImpl *e) {
    if (e->count >= e->cfg.max) return;
    const R36EmitterConfig *c = &e->cfg;
    Particle *p = &e->ps[e->count++];
    float a = Rand(c->angleMin, c->angleMax) * DEG2RAD, sp = Rand(c->speedMin, c->speedMax);
    *p = (Particle){e->pub.x, e->pub.y, cosf(a) * sp, sinf(a) * sp, 0, c->lifespan, Rand(0, 360) * (c->spinMax != 0 || c->spinMin != 0),
                    Rand(c->spinMin, c->spinMax), 0, c->tint};
    if (e->tintCount) p->tint = c->tints[GetRandomValue(0, e->tintCount - 1)];
    if (c->randomFrame && e->sheet >= 0) p->frame = GetRandomValue(0, sheets[e->sheet].frames - 1);
}

void R36Burst(R36Emitter *ep, int count) {
    for (int i = 0; i < count; i++) Emit((EmitterImpl *)ep);
}

static void UpdateEmitter(EmitterImpl *e, float dt) {
    if (e->pub.emitting && e->cfg.frequency > 0) {
        e->carry += dt;
        while (e->carry >= e->cfg.frequency) {
            e->carry -= e->cfg.frequency;
            Emit(e);
        }
    }
    int n = 0;
    for (int i = 0; i < e->count; i++) {
        Particle *p = &e->ps[i];
        p->age += dt;
        if (p->age >= p->life) continue;
        p->vy += e->cfg.gravityY * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->angle += p->spin * dt;
        e->ps[n++] = *p;
    }
    e->count = n;
}

// ------------------------------------------------------------------------------------------------ update

static void Step(float h) {
    StepPhysics(h);
    StepTweens(h);
    StepTimers(h);
}

void R36World2DBeginFrame(void) {
    if (scenePending) {
        scenePending = false;
        ClearWorld();
        ResetCamera();
        gravity = (Vector2){0, 0};
        worldBounds = (Rectangle){0};
        paused = false;
        scene = pendingScene;
        sceneData = pendingData;
        if (scene && scene->create) scene->create();
    }
}

void R36World2DUpdate(float dt) {
    frameNo++;
    if (scene && scene->update) scene->update(dt);
    if (fixedStep > 0) {
        stepCarry += dt;
        int n = 0;
        while (stepCarry >= fixedStep && n++ < 8) {
            Step(fixedStep);
            stepCarry -= fixedStep;
        }
        if (stepCarry > fixedStep) stepCarry = 0;   // far behind: drop time rather than spiral
    } else {
        Step(dt);
    }
    for (int i = 0; i < objCount; i++) {
        R36Object *o = objs[i];
        if (HEADER(o)->destroyed || (paused && !o->ignorePause)) continue;
        if (o->kind_ == K_SPRITE) UpdateAnim((SpriteImpl *)o, dt);
        else if (o->kind_ == K_EMITTER) UpdateEmitter((EmitterImpl *)o, dt);
    }
    StepCamera(dt);
    Sweep();
    if (!IsWindowReady()) return;   // no window (tests): nothing to prepare for drawing
    for (int i = 0; i < objCount; i++)
        if (objs[i]->kind_ == K_TEXT && ((TextImpl *)objs[i])->dirty) RenderText((TextImpl *)objs[i]);
    PrepareLayers();
}

bool R36World2DActive(void) { return objCount > 0 || scene != NULL; }

// ------------------------------------------------------------------------------------------------ drawing

static float viewArea;
static double drawnArea;

static Color Premul(Color tint, float alpha) {
    float a = fminf(fmaxf(alpha, 0), 1) * tint.a / 255.0f;
    return (Color){(unsigned char)(tint.r * a), (unsigned char)(tint.g * a), (unsigned char)(tint.b * a), (unsigned char)(255 * a)};
}

// A quad with a texture coordinate per corner (uv[i] for p[i]): corners in screen pixels (top-left, bottom-left,
// bottom-right, top-right). Turned tiles need this: a diagonal flip is not a rectangle of the texture.
static void QuadUV(unsigned tex, const Vector2 *p, const Vector2 *uv, float z, Color c) {
    rlSetTexture(tex);
    rlBegin(RL_QUADS);
    rlColor4ub(c.r, c.g, c.b, c.a);
    rlNormal3f(0, 0, 1);
    for (int i = 0; i < 4; i++) {
        rlTexCoord2f(uv[i].x, uv[i].y);
        rlVertex3f(p[i].x, p[i].y, z);
    }
    rlEnd();
    // area for the stats (parallelogram)
    drawnArea += fabsf((p[3].x - p[0].x) * (p[1].y - p[0].y) - (p[3].y - p[0].y) * (p[1].x - p[0].x));
}

// The same with one rectangle of the texture (u0, v0 at the top-left, u1, v1 at the bottom-right).
static void Quad(unsigned tex, const Vector2 *p, float u0, float v0, float u1, float v1, float z, Color c) {
    const Vector2 uv[4] = {{u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}};
    QuadUV(tex, p, uv, z, c);
}

static void RectQuad(unsigned tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float z, Color c) {
    Vector2 p[4] = {{x, y}, {x, y + h}, {x + w, y + h}, {x + w, y}};
    Quad(tex, p, u0, v0, u1, v1, z, c);
}

// A transformed quad of size w x h whose point (ox, oy) inside it is at world (x, y).
static void ObjectQuad(const R36Object *o, unsigned tex, float w, float h, float u0, float v0, float u1, float v1, float z,
                       Color c, float x, float y, float angle) {
    Vector2 off = ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zm = cam.zoom > 0 ? cam.zoom : 1;
    float ox = o->originX * w, oy = o->originY * h;
    Vector2 corners[4] = {{-ox, -oy}, {-ox, h - oy}, {w - ox, h - oy}, {w - ox, -oy}};
    float s = sinf(angle * DEG2RAD), co = cosf(angle * DEG2RAD);
    Vector2 p[4];
    for (int i = 0; i < 4; i++) {
        float cx = corners[i].x, cy = corners[i].y;
        float rx = angle != 0 ? cx * co - cy * s : cx, ry = angle != 0 ? cx * s + cy * co : cy;
        p[i] = (Vector2){(x + rx) * zm + off.x, (y + ry) * zm + off.y};
    }
    Quad(tex, p, u0, v0, u1, v1, z, c);
}

static void DrawSprite(const SpriteImpl *s, float z) {
    if (s->sheet < 0) return;
    const R36Sprite *sp = &s->pub;
    const Sheet *sh = &sheets[s->sheet];
    int frame = sp->frame % sh->frames;
    if (frame < 0) frame = 0;
    float tw = (float)sh->texture.width, th = (float)sh->texture.height;
    float u0 = (float)(frame % sh->columns) * sh->frameW / tw, v0 = (float)(frame / sh->columns) * sh->frameH / th;
    float u1 = u0 + sh->frameW / tw, v1 = v0 + sh->frameH / th;
    bool fx = sp->flipX != (sp->scaleX < 0), fy = sp->flipY != (sp->scaleY < 0);
    if (fx) { float t = u0; u0 = u1; u1 = t; }
    if (fy) { float t = v0; v0 = v1; v1 = t; }
    float w = sh->frameW * sh->scale * fabsf(sp->scaleX), h = sh->frameH * sh->scale * fabsf(sp->scaleY);
    ObjectQuad((const R36Object *)sp, sh->texture.id, w, h, u0, v0, u1, v1, z, Premul(sp->tint, sp->alpha), sp->x, sp->y, sp->angle);
}

static void DrawText2D(TextImpl *t, float z) {
    if (!t->rt.id) return;
    const R36Text *tp = &t->pub;
    float tw = (float)t->rt.texture.width, th = (float)t->rt.texture.height;
    float w = t->w + 2 * t->pad, h = t->h + 2 * t->pad;
    float sx = fabsf(tp->scaleX), sy = fabsf(tp->scaleY);
    // render textures are stored bottom-up
    float u0 = 0, u1 = w / tw, v0 = 1, v1 = 1 - h / th;
    if (tp->flipX) { float k = u0; u0 = u1; u1 = k; }
    if (tp->flipY) { float k = v0; v0 = v1; v1 = k; }
    R36Object o = *(const R36Object *)tp;   // the origin refers to the text, not its outline margin
    float qw = w * sx, qh = h * sy;
    o.originX = (tp->originX * t->w + t->pad) / w;
    o.originY = (tp->originY * t->h + t->pad) / h;
    ObjectQuad(&o, t->rt.texture.id, qw, qh, u0, v0, u1, v1, z, Premul(tp->tint, tp->alpha), tp->x, tp->y, tp->angle);
}

// The cached cells of a layer or tile layer: `solid` true draws the opaque ones (and those of only the
// background colour, unless nothing is behind them), false the see-through ones.
static void DrawCached(const R36Object *o, const LayerCache *c, float z, bool solid, bool backmost) {
    int x0, x1, y0, y1;
    if (!c->tiles || !PieceRange(o, c, 0, &x0, &x1, &y0, &y1)) return;
    Vector2 off = ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zm = cam.zoom > 0 ? cam.zoom : 1, cs = LAYER_CELL * zm, k = 1.0f / PAGE_SIZE;
    Color col = Premul(o->tint, o->alpha);
    for (int ty = y0; ty <= y1; ty++)
        for (int tx = x0; tx <= x1; tx++) {
            const LayerTile *t = &c->tiles[ty * c->nx + tx];
            if (!t->painted || t->slot < 0) continue;
            unsigned tex = pages[t->slot / (PAGE_SLOTS * PAGE_SLOTS)].texture.id;
            float sx, sy;
            SlotOrigin(t->slot, &sx, &sy);
            for (int cy = 0; cy < CELLS_PER_TILE; cy++)
                for (int cx = 0; cx < CELLS_PER_TILE; cx++) {
                    int kind = t->cell[cy * CELLS_PER_TILE + cx];
                    if (kind == 0) continue;
                    // plain background cells need no drawing on the backmost layer, while the clear colour is still theirs
                    if (kind == 3 && backmost && t->bg.r == cam.background.r && t->bg.g == cam.background.g &&
                        t->bg.b == cam.background.b)
                        continue;
                    if ((kind >= 2) != solid) continue;
                    float x = (o->x + tx * LAYER_TILE + cx * LAYER_CELL) * zm + off.x;
                    float y = (o->y + ty * LAYER_TILE + cy * LAYER_CELL) * zm + off.y;
                    if (x > ViewW() || y > ViewH() || x + cs < 0 || y + cs < 0) continue;
                    float u0 = (sx + cx * LAYER_CELL) * k, u1 = u0 + LAYER_CELL * k;
                    float v0 = 1 - (sy + cy * LAYER_CELL) * k, v1 = v0 - LAYER_CELL * k;   // (stored bottom-up)
                    RectQuad(tex, x, y, cs, cs, u0, v0, u1, v1, z, col);
                }
        }
}

static void DrawEmitter(const EmitterImpl *e, float z) {
    const R36EmitterConfig *c = &e->cfg;
    const Sheet *sh = e->sheet >= 0 ? &sheets[e->sheet] : NULL;
    unsigned tex = sh ? sh->texture.id : rlGetTextureIdDefault();
    R36Object o = *(const R36Object *)&e->pub;
    o.originX = o.originY = 0.5f;
    for (int i = 0; i < e->count; i++) {
        const Particle *p = &e->ps[i];
        float k = p->age / p->life;
        float scale = c->scaleStart + (c->scaleEnd - c->scaleStart) * k;
        float alpha = (c->alphaStart + (c->alphaEnd - c->alphaStart) * k) * e->pub.alpha;
        float u0 = 0, v0 = 0, u1 = 1, v1 = 1, w = c->width, h = c->height;
        if (sh) {
            float tw = (float)sh->texture.width, th = (float)sh->texture.height;
            u0 = (float)(p->frame % sh->columns) * sh->frameW / tw;
            v0 = (float)(p->frame / sh->columns) * sh->frameH / th;
            u1 = u0 + sh->frameW / tw;
            v1 = v0 + sh->frameH / th;
            w = sh->frameW * sh->scale;
            h = sh->frameH * sh->scale;
        }
        ObjectQuad(&o, tex, w * scale, h * scale, u0, v0, u1, v1, z, Premul(p->tint, alpha), p->x, p->y, p->angle);
    }
}

static int ByDepth(const void *a, const void *b) {
    const R36Object *x = *(R36Object *const *)a, *y = *(R36Object *const *)b;
    if (x->depth != y->depth) return x->depth < y->depth ? -1 : 1;
    long sx = HEADER(x)->seq, sy = HEADER(y)->seq;
    return sx < sy ? -1 : sx > sy;
}

static R36Object **sorted;
static int sortedCap;
static R36BlendMode currentBlend;

static void SetBlend(R36BlendMode m) {
    if (m == currentBlend) return;
    currentBlend = m;
    rlDrawRenderBatchActive();
    if (m == R36_BLEND_ADD) {
        rlSetBlendFactors(RL_ONE, RL_ONE, RL_FUNC_ADD);
        rlSetBlendMode(RL_BLEND_CUSTOM);
    } else {
        rlSetBlendMode(RL_BLEND_ALPHA_PREMULTIPLY);
    }
}

void R36World2DDraw(void) {
    drawnArea = 0;
    viewArea = ViewW() * ViewH();
    rlDrawRenderBatchActive();
    ClearBackground(cam.background);   // colour and depth
    int n = 0;
    if (sortedCap < objCount) {
        sortedCap = objCount + 64;
        sorted = realloc(sorted, sizeof(R36Object *) * (size_t)sortedCap);
    }
    for (int i = 0; i < objCount; i++)
        if (objs[i]->visible && objs[i]->alpha > 0 && !HEADER(objs[i])->destroyed) sorted[n++] = objs[i];
    qsort(sorted, (size_t)n, sizeof(R36Object *), ByDepth);
    statObjects = n;
    // depth value of each object: back -0.99 .. front -0.01 (raylib's 2D projection sees z in -1..0)
#define ZOF(i) (-0.99f + 0.98f * (float)((i) + 1) / (float)(n + 1))

    // 1. solid pass
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDisableColorBlend();
    for (int i = n - 1; i >= 0; i--) {
        R36Object *o = sorted[i];
        if (o->blend != R36_BLEND_NORMAL || o->alpha < 1 || o->tint.a < 255) continue;
        const LayerCache *c = CacheOf(o);
        if (c) DrawCached(o, c, ZOF(i), true, i == 0);
    }
    rlDrawRenderBatchActive();

    // 2. blended pass
    rlEnableColorBlend();
    rlDisableDepthMask();
    currentBlend = (R36BlendMode)-1;
    SetBlend(R36_BLEND_NORMAL);
    for (int i = 0; i < n; i++) {
        R36Object *o = sorted[i];
        float z = ZOF(i);
        bool opaqueSolid = o->blend == R36_BLEND_NORMAL && o->alpha >= 1 && o->tint.a == 255;
        SetBlend(o->blend);
        switch (o->kind_) {
            case K_SPRITE: DrawSprite((SpriteImpl *)o, z); break;
            case K_TEXT: DrawText2D((TextImpl *)o, z); break;
            case K_LAYER:
            case K_TILELAYER:
                DrawCached(o, CacheOf(o), z, false, i == 0);
                if (!opaqueSolid) DrawCached(o, CacheOf(o), z, true, i == 0);
                break;
            case K_EMITTER: DrawEmitter((EmitterImpl *)o, z); break;
            case K_DRAWING: {
                R36Drawing *d = (R36Drawing *)o;
                if (!d->draw) break;
                rlDrawRenderBatchActive();   // also restarts raylib's own 2D depth at -1
                rlSetBlendMode(RL_BLEND_ALPHA);
                Vector2 off = ViewOffset(o->scrollFactorX, o->scrollFactorY);
                float zm = cam.zoom > 0 ? cam.zoom : 1;
                rlPushMatrix();
                rlTranslatef(off.x, off.y, z + 1.0f);   // raylib draws 2D at depth -1 and up
                rlScalef(zm, zm, 1);
                rlTranslatef(o->x, o->y, 0);
                d->draw(d);
                rlDrawRenderBatchActive();
                rlPopMatrix();
                currentBlend = (R36BlendMode)-1;
                SetBlend(o->blend);
                break;
            }
            default: break;
        }
    }
    rlDrawRenderBatchActive();
    rlDisableDepthTest();
    rlEnableDepthMask();
    rlSetBlendMode(RL_BLEND_ALPHA);
    currentBlend = R36_BLEND_NORMAL;
#undef ZOF

    // 3. on top: collision boxes, flash and fade
    if (showBodies) {
        Vector2 off = ViewOffset(1, 1);
        float zm = cam.zoom > 0 ? cam.zoom : 1;
        for (int i = 0; i < objCount; i++) {
            if (objs[i]->kind_ != K_SPRITE) continue;
            R36Sprite *s = (R36Sprite *)objs[i];
            if (!s->body.enabled || !Live(s)) continue;
            Rectangle b = BodyBox(s);
            DrawRectangleLinesEx((Rectangle){b.x * zm + off.x, b.y * zm + off.y, b.width * zm, b.height * zm}, 2,
                                 s->body.immovable ? ORANGE : LIME);
        }
    }
    if (flashLeft > 0) DrawRectangle(0, 0, (int)ViewW(), (int)ViewH(), Fade(flashColor, flashLeft / fmaxf(flashTime, 0.001f)));
    float fade = fadeDir > 0 ? 1 - fadeLeft / fadeTime : fadeDir < 0 ? fadeLeft / fadeTime : fadedOut ? 1 : 0;
    if (fade > 0) DrawRectangle(0, 0, (int)ViewW(), (int)ViewH(), Fade(fadeColor, fminf(fade, 1)));
    statScreens = viewArea > 0 ? drawnArea / viewArea : 0;
}

int R36InternalObjectCount(void) {   // live objects (tests: nothing leaks)
    int n = 0;
    for (int i = 0; i < objCount; i++) n += !HEADER(objs[i])->destroyed;
    return n;
}

void R36World2DStats(float *screens, int *objects) {
    *screens = (float)statScreens;
    *objects = statObjects;
}
