// render2d.c - the 2D layer: the renderer: solid pass, blended pass.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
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

// ------------------------------------------------------------------------------------------------ drawing


static void SetBlend(R36BlendMode m) {
    if (m == W.currentBlend) return;
    W.currentBlend = m;
    rlDrawRenderBatchActive();
    if (m == R36_BLEND_ADD) {
        rlSetBlendFactors(RL_ONE, RL_ONE, RL_FUNC_ADD);
        rlSetBlendMode(RL_BLEND_CUSTOM);
    } else {
        rlSetBlendMode(RL_BLEND_ALPHA_PREMULTIPLY);
    }
}

// How much of a quad's bounding box is in the view, 0 (nothing: no need to draw it) to 1.
float R36InternalInView(const Vector2 *p, float viewW, float viewH) {
    float x0 = p[0].x, x1 = x0, y0 = p[0].y, y1 = y0;
    for (int i = 1; i < 4; i++) {
        x0 = fminf(x0, p[i].x), x1 = fmaxf(x1, p[i].x);
        y0 = fminf(y0, p[i].y), y1 = fmaxf(y1, p[i].y);
    }
    float w = fminf(x1, viewW) - fmaxf(x0, 0), h = fminf(y1, viewH) - fmaxf(y0, 0);
    return w > 0 && h > 0 ? (w / (x1 - x0)) * (h / (y1 - y0)) : 0;
}

// A quad with a texture coordinate per corner (uv[i] for p[i]): corners in screen pixels (top-left, bottom-left,
// bottom-right, top-right). Turned tiles need this: a diagonal flip is not a rectangle of the texture.
void W2QuadUV(unsigned tex, const Vector2 *p, const Vector2 *uv, float z, Color c) {
    rlSetTexture(tex);
    rlBegin(RL_QUADS);
    rlColor4ub(c.r, c.g, c.b, c.a);
    rlNormal3f(0, 0, 1);
    for (int i = 0; i < 4; i++) {
        rlTexCoord2f(uv[i].x, uv[i].y);
        rlVertex3f(p[i].x, p[i].y, z);
    }
    rlEnd();
    // area for the stats (parallelogram; about what is in the view, when it is partly outside)
    W.drawnArea += fabsf((p[3].x - p[0].x) * (p[1].y - p[0].y) - (p[3].y - p[0].y) * (p[1].x - p[0].x)) * R36InternalInView(p, ViewW(), ViewH());
}

// The same with one rectangle of the texture (u0, v0 at the top-left, u1, v1 at the bottom-right).
void W2Quad(unsigned tex, const Vector2 *p, float u0, float v0, float u1, float v1, float z, Color c) {
    const Vector2 uv[4] = {{u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}};
    W2QuadUV(tex, p, uv, z, c);
}

void W2RectQuad(unsigned tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float z, Color c) {
    Vector2 p[4] = {{x, y}, {x, y + h}, {x + w, y + h}, {x + w, y}};
    W2Quad(tex, p, u0, v0, u1, v1, z, c);
}

// A transformed quad of size w x h whose point (ox, oy) inside it is at world (x, y). Outside the view it costs
// nothing, not even a change of blend mode.
static void ObjectQuad(const R36Object *o, unsigned tex, float w, float h, float u0, float v0, float u1, float v1, float z,
                       Color c, float x, float y, float angle) {
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zm = W.cam.zoom > 0 ? W.cam.zoom : 1;
    float ox = o->originX * w, oy = o->originY * h;
    Vector2 corners[4] = {{-ox, -oy}, {-ox, h - oy}, {w - ox, h - oy}, {w - ox, -oy}};
    float s = sinf(angle * DEG2RAD), co = cosf(angle * DEG2RAD);
    Vector2 p[4];
    for (int i = 0; i < 4; i++) {
        float cx = corners[i].x, cy = corners[i].y;
        float rx = angle != 0 ? cx * co - cy * s : cx, ry = angle != 0 ? cx * s + cy * co : cy;
        p[i] = (Vector2){(x + rx) * zm + off.x, (y + ry) * zm + off.y};
    }
    if (R36InternalInView(p, ViewW(), ViewH()) <= 0) return;
    SetBlend(o->blend);
    W2Quad(tex, p, u0, v0, u1, v1, z, c);
}

static void DrawSprite(const SpriteImpl *s, float z) {
    if (s->sheet < 0) return;
    const R36Sprite *sp = &s->pub;
    const Sheet *sh = &W.sheets[s->sheet];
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
    if (!c->tiles || !W2PieceRange(o, c, 0, &x0, &x1, &y0, &y1)) return;
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zm = W.cam.zoom > 0 ? W.cam.zoom : 1, cs = LAYER_CELL * zm, k = 1.0f / PAGE_SIZE;
    Color col = Premul(o->tint, o->alpha);
    for (int ty = y0; ty <= y1; ty++)
        for (int tx = x0; tx <= x1; tx++) {
            const LayerTile *t = &c->tiles[ty * c->nx + tx];
            if (!t->painted || t->slot < 0) continue;
            unsigned tex = W.pages[t->slot / (PAGE_SLOTS * PAGE_SLOTS)].texture.id;
            float sx, sy;
            W2SlotOrigin(t->slot, &sx, &sy);
            for (int cy = 0; cy < CELLS_PER_TILE; cy++)
                for (int cx = 0; cx < CELLS_PER_TILE; cx++) {
                    int kind = t->cell[cy * CELLS_PER_TILE + cx];
                    if (kind == 0) continue;
                    // plain background cells need no drawing on the backmost layer, while the clear colour is still theirs
                    if (kind == 3 && backmost && t->bg.r == W.cam.background.r && t->bg.g == W.cam.background.g &&
                        t->bg.b == W.cam.background.b)
                        continue;
                    if ((kind >= 2) != solid) continue;
                    float x = (o->x + tx * LAYER_TILE + cx * LAYER_CELL) * zm + off.x;
                    float y = (o->y + ty * LAYER_TILE + cy * LAYER_CELL) * zm + off.y;
                    if (x > ViewW() || y > ViewH() || x + cs < 0 || y + cs < 0) continue;
                    float u0 = (sx + cx * LAYER_CELL) * k, u1 = u0 + LAYER_CELL * k;
                    float v0 = 1 - (sy + cy * LAYER_CELL) * k, v1 = v0 - LAYER_CELL * k;   // (stored bottom-up)
                    W2RectQuad(tex, x, y, cs, cs, u0, v0, u1, v1, z, col);
                }
        }
}

// The animated tiles of a tile layer (Tiled's tile animations), drawn every frame over its cached pieces.
static void DrawAnimatedTiles(const TileLayerImpl *tl, float z) {
    const R36Tilemap *m = tl->pub.map;
    const TilemapImpl *map = (const TilemapImpl *)m;
    if (!map->animated) return;
    const R36Object *o = (const R36Object *)&tl->pub;
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
    float zm = W.cam.zoom > 0 ? W.cam.zoom : 1, tw = (float)m->tileWidth, th = (float)m->tileHeight;
    // the cells in view (a few more around, for tall, wide or turned tiles)
    int c0 = (int)floorf((-off.x / zm - o->x) / tw) - 4, c1 = (int)floorf(((ViewW() - off.x) / zm - o->x) / tw) + 1;
    int r0 = (int)floorf((-off.y / zm - o->y) / th) - 1, r1 = (int)floorf(((ViewH() - off.y) / zm - o->y) / th) + 4;
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 >= m->width) c1 = m->width - 1;
    if (r1 >= m->height) r1 = m->height - 1;
    double now = GetTime();
    Color col = Premul(o->tint, o->alpha);
    for (int r = r0; r <= r1; r++)
        for (int c = c0; c <= c1; c++) {
            unsigned gid = (unsigned)tl->gids[r * m->width + c];
            if ((gid & GID_MASK) == 0) continue;
            int local;
            const Tileset *ts = TilesetFor(map, (int)(gid & GID_MASK), &local);
            if (!ts || !ts->animated || ts->anims[local].count < 2) continue;
            W2TileQuad(ts, TileAnimFrame(ts, local, now), gid, (o->x + c * tw) * zm + off.x, (o->y + (r + 1) * th) * zm + off.y,
                       zm, z, col);
        }
}

static void DrawEmitter(const EmitterImpl *e, float z) {
    const R36EmitterConfig *c = &e->cfg;
    const Sheet *sh = e->sheet >= 0 ? &W.sheets[e->sheet] : NULL;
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

#define BLEND_DRAWING ((R36BlendMode)-2)   // W.currentBlend after a drawing: whatever comes next flushes it

void R36World2DDraw(void) {
    W.drawnArea = 0;
    W.viewArea = ViewW() * ViewH();
    rlDrawRenderBatchActive();
    ClearBackground(W.cam.background);   // colour and depth
    int n = 0;
    if (W.sortedCap < W.objCount) {
        W.sortedCap = W.objCount + 64;
        W.sorted = realloc(W.sorted, sizeof(R36Object *) * (size_t)W.sortedCap);
    }
    for (int i = 0; i < W.objCount; i++)
        if (W.objs[i]->visible && W.objs[i]->alpha > 0 && !HEADER(W.objs[i])->destroyed) W.sorted[n++] = W.objs[i];
    qsort(W.sorted, (size_t)n, sizeof(R36Object *), ByDepth);
    W.statObjects = n;
    // depth value of each object: back -0.99 .. front -0.01 (raylib's 2D projection sees z in -1..0)
#define ZOF(i) (-0.99f + 0.98f * (float)((i) + 1) / (float)(n + 1))

    // 1. solid pass
    rlEnableDepthTest();
    rlEnableDepthMask();
    rlDisableColorBlend();
    for (int i = n - 1; i >= 0; i--) {
        R36Object *o = W.sorted[i];
        if (o->blend != R36_BLEND_NORMAL || o->alpha < 1 || o->tint.a < 255) continue;
        const LayerCache *c = W2CacheOf(o);
        if (c) DrawCached(o, c, ZOF(i), true, i == 0);
    }
    rlDrawRenderBatchActive();

    // 2. blended pass
    rlEnableColorBlend();
    rlDisableDepthMask();
    W.currentBlend = (R36BlendMode)-1;
    SetBlend(R36_BLEND_NORMAL);
    for (int i = 0; i < n; i++) {
        R36Object *o = W.sorted[i];
        float z = ZOF(i);
        bool opaqueSolid = o->blend == R36_BLEND_NORMAL && o->alpha >= 1 && o->tint.a == 255;
        // (sprites, texts and particles set the blend mode when one is in the view: ObjectQuad)
        switch (o->kind_) {
            case K_SPRITE: {
                const SpriteImpl *s = (const SpriteImpl *)o;
                if (s->actor) {
                    SetBlend(o->blend);
                    s->actor->draw(s, z, 0.98f / (float)(n + 1));
                } else {
                    DrawSprite(s, z);
                }
                break;
            }
            case K_TEXT: DrawText2D((TextImpl *)o, z); break;
            case K_LAYER:
            case K_TILELAYER:
                SetBlend(o->blend);
                DrawCached(o, W2CacheOf(o), z, false, i == 0);
                if (!opaqueSolid) DrawCached(o, W2CacheOf(o), z, true, i == 0);
                if (o->kind_ == K_TILELAYER) DrawAnimatedTiles((const TileLayerImpl *)o, z);
                break;
            case K_EMITTER: DrawEmitter((EmitterImpl *)o, z); break;
            case K_DRAWING: {
                R36Drawing *d = (R36Drawing *)o;
                if (!d->draw) break;
                if (W.currentBlend != BLEND_DRAWING) rlDrawRenderBatchActive();   // (drawings in a row share one flush)
                W.currentBlend = BLEND_DRAWING;
                rlSetBlendMode(RL_BLEND_ALPHA);
                Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
                float zm = W.cam.zoom > 0 ? W.cam.zoom : 1;
                rlPushMatrix();
                rlTranslatef(off.x, off.y, z - R36InternalBatchDepth());   // raylib draws 2D at a depth of its own, -1 and up
                rlScalef(zm, zm, 1);
                rlTranslatef(o->x, o->y, 0);
                d->draw(d);
                rlPopMatrix();
                break;
            }
            default: break;
        }
    }
    rlDrawRenderBatchActive();
    rlDisableDepthTest();
    rlEnableDepthMask();
    rlSetBlendMode(RL_BLEND_ALPHA);
    W.currentBlend = R36_BLEND_NORMAL;
#undef ZOF

    // 3. on top: collision boxes, flash and fade
    if (W.showBodies) {
        Vector2 off = W2ViewOffset(1, 1);
        float zm = W.cam.zoom > 0 ? W.cam.zoom : 1;
        for (int i = 0; i < W.objCount; i++) {
            if (W.objs[i]->kind_ != K_SPRITE) continue;
            R36Sprite *s = (R36Sprite *)W.objs[i];
            if (!s->body.enabled || !Live(s)) continue;
            Rectangle b = W2BodyBox(s);
            DrawRectangleLinesEx((Rectangle){b.x * zm + off.x, b.y * zm + off.y, b.width * zm, b.height * zm}, 2,
                                 s->body.immovable ? ORANGE : LIME);
        }
    }
    if (W.flashLeft > 0) DrawRectangle(0, 0, (int)ViewW(), (int)ViewH(), Fade(W.flashColor, W.flashLeft / fmaxf(W.flashTime, 0.001f)));
    float fade = W.fadeDir > 0 ? 1 - W.fadeLeft / W.fadeTime : W.fadeDir < 0 ? W.fadeLeft / W.fadeTime : W.fadedOut ? 1 : 0;
    if (fade > 0) DrawRectangle(0, 0, (int)ViewW(), (int)ViewH(), Fade(W.fadeColor, fminf(fade, 1)));
    W.statScreens = W.viewArea > 0 ? W.drawnArea / W.viewArea : 0;
}

int R36InternalObjectCount(void) {   // live objects (tests: nothing leaks)
    int n = 0;
    for (int i = 0; i < W.objCount; i++) n += !HEADER(W.objs[i])->destroyed;
    return n;
}

void R36World2DStats(float *screens, int *objects) {
    *screens = (float)W.statScreens;
    *objects = W.statObjects;
}
