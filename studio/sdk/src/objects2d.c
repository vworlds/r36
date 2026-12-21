// objects2d.c - the 2D layer: objects, groups, scenes, sprites, drawings, emitters, the frame update and Reset.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct World2D W = W2D_DEFAULTS;

// ------------------------------------------------------------------------------------------------ objects





// stats of the last drawn frame

void *World2DNewObject(int kind, size_t size) {
    ObjHeader *h = calloc(1, sizeof(ObjHeader) + size);
    h->size = size;
    h->seq = ++W.seqCounter;
    R36Object *o = (R36Object *)(h + 1);
    o->kind_ = kind;
    o->scaleX = o->scaleY = 1;
    o->alpha = 1;
    o->tint = WHITE;
    o->visible = true;
    o->scrollFactorX = o->scrollFactorY = 1;
    W.objs = W2Grow(W.objs, W.objCount, &W.objCap, sizeof(R36Object *));
    W.objs[W.objCount++] = o;
    return o;
}


static void FreeObject(R36Object *o) {
    switch (o->kind_) {
        case K_TEXT: {
            TextImpl *t = (TextImpl *)o;
            if (t->rt.id) UnloadRenderTexture(t->rt);
            break;
        }
        case K_LAYER: W2CacheFree(&((LayerImpl *)o)->cache); break;
        case K_SPRITE: free(((SpriteImpl *)o)->actor); break;
        case K_EMITTER: free(((EmitterImpl *)o)->ps); break;
        case K_TILELAYER:
            W2CacheFree(&((TileLayerImpl *)o)->cache);
            free(((TileLayerImpl *)o)->gids);
            break;
        default: break;
    }
    free(HEADER(o));
}


void R36Destroy(void *object) {
    if (!object) return;
    if (IsGroup(object)) {   // a group: just the list (its sprites stay)
        for (int i = 0; i < W.groupCount; i++)
            if (W.groups[i] == object) {
                for (int c = W.colliderCount - 1; c >= 0; c--)
                    if (W.colliders[c].a == object || W.colliders[c].b == object) W.colliders[c] = W.colliders[--W.colliderCount];
                free(W.groups[i]->items);
                free(W.groups[i]);
                W.groups[i] = W.groups[--W.groupCount];
                return;
            }
        return;
    }
    R36Object *o = object;
    ObjHeader *h = HEADER(o);
    if (h->destroyed) return;
    h->destroyed = true;
    W.anyDestroyed = true;
    if (o->kind_ == K_SPRITE) ((R36Sprite *)o)->active = false;
    R36StopTweens(o);
    if (W.followTarget == object) W.followTarget = NULL;
}

// Removes destroyed objects (end of the frame).
static void Sweep(void) {
    if (!W.anyDestroyed) return;
    W.anyDestroyed = false;
    for (int g = 0; g < W.groupCount; g++) {
        R36Group *gr = W.groups[g];
        int n = 0;
        for (int i = 0; i < gr->count; i++)
            if (!HEADER(gr->items[i])->destroyed) gr->items[n++] = gr->items[i];
        gr->count = n;
    }
    for (int c = W.colliderCount - 1; c >= 0; c--) {
        void *a = W.colliders[c].a, *b = W.colliders[c].b;
        bool dead = (!IsGroup(a) && HEADER(a)->destroyed) || (!IsGroup(b) && HEADER(b)->destroyed);
        if (dead) W.colliders[c] = W.colliders[--W.colliderCount];
    }
    int n = 0;
    for (int i = 0; i < W.objCount; i++) {
        if (HEADER(W.objs[i])->destroyed) FreeObject(W.objs[i]);
        else W.objs[n++] = W.objs[i];
    }
    W.objCount = n;
}

long R36InternalWorldGeneration(void) { return W.generation; }

static void ClearWorld(void) {
    W.generation++;
    for (int i = 0; i < W.objCount; i++) FreeObject(W.objs[i]);
    W.objCount = 0;
    for (int i = 0; i < W.groupCount; i++) {
        free(W.groups[i]->items);
        free(W.groups[i]);
    }
    W.groupCount = 0;
    W.colliderCount = 0;
    for (int i = 0; i < W.tweenCount; i++) free(W.tweens[i]);
    W.tweenCount = 0;
    for (int i = 0; i < W.timerCount; i++) free(W.timers[i]);
    W.timerCount = 0;
    W.anyDestroyed = false;
    W.sceneryFullLogged = false;
    TilemapsClear();
}

// ------------------------------------------------------------------------------------------------ scenes

void R36StartScene(const R36Scene *s, void *data) {
    W.pendingScene = s;
    W.pendingData = data;
    W.scenePending = true;
}

void R36RestartScene(void) { R36StartScene(W.scene, W.sceneData); }
const R36Scene *R36CurrentScene(void) { return W.scene; }
void *R36SceneData(void) { return W.sceneData; }
void R36Pause(bool p) { W.paused = p; }
bool R36Paused(void) { return W.paused; }
void R36SetFixedStep(float seconds) { W.fixedStep = seconds > 0 ? seconds : 0; }

// ------------------------------------------------------------------------------------------------ sprites


R36Sprite *R36AddSprite(float x, float y, const char *sheet) {
    SpriteImpl *s = World2DNewObject(K_SPRITE, sizeof(SpriteImpl));
    s->pub.x = x;
    s->pub.y = y;
    s->pub.originX = s->pub.originY = 0.5f;
    s->pub.active = true;
    s->anim = -1;
    s->sheet = W2FindSheet(sheet);
    if (s->sheet < 0 && sheet) R36Log("2d: R36AddSprite: no sheet '%s' (load it first)", sheet);
    s->pub.body.allowGravity = true;
    return &s->pub;
}

void R36SetSheet(R36Sprite *sp, const char *sheet) {
    SpriteImpl *s = (SpriteImpl *)sp;
    int i = W2FindSheet(sheet);
    if (i < 0) R36Log("2d: R36SetSheet: no sheet '%s'", sheet ? sheet : "(null)");
    else s->sheet = i;
}

void R36Play(R36Sprite *sp, const char *key) {
    SpriteImpl *s = (SpriteImpl *)sp;
    if (s->actor) {
        s->actor->play(s, key);
        return;
    }
    int a = W2FindAnim(key);
    if (a < 0) {
        R36Log("2d: R36Play: no animation '%s'", key ? key : "(null)");
        return;
    }
    if (a == s->anim && !s->animDone) return;
    s->anim = a;
    s->animTime = 0;
    s->animDone = false;
    s->sheet = W.anims[a].sheet;
    sp->anim = W.anims[a].key;
    sp->frame = W.anims[a].frames[0];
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
    if (s->actor) {
        s->actor->update(s, dt);
        return;
    }
    if (s->anim < 0 || s->animDone) return;
    const Anim *a = &W.anims[s->anim];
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
    W.groups = W2Grow(W.groups, W.groupCount, &W.groupCap, sizeof(R36Group *));
    W.groups[W.groupCount++] = g;
    return g;
}

void R36GroupAdd(R36Group *g, R36Sprite *s) {
    if (!g || !s) return;
    for (int i = 0; i < g->count; i++)
        if (g->items[i] == s) return;
    g->items = W2Grow(g->items, g->count, &g->cap, sizeof(R36Sprite *));
    g->items[g->count++] = s;
}

int R36GroupCount(const R36Group *g) { return g ? g->count : 0; }
R36Sprite *R36GroupGet(const R36Group *g, int i) { return g && i >= 0 && i < g->count ? g->items[i] : NULL; }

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
    e->sheet = c.sheet ? W2FindSheet(c.sheet) : -1;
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
    if (c->randomFrame && e->sheet >= 0) p->frame = GetRandomValue(0, W.sheets[e->sheet].frames - 1);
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
    W2StepPhysics(h);
    W2StepTweens(h);
    W2StepTimers(h);
}

void R36World2DBeginFrame(void) {
    if (W.scenePending) {
        W.scenePending = false;
        ClearWorld();
        W2ResetCamera();
        W.gravity = (Vector2){0, 0};
        W.worldBounds = (Rectangle){0};
        W.paused = false;
        W.scene = W.pendingScene;
        W.sceneData = W.pendingData;
        if (W.scene && W.scene->create) W.scene->create();
    }
}

void R36World2DUpdate(float dt) {
    W.frameNo++;
    if (W.scene && W.scene->update) W.scene->update(dt);
    if (W.fixedStep > 0) {
        W.stepCarry += dt;
        int n = 0;
        while (W.stepCarry >= W.fixedStep && n++ < 8) {
            Step(W.fixedStep);
            W.stepCarry -= W.fixedStep;
        }
        if (W.stepCarry > W.fixedStep) W.stepCarry = 0;   // far behind: drop time rather than spiral
    } else {
        Step(dt);
    }
    for (int i = 0; i < W.objCount; i++) {
        R36Object *o = W.objs[i];
        if (HEADER(o)->destroyed || (W.paused && !o->ignorePause)) continue;
        if (o->kind_ == K_SPRITE) UpdateAnim((SpriteImpl *)o, dt);
        else if (o->kind_ == K_EMITTER) UpdateEmitter((EmitterImpl *)o, dt);
    }
    W2StepCamera(dt);
    Sweep();
    if (!IsWindowReady()) return;   // no window (tests): nothing to prepare for drawing
    for (int i = 0; i < W.objCount; i++)
        if (W.objs[i]->kind_ == K_TEXT && ((TextImpl *)W.objs[i])->dirty) W2RenderText((TextImpl *)W.objs[i]);
    W2PrepareLayers();
}

// Frees everything the 2D layer holds (objects, groups, colliders, tweens, timers, maps, sheets, fonts, atlas pages,
// text pictures) and returns to a fresh start, as before the first scene. GPU resources are freed only while a window
// exists (without one there are none). R36Run calls it when the game ends; tests call it to start from an empty layer.
void R36World2DReset(void) {
    ClearWorld();   // objects (and their pictures), groups, tweens, timers, maps
    bool gpu = IsWindowReady();
    for (int i = 0; i < W.sheetCount; i++)
        if (gpu && W.sheets[i].texture.id) UnloadTexture(W.sheets[i].texture);
    for (int i = 0; i < W.animCount; i++) free(W.anims[i].frames);
    for (int i = 0; i < W.fontCount; i++)
        if (gpu && W.fonts[i].font.texture.id) UnloadFont(W.fonts[i].font);
    for (int i = 0; i < MAX_PAGES; i++)
        if (gpu && W.pages[i].id) UnloadRenderTexture(W.pages[i]);
    if (gpu && W.scratch.id) UnloadRenderTexture(W.scratch);
    free(W.sheets);
    free(W.anims);
    free(W.fonts);
    free(W.objs);
    free(W.groups);
    free(W.colliders);
    free(W.tweens);
    free(W.timers);
    free(W.sorted);
    TilemapsReset();
    long generation = W.generation;
    W = (struct World2D)W2D_DEFAULTS;
    W.generation = generation + 1;   // anything keyed on it (the keyboard, lights) sees a new world
}

bool R36World2DActive(void) { return W.objCount > 0 || W.scene != NULL; }
