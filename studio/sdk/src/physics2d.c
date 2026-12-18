// physics2d.c - the 2D layer: arcade physics: bodies, colliders, overlaps, tile collisions.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void R36SetGravity(float x, float y) { W.gravity = (Vector2){x, y}; }
void R36SetWorldBounds(float x, float y, float width, float height) { W.worldBounds = (Rectangle){x, y, width, height}; }
void R36ShowBodies(bool show) { W.showBodies = show; }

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
Rectangle W2BodyBox(const R36Sprite *sp) {
    const SpriteImpl *s = (const SpriteImpl *)sp;
    float w = FrameW(s) * fabsf(sp->scaleX), h = FrameH(s) * fabsf(sp->scaleY);
    if (s->sheet < 0) w = sp->body.width, h = sp->body.height;
    return (Rectangle){sp->x - sp->originX * w + sp->body.offsetX, sp->y - sp->originY * h + sp->body.offsetY,
                       sp->body.width, sp->body.height};
}

static Rectangle DisplayBox(const R36Sprite *sp) {
    if (sp->body.enabled) return W2BodyBox(sp);
    float w = R36Width(sp), h = R36Height(sp);
    return (Rectangle){sp->x - sp->originX * w, sp->y - sp->originY * h, w, h};
}

bool R36Overlaps(const R36Sprite *a, const R36Sprite *b) {
    if (!a || !b || !a->active || !b->active) return false;
    return CheckCollisionRecs(DisplayBox(a), DisplayBox(b));
}

void R36AddCollider(void *a, void *b, R36HitFn onHit) {
    if (!a || !b) return;
    W.colliders = W2Grow(W.colliders, W.colliderCount, &W.colliderCap, sizeof(Collider));
    W.colliders[W.colliderCount++] = (Collider){a, b, onHit, false, false};
}

void R36AddOverlap(void *a, void *b, R36HitFn onHit) {
    if (!a || !b) return;
    W.colliders = W2Grow(W.colliders, W.colliderCount, &W.colliderCap, sizeof(Collider));
    W.colliders[W.colliderCount++] = (Collider){a, b, onHit, true, false};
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
    Rectangle b = W2BodyBox(sp);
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
    for (int c = 0; c < W.colliderCount; c++) {
        Collider *k = &W.colliders[c];
        if (k->overlapOnly) continue;
        if (IsTileLayer(k->b) && SideHas(k->a, sp)) CollideTilesAxis(sp, (TileLayerImpl *)k->b, xAxis, delta, k->fn);
        else if (IsTileLayer(k->a) && SideHas(k->b, sp)) CollideTilesAxis(sp, (TileLayerImpl *)k->a, xAxis, delta, k->fn);
    }
}

static void KeepInBounds(R36Sprite *sp) {
    Rectangle wb = W.worldBounds.width > 0 ? W.worldBounds : (Rectangle){0, 0, ViewW(), ViewH()};
    Rectangle b = W2BodyBox(sp);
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
    Rectangle ra = W2BodyBox(a), rb = W2BodyBox(b);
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
    Collider k = W.colliders[c];
    void *layerSide = IsTileLayer(k.a) ? k.a : k.b, *other = layerSide == k.a ? k.b : k.a;
    if (IsTileLayer(other)) {
        if (!W.colliders[c].warned) R36Log("2d: a collider between two tile layers does nothing: put a sprite on one side");
        W.colliders[c].warned = true;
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
            if (c >= W.colliderCount || W.colliders[c].a != k.a || W.colliders[c].b != k.b || W.colliders[c].fn != k.fn) return;
        } else if (!sp->body.enabled && !W.colliders[c].warned) {
            R36Log("2d: a collider with a tile layer needs a body on the sprite (R36EnableBody): it does nothing without");
            W.colliders[c].warned = true;
        }
    }
}

void W2StepPhysics(float h) {
    bool any = false;
    for (int i = 0; i < W.objCount && !any; i++)
        any = W.objs[i]->kind_ == K_SPRITE && ((R36Sprite *)W.objs[i])->body.enabled;
    if (!any && W.colliderCount == 0) return;   // games that only draw pay nothing
    for (int i = 0; i < W.objCount; i++) {
        if (W.objs[i]->kind_ != K_SPRITE) continue;
        R36Sprite *s = (R36Sprite *)W.objs[i];
        R36Body *b = &s->body;
        if (!b->enabled || !Live(s) || (W.paused && !s->ignorePause)) continue;
        memset(&b->blocked, 0, sizeof b->blocked);
        memset(&b->touching, 0, sizeof b->touching);
        if (b->immovable && b->vx == 0 && b->vy == 0 && b->ax == 0 && b->ay == 0) continue;
        float gx = b->allowGravity && !b->immovable ? W.gravity.x : 0, gy = b->allowGravity && !b->immovable ? W.gravity.y : 0;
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
    for (int c = 0; c < W.colliderCount; c++) {
        Collider k = W.colliders[c];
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
                } else if (a->body.enabled && b->body.enabled && CheckCollisionRecs(W2BodyBox(a), W2BodyBox(b))) {
                    Separate(a, b);
                    hit = true;
                }
                if (!hit || !k.fn) continue;
                k.fn(a, b);
                gone = c >= W.colliderCount || W.colliders[c].a != k.a || W.colliders[c].b != k.b || W.colliders[c].fn != k.fn;
            }
        if (gone) c--;   // another collider took this place in the list
    }
    for (int i = 0; i < W.objCount; i++)
        if (W.objs[i]->kind_ == K_SPRITE) {
            R36Body *b = &((R36Sprite *)W.objs[i])->body;
            b->onFloor = b->blocked.down || b->touching.down;
        }
}
