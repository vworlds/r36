// scenery2d.c - the 2D layer: layers and tile layers: cached 256x256 pieces in shared atlas pages.
// (r36_2d.h; the shared state is `W` in world2d_internal.h.)
#include "world2d_internal.h"
#include "rlgl.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ------------------------------------------------------------------------------------------------ layers

// Layers and tile layers are cached as 256x256 pieces, painted when they come near the screen. The pieces are
// packed into a few big "atlas" textures, so all the scenery draws with one or two draw calls (each texture
// change costs a draw call, and those are slow on the console). A piece takes a 258x258 slot: the picture
// plus a 1-pixel border copied from its edges, so smoothed (zoomed) drawing shows no seams between pieces.
// A piece with nothing in it takes no slot.




static void CacheInit(LayerCache *c, float width, float height) {
    c->nx = (int)ceilf(width / LAYER_TILE);
    c->ny = (int)ceilf(height / LAYER_TILE);
    if (c->nx < 1) c->nx = 1;
    if (c->ny < 1) c->ny = 1;
    c->tiles = calloc((size_t)(c->nx * c->ny), sizeof(LayerTile));
    for (int i = 0; i < c->nx * c->ny; i++) c->tiles[i].slot = -1;
}

void W2CacheFree(LayerCache *c) {
    for (int i = 0; c->tiles && i < c->nx * c->ny; i++)
        if (c->tiles[i].slot >= 0) W.slotUsed[c->tiles[i].slot] = false;
    free(c->tiles);
    c->tiles = NULL;
}

static void CacheInvalidate(LayerCache *c) {
    for (int i = 0; c->tiles && i < c->nx * c->ny; i++) c->tiles[i].painted = false;
}

LayerCache *W2CacheOf(R36Object *o) {
    if (o->kind_ == K_LAYER) return &((LayerImpl *)o)->cache;
    if (o->kind_ == K_TILELAYER) return &((TileLayerImpl *)o)->cache;
    return NULL;
}

// A free slot: an unused one, else the one of the piece unseen for longest (not one on screen now).
static int AllocSlot(void) {
    for (int i = 0; i < MAX_PAGES * PAGE_SLOTS * PAGE_SLOTS; i++) {
        if (W.slotUsed[i]) continue;
        int page = i / (PAGE_SLOTS * PAGE_SLOTS);
        if (!W.pages[page].id) {
            W.pages[page] = LoadRenderTexture(PAGE_SIZE, PAGE_SIZE);
            SetTextureFilter(W.pages[page].texture, R36InternalPixelArt() ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
        }
        W.slotUsed[i] = true;
        return i;
    }
    LayerTile *oldest = NULL;
    for (int i = 0; i < W.objCount; i++) {
        LayerCache *c = W2CacheOf(W.objs[i]);
        for (int k = 0; c && k < c->nx * c->ny; k++) {
            LayerTile *t = &c->tiles[k];
            if (t->slot >= 0 && t->usedFrame < W.frameNo && (!oldest || t->usedFrame < oldest->usedFrame)) oldest = t;
        }
    }
    if (!oldest) return -1;
    int slot = oldest->slot;
    oldest->slot = -1;
    oldest->painted = false;
    return slot;
}

void W2SlotOrigin(int slot, float *x, float *y) {   // top-left of the picture inside the slot, in its page
    int i = slot % (PAGE_SLOTS * PAGE_SLOTS);
    *x = (float)((i % PAGE_SLOTS) * SLOT + 1);
    *y = (float)((i / PAGE_SLOTS) * SLOT + 1);
}

// Draws one tile of a tileset (its local index, flipped and turned as the gid says) with its bottom-left corner at
// (x, bottom), scaled by zm.
void W2TileQuad(const Tileset *ts, int local, unsigned gid, float x, float bottom, float zm, float z, Color col) {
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
    qw *= zm;
    qh *= zm;
    float qx = x, qy = bottom - qh;
    const Vector2 p[4] = {{qx, qy}, {qx, qy + qh}, {qx + qw, qy + qh}, {qx + qw, qy}};
    W2QuadUV(ts->texture.id, p, uv, z, col);
}

// The tiles of a tile layer that can touch the piece at (tx, ty): columns c0 to c1, rows r0 to r1.
static void TilesOfPiece(const TileLayerImpl *tl, int tx, int ty, int *firstCol, int *lastCol, int *firstRow, int *lastRow) {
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
    // a turned (diagonal flip) tile swaps its width and height: a wide tile becomes tall, so both ranges use the larger
    if (widest > tallest) tallest = widest; else widest = tallest;
    int c0 = (int)floorf((x0 - (widest - tw)) / tw), c1 = (int)floorf((x0 + LAYER_TILE - 1) / tw);
    int r0 = (int)floorf(y0 / th), r1 = (int)floorf((y0 + LAYER_TILE - 1 + (tallest - th)) / th);
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 >= m->width) c1 = m->width - 1;
    if (r1 >= m->height) r1 = m->height - 1;
    *firstCol = c0, *lastCol = c1, *firstRow = r0, *lastRow = r1;
}

// No tile touches the piece at (tx, ty): there is nothing to paint, and no need to paint it to find out.
bool W2PieceEmpty(const TileLayerImpl *tl, int tx, int ty) {
    int c0, c1, r0, r1;
    TilesOfPiece(tl, tx, ty, &c0, &c1, &r0, &r1);
    for (int r = r0; r <= r1; r++)
        for (int col = c0; col <= c1; col++)
            if ((unsigned)tl->gids[r * tl->pub.map->width + col] & GID_MASK) return false;
    return true;
}

// Paints the tiles of a tile layer that touch the piece at (tx, ty), in the piece's coordinates.
static void PaintTiles(const TileLayerImpl *tl, int tx, int ty) {
    const R36Tilemap *m = tl->pub.map;
    const TilemapImpl *map = (const TilemapImpl *)m;
    float tw = (float)m->tileWidth, th = (float)m->tileHeight, x0 = (float)tx * LAYER_TILE, y0 = (float)ty * LAYER_TILE;
    int c0, c1, r0, r1;
    TilesOfPiece(tl, tx, ty, &c0, &c1, &r0, &r1);
    for (int r = r0; r <= r1; r++)
        for (int col = c0; col <= c1; col++) {
            unsigned gid = (unsigned)tl->gids[r * m->width + col];
            if ((gid & GID_MASK) == 0) continue;
            int local;
            const Tileset *ts = TilesetFor(map, (int)(gid & GID_MASK), &local);
            if (!ts) continue;
            if (ts->animated && ts->anims[local].count > 1) continue;   // drawn every frame (W2DrawAnimatedTiles)
            W2TileQuad(ts, local, gid, col * tw - x0, (r + 1) * th - y0, 1, 0, WHITE);
        }
}

// What a cell of a painted piece is (LayerTile.cell), from its RGBA pixels, `stride` bytes from row to row. Whole pixels at
// a time: this looks at 65536 of them for every piece, and byte by byte it took the console about 1 ms.
unsigned char W2CellKind(const unsigned char *px, int stride, Color bg) {
    const unsigned char alphaOnly[4] = {0, 0, 0, 255}, solidBg[4] = {bg.r, bg.g, bg.b, 255};
    unsigned alpha, back, all = ~0u, some = 0, other = 0;   // bits in every pixel, in any, and different from the background
    memcpy(&alpha, alphaOnly, 4);
    memcpy(&back, solidBg, 4);
    for (int y = 0; y < LAYER_CELL; y++, px += stride) {
        unsigned row[LAYER_CELL];
        memcpy(row, px, sizeof row);
        for (int x = 0; x < LAYER_CELL; x++) {
            all &= row[x];
            some |= row[x];
            other |= row[x] ^ back;
        }
    }
    if ((some & alpha) == 0) return 0;
    if (other == 0) return 3;
    return (all & alpha) == alpha ? 2 : 1;
}

static void PaintPiece(R36Object *o, LayerCache *c, int tx, int ty) {
    LayerTile *t = &c->tiles[ty * c->nx + tx];
    if (!W.scratch.id) W.scratch = LoadRenderTexture(LAYER_TILE, LAYER_TILE);
    BeginTextureMode(W.scratch);
    // Cleared by drawing, not glClear: Intel's driver (Mesa iris) skips a glClear of a texture that was cleared,
    // drawn and read back before, leaving ghosts of the previous piece.
    rlDisableColorBlend();
    DrawRectangle(0, 0, LAYER_TILE, LAYER_TILE, BLANK);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    if (o->kind_ == K_LAYER) {   // raylib drawing (straight alpha) made premultiplied
        LayerImpl *l = (LayerImpl *)o;
        W2PremultipliedPaint();
        Camera2D cam2 = {0};
        cam2.target = (Vector2){(float)tx * LAYER_TILE, (float)ty * LAYER_TILE};
        cam2.zoom = 1;
        BeginMode2D(cam2);
        W.paintArea = (Rectangle){(float)tx * LAYER_TILE, (float)ty * LAYER_TILE, LAYER_TILE, LAYER_TILE};
        W.painting = true;
        if (l->paint) l->paint(&l->pub);
        W.painting = false;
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
    Color bg = W.cam.background;
    t->bg = bg;
    bool any = false;
    for (int cy = 0; cy < CELLS_PER_TILE; cy++)
        for (int cx = 0; cx < CELLS_PER_TILE; cx++) {
            // (its top row is the last one in memory: rows go up from the cell's bottom one)
            const unsigned char *bottom = px + ((LAYER_TILE - (cy + 1) * LAYER_CELL) * LAYER_TILE + cx * LAYER_CELL) * 4;
            unsigned char k = W2CellKind(bottom, LAYER_TILE * 4, bg);
            t->cell[cy * CELLS_PER_TILE + cx] = k;
            any |= k != 0;
        }
    free(px);
    t->painted = true;
    if (!any) {   // nothing there: no slot needed
        if (t->slot >= 0) W.slotUsed[t->slot] = false;
        t->slot = -1;
        return;
    }
    if (t->slot < 0) t->slot = AllocSlot();
    if (t->slot < 0) {
        if (!W.sceneryFullLogged) R36Log("2d: too much scenery on screen at once (more than %d pieces of 256x256)", MAX_LAYER_TILES);
        W.sceneryFullLogged = true;
        t->painted = false;
        return;
    }
    // copy it into its slot, exactly (no blending), with the 1-pixel border
    float x, y, h = 0.5f / LAYER_TILE;
    W2SlotOrigin(t->slot, &x, &y);
    BeginTextureMode(W.pages[t->slot / (PAGE_SLOTS * PAGE_SLOTS)]);
    rlDisableColorBlend();
    unsigned id = W.scratch.texture.id;
    W2RectQuad(id, x, y, LAYER_TILE, LAYER_TILE, 0, 1, 1, 0, 0, WHITE);
    W2RectQuad(id, x - 1, y, 1, LAYER_TILE, h, 1, h, 0, 0, WHITE);                       // left
    W2RectQuad(id, x + LAYER_TILE, y, 1, LAYER_TILE, 1 - h, 1, 1 - h, 0, 0, WHITE);      // right
    W2RectQuad(id, x, y - 1, LAYER_TILE, 1, 0, 1 - h, 1, 1 - h, 0, WHITE);               // top
    W2RectQuad(id, x, y + LAYER_TILE, LAYER_TILE, 1, 0, h, 1, h, 0, WHITE);              // bottom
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

Rectangle R36PaintArea(void) { return W.painting ? W.paintArea : (Rectangle){-1e9f, -1e9f, 2e9f, 2e9f}; }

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
bool W2PieceRange(const R36Object *o, const LayerCache *c, int margin, int *x0, int *x1, int *y0, int *y1) {
    float z = W.cam.zoom > 0 ? W.cam.zoom : 1;
    Vector2 off = W2ViewOffset(o->scrollFactorX, o->scrollFactorY);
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

// Paints a piece that needs it. Returns whether that took painting: an empty piece of a tile layer costs nothing.
static bool PreparePiece(R36Object *o, LayerCache *c, int tx, int ty) {
    LayerTile *t = &c->tiles[ty * c->nx + tx];
    if (t->painted) return false;
    if (o->kind_ == K_TILELAYER && W2PieceEmpty((const TileLayerImpl *)o, tx, ty)) {
        if (t->slot >= 0) W.slotUsed[t->slot] = false;
        t->slot = -1;
        memset(t->cell, 0, sizeof t->cell);
        t->painted = true;
        return false;
    }
    PaintPiece(o, c, tx, ty);
    return true;
}

// Paints the pieces on screen now, and one more near the screen (so scrolling finds them ready). One piece takes the
// console about 5 ms, about half of it waiting for the GPU to give its pixels back: two in a frame make it late, which
// shows as stutter while the camera moves. A frame with one to paint on screen still paints one ahead: a game may
// repaint something in every frame, and whole columns of scenery would then be painted in the frame they appear.
void W2PrepareLayers(void) {
    int painted = 0;
    for (int i = 0; i < W.objCount; i++) {
        R36Object *o = W.objs[i];
        LayerCache *c = W2CacheOf(o);
        if (!c || !c->tiles || !o->visible || HEADER(o)->destroyed) continue;
        int x0, x1, y0, y1;
        if (!W2PieceRange(o, c, 0, &x0, &x1, &y0, &y1)) continue;
        for (int ty = y0; ty <= y1; ty++)
            for (int tx = x0; tx <= x1; tx++) {
                c->tiles[ty * c->nx + tx].usedFrame = W.frameNo;
                painted += PreparePiece(o, c, tx, ty);
            }
    }
    bool ahead = painted < 2;   // may one be painted ahead in this frame?
    for (int i = 0; i < W.objCount && ahead; i++) {
        R36Object *o = W.objs[i];
        LayerCache *c = W2CacheOf(o);
        if (!c || !c->tiles || !o->visible || HEADER(o)->destroyed) continue;
        int x0, x1, y0, y1;
        if (!W2PieceRange(o, c, 1, &x0, &x1, &y0, &y1)) continue;
        for (int ty = y0; ty <= y1 && ahead; ty++)
            for (int tx = x0; tx <= x1 && ahead; tx++) {
                LayerTile *t = &c->tiles[ty * c->nx + tx];
                if (t->painted) continue;
                t->usedFrame = W.frameNo;
                if (PreparePiece(o, c, tx, ty)) ahead = false;
            }
    }
}
