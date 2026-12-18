// arcade.c - the arcade physics kernel (arcade.h).
#include "arcade.h"

#include <math.h>

ArcadeBox ArcadeBoxOf(const ArcadeBody *b) { return (ArcadeBox){b->x + b->ox, b->y + b->oy, b->w, b->h}; }

bool ArcadeAtRest(const ArcadeBody *b) { return b->immovable && b->vx == 0 && b->vy == 0 && b->ax == 0 && b->ay == 0; }

static float Approach(float v, float target, float amount) {
    if (v < target) return fminf(v + amount, target);
    return fmaxf(v - amount, target);
}

void ArcadeIntegrate(ArcadeBody *b, float gx, float gy, float h) {
    b->vx += (b->ax + gx) * h;
    b->vy += (b->ay + gy) * h;
    if (b->ax == 0 && b->dragX > 0) b->vx = Approach(b->vx, 0, b->dragX * h);
    if (b->ay == 0 && b->dragY > 0) b->vy = Approach(b->vy, 0, b->dragY * h);
    if (b->maxVx > 0) b->vx = fminf(fmaxf(b->vx, -b->maxVx), b->maxVx);
    if (b->maxVy > 0) b->vy = fminf(fmaxf(b->vy, -b->maxVy), b->maxVy);
}

ArcadeSide ArcadeCollideTiles(ArcadeBody *b, const ArcadeTiles *t, bool xAxis, float delta) {
    if (delta == 0 || !t) return ARCADE_NONE;
    ArcadeBox box = ArcadeBoxOf(b);
    float tw = t->tileW, th = t->tileH, lx = t->x, ly = t->y;
    int c0 = (int)floorf((box.x - lx) / tw), c1 = (int)floorf((box.x + box.w - 0.001f - lx) / tw);
    int r0 = (int)floorf((box.y - ly) / th), r1 = (int)floorf((box.y + box.h - 0.001f - ly) / th);
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 >= t->cols) c1 = t->cols - 1;
    if (r1 >= t->rows) r1 = t->rows - 1;
    float push = 0;
    bool hit = false;
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            if (!t->solid(t->ctx, c, r)) continue;
            float tx = lx + c * tw, ty = ly + r * th, p;
            if (xAxis) p = delta > 0 ? (box.x + box.w) - tx : -((tx + tw) - box.x);
            else p = delta > 0 ? (box.y + box.h) - ty : -((ty + th) - box.y);
            if (!hit || fabsf(p) > fabsf(push)) push = p;
            hit = true;
        }
    if (!hit) return ARCADE_NONE;
    if (xAxis) {
        b->x -= push;
        b->vx = -b->vx * b->bounce;
        if (delta > 0) { b->blocked.right = true; return ARCADE_RIGHT; }
        b->blocked.left = true;
        return ARCADE_LEFT;
    }
    b->y -= push;
    b->vy = -b->vy * b->bounce;
    if (delta > 0) { b->blocked.down = true; return ARCADE_DOWN; }
    b->blocked.up = true;
    return ARCADE_UP;
}

void ArcadeKeepInBounds(ArcadeBody *b, ArcadeBox wb) {
    ArcadeBox x = ArcadeBoxOf(b);
    if (x.x < wb.x) { b->x += wb.x - x.x; b->blocked.left = true; b->vx = -b->vx * b->bounce; }
    if (x.x + x.w > wb.x + wb.w) { b->x -= x.x + x.w - wb.x - wb.w; b->blocked.right = true; b->vx = -b->vx * b->bounce; }
    if (x.y < wb.y) { b->y += wb.y - x.y; b->blocked.up = true; b->vy = -b->vy * b->bounce; }
    if (x.y + x.h > wb.y + wb.h) { b->y -= x.y + x.h - wb.y - wb.h; b->blocked.down = true; b->vy = -b->vy * b->bounce; }
}

ArcadeSide ArcadeContactSide(const ArcadeBody *a, const ArcadeBody *b) {
    ArcadeBox ra = ArcadeBoxOf(a), rb = ArcadeBoxOf(b);
    float ox = fminf(ra.x + ra.w, rb.x + rb.w) - fmaxf(ra.x, rb.x);
    float oy = fminf(ra.y + ra.h, rb.y + rb.h) - fmaxf(ra.y, rb.y);
    if (ox <= 0 || oy <= 0) return ARCADE_NONE;
    if (ox < oy) return ra.x + ra.w / 2 < rb.x + rb.w / 2 ? ARCADE_RIGHT : ARCADE_LEFT;
    return ra.y + ra.h / 2 < rb.y + rb.h / 2 ? ARCADE_DOWN : ARCADE_UP;
}

void ArcadeSeparate(ArcadeBody *a, ArcadeBody *b, ArcadeSide side) {
    if (side == ARCADE_NONE) return;
    ArcadeBox ra = ArcadeBoxOf(a), rb = ArcadeBoxOf(b);
    float ox = fminf(ra.x + ra.w, rb.x + rb.w) - fmaxf(ra.x, rb.x);
    float oy = fminf(ra.y + ra.h, rb.y + rb.h) - fmaxf(ra.y, rb.y);
    bool ia = a->immovable, ib = b->immovable;
    if (ia && ib) return;
    float shareA = ia ? 0 : ib ? 1 : 0.5f, shareB = 1 - shareA;
    float dir = (side == ARCADE_RIGHT || side == ARCADE_DOWN) ? -1 : 1;   // a moves away from b
    if (side == ARCADE_LEFT || side == ARCADE_RIGHT) {
        a->x += dir * ox * shareA;
        b->x -= dir * ox * shareB;
        float va = a->vx, vb = b->vx;
        if (!ia) a->vx = ib ? vb - va * a->bounce : (va + vb) / 2;
        if (!ib) b->vx = ia ? va - vb * b->bounce : (va + vb) / 2;
        if (side == ARCADE_RIGHT) { a->touching.right = true; b->touching.left = true; }
        else { a->touching.left = true; b->touching.right = true; }
    } else {
        a->y += dir * oy * shareA;
        b->y -= dir * oy * shareB;
        float va = a->vy, vb = b->vy;
        if (!ia) a->vy = ib ? vb - va * a->bounce : (va + vb) / 2;
        if (!ib) b->vy = ia ? va - vb * b->bounce : (va + vb) / 2;
        if (side == ARCADE_DOWN) { a->touching.down = true; b->touching.up = true; }
        else { a->touching.up = true; b->touching.down = true; }
    }
}
