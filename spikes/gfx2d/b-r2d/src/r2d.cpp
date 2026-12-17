// r2d.cpp - see r2d.h.
#include "r2d.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "rlgl.h"

namespace r2d {

static const int TILE = 256, CELL = 64, CELLS = TILE / CELL;

static Color Col(unsigned rgb, float a) {
    return Color{(unsigned char)(rgb >> 16), (unsigned char)(rgb >> 8), (unsigned char)rgb, (unsigned char)(a * 255)};
}

// Shapes and text are drawn into textures with premultiplied alpha (correct see-through edges once cached).
static void BeginPremultipliedTarget() {
    rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD,
                              RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
}

// A textured quad at depth z (rlgl batches consecutive quads of the same texture into one draw call).
static void Quad(unsigned tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float z,
                 Color c) {
    rlSetTexture(tex);
    rlBegin(RL_QUADS);
    rlColor4ub(c.r, c.g, c.b, c.a);
    rlNormal3f(0, 0, 1);
    rlTexCoord2f(u0, v0); rlVertex3f(x, y, z);
    rlTexCoord2f(u0, v1); rlVertex3f(x, y + h, z);
    rlTexCoord2f(u1, v1); rlVertex3f(x + w, y + h, z);
    rlTexCoord2f(u1, v0); rlVertex3f(x + w, y, z);
    rlEnd();
}

// ---- Layer
void Layer::Rect(float x, float y, float w, float h, unsigned rgb, float a) { shapes.push_back({'r', {x, y, w, h}, Col(rgb, a)}); }
void Layer::Circle(float x, float y, float r, unsigned rgb, float a) { shapes.push_back({'c', {x, y, r}, Col(rgb, a)}); }
void Layer::Triangle(float x1, float y1, float x2, float y2, float x3, float y3, unsigned rgb, float a) {
    shapes.push_back({'t', {x1, y1, x2, y2, x3, y3}, Col(rgb, a)});
}
void Layer::RoundRect(float x, float y, float w, float h, float r, unsigned rgb, float a) {
    shapes.push_back({'o', {x, y, w, h, r}, Col(rgb, a)});
}
void Layer::RoundRectLines(float x, float y, float w, float h, float r, float th, unsigned rgb, float a) {
    shapes.push_back({'l', {x, y, w, h, r, th}, Col(rgb, a)});
}

static void DrawShape(const Shape &s) {
    const float *v = s.v;
    switch (s.kind) {
        case 'r': DrawRectangleRec({v[0], v[1], v[2], v[3]}, s.color); break;
        case 'c': DrawCircleV({v[0], v[1]}, v[2], s.color); break;
        case 't': DrawTriangle({v[0], v[1]}, {v[4], v[5]}, {v[2], v[3]}, s.color); break;
        case 'o': DrawRectangleRounded({v[0], v[1], v[2], v[3]}, 2 * v[4] / fminf(v[2], v[3]), 6, s.color); break;
        case 'l': DrawRectangleRoundedLinesEx({v[0], v[1], v[2], v[3]}, 2 * v[4] / fminf(v[2], v[3]), 6, v[5], s.color); break;
    }
}

static void ShapeBounds(const Shape &s, float *x0, float *x1) {
    const float *v = s.v;
    switch (s.kind) {
        case 'c': *x0 = v[0] - v[2]; *x1 = v[0] + v[2]; break;
        case 't': *x0 = fminf(v[0], fminf(v[2], v[4])); *x1 = fmaxf(v[0], fmaxf(v[2], v[4])); break;
        case 'l': *x0 = v[0] - v[5]; *x1 = v[0] + v[2] + v[5]; break;
        default: *x0 = v[0]; *x1 = v[0] + v[2]; break;
    }
}

void Layer::Bake() {
    nx = (int)ceilf(w / TILE);
    ny = (int)ceilf(h / TILE);
    tiles.resize(nx * ny);
    for (int ty = 0; ty < ny; ty++)
        for (int tx = 0; tx < nx; tx++) {
            Tile &t = tiles[ty * nx + tx];
            t.rt = LoadRenderTexture(TILE, TILE);
            SetTextureFilter(t.rt.texture, TEXTURE_FILTER_BILINEAR);
            BeginTextureMode(t.rt);
            ClearBackground(BLANK);
            BeginPremultipliedTarget();
            Camera2D cam = {};
            cam.target = {(float)tx * TILE, (float)ty * TILE};
            cam.zoom = 1;
            BeginMode2D(cam);
            for (const Shape &s : shapes) {
                float x0, x1;
                ShapeBounds(s, &x0, &x1);
                if (x1 >= tx * TILE - 2 && x0 <= (tx + 1) * TILE + 2) DrawShape(s);
            }
            EndMode2D();
            EndBlendMode();
            EndTextureMode();
            // class each 64x64 cell by its alpha (the texture is stored bottom-up)
            Image img = LoadImageFromTexture(t.rt.texture);
            ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            const unsigned char *px = (const unsigned char *)img.data;
            for (int cy = 0; cy < CELLS; cy++)
                for (int cx = 0; cx < CELLS; cx++) {
                    int lo = 255, hi = 0;
                    for (int y = 0; y < CELL; y++) {
                        int row = TILE - 1 - (cy * CELL + y);
                        for (int x = 0; x < CELL; x++) {
                            int a = px[(row * TILE + cx * CELL + x) * 4 + 3];
                            lo = std::min(lo, a);
                            hi = std::max(hi, a);
                        }
                    }
                    t.cell[cy * CELLS + cx] = hi == 0 ? 0 : lo == 255 ? 2 : 1;
                }
            UnloadImage(img);
        }
    shapes.clear();
}

int Layer::Count(int kind) const {
    int n = 0;
    for (const Tile &t : tiles)
        for (unsigned char c : t.cell) n += c == kind;
    return n;
}

void Layer::DrawCells(float camX, bool solid) {
    float ox = -floorf(camX * factor);
    int first = std::max(0, (int)floorf(-ox / TILE)), last = std::min(nx - 1, (int)floorf((-ox + scene::VIEW_W) / TILE));
    Color white = WHITE;
    for (int ty = 0; ty < ny; ty++)
        for (int tx = first; tx <= last; tx++) {
            const Tile &t = tiles[ty * nx + tx];
            for (int cy = 0; cy < CELLS; cy++)
                for (int cx = 0; cx < CELLS; cx++) {
                    int k = t.cell[cy * CELLS + cx];
                    if (k == 0 || (k == 2) != solid) continue;
                    float x = ox + tx * TILE + cx * CELL;
                    if (x > scene::VIEW_W || x + CELL < 0) continue;
                    Quad(t.rt.texture.id, x, (float)(ty * TILE + cy * CELL), CELL, CELL, cx * 0.25f, 1 - cy * 0.25f,
                         (cx + 1) * 0.25f, 1 - (cy + 1) * 0.25f, z, white);
                }
        }
}

// ---- Scene
Layer &Scene::AddLayer(float factor, float width, float height) {
    float z = -0.7f + 0.2f * (float)layers.size();   // later layers are nearer
    layers.push_back(std::make_unique<Layer>(factor, width, height, z));
    return *layers.back();
}

Sheet *Scene::LoadSheet(const char *path, int fw, int fh) {
    auto s = std::make_unique<Sheet>();
    s->tex = LoadTexture(path);
    s->fw = fw;
    s->fh = fh;
    sheets.push_back(std::move(s));
    return sheets.back().get();
}

Sprite *Scene::AddSprite(Sheet *sheet, float x, float y) {
    auto s = std::make_unique<Sprite>();
    s->sheet = sheet;
    s->x = x;
    s->y = y;
    sprites.push_back(std::move(s));
    std::stable_sort(sprites.begin(), sprites.end(), [](auto &a, auto &b) { return a->sheet < b->sheet; });
    return sprites.back().get();
}

Tiles &Scene::AddTiles(const char *path, int size) {
    tiles.tex = LoadTexture(path);
    tiles.size = size;
    return tiles;
}

Text *Scene::AddText(const std::string &text, float x, float y, TextStyle style, bool hud) {
    auto t = std::make_unique<Text>();
    t->text = text;
    t->x = x;
    t->y = y;
    t->style = style;
    t->hud = hud;
    texts.push_back(std::move(t));
    return texts.back().get();
}

void Scene::RenderText(Text &t) {
    float o = t.style.outlineWidth;
    Vector2 m = MeasureTextEx(font, t.text.c_str(), t.style.size, 1);
    int w = (int)ceilf(m.x + 2 * o + 2), h = (int)ceilf(m.y + 2 * o + 2);
    if (t.rt.id == 0 || t.rt.texture.width < w || t.rt.texture.height < h) {
        if (t.rt.id) UnloadRenderTexture(t.rt);
        t.rt = LoadRenderTexture(w, h);
        SetTextureFilter(t.rt.texture, TEXTURE_FILTER_BILINEAR);
    }
    BeginTextureMode(t.rt);
    ClearBackground(BLANK);
    BeginPremultipliedTarget();
    for (float dx = -o; dx <= o; dx += o)
        for (float dy = -o; dy <= o; dy += o)
            if (dx != 0 || dy != 0) DrawTextEx(font, t.text.c_str(), {o + 1 + dx, o + 1 + dy}, t.style.size, 1, t.style.outline);
    DrawTextEx(font, t.text.c_str(), {o + 1, o + 1}, t.style.size, 1, t.style.fill);
    EndBlendMode();
    EndTextureMode();
    t.dirty = false;
}

void Scene::Bake() {
    for (auto &l : layers) l->Bake();
    for (size_t i = 0; i < layers.size(); i++)
        R36Log("r2d: layer %zu: %d solid, %d see-through cells", i, layers[i]->Count(2), layers[i]->Count(1));
    baked = true;
}

void Scene::Update(float dt) {
    if (!baked) Bake();   // outside drawing: render targets can be used
    for (auto &s : sprites)
        if (s->anim) {
            s->animTime += dt;
            s->frame = s->anim->first + (int)(s->animTime * s->anim->fps) % s->anim->count;
        }
    for (auto &t : texts)
        if (t->dirty) RenderText(*t);
}

static void DrawTextQuad(const Text &t, float x, float y) {
    float a = t.alpha;
    Color c = {(unsigned char)(255 * a), (unsigned char)(255 * a), (unsigned char)(255 * a), (unsigned char)(255 * a)};
    float o = t.style.outlineWidth + 1;
    float w = (float)t.rt.texture.width, h = (float)t.rt.texture.height;
    Quad(t.rt.texture.id, x - o, y - o, w, h, 0, 1, 1, 0, 0, c);
}

void Scene::Draw() {
    float cx = cameraX;
    ClearBackground(BLACK);
    Camera2D view = {};
    view.zoom = R36CanvasWidth() / scene::VIEW_W;
    BeginMode2D(view);
    // 1. solid things, front to back, no blending, writing depth: hidden pixels behind them are skipped later
    rlDrawRenderBatchActive();
    rlDisableColorBlend();
    static const bool depth = !getenv("R2D_NODEPTH");   // spike: measure without the depth buffer
    if (depth) {
        rlEnableDepthTest();
        rlEnableDepthMask();
    }
    float ox = -floorf(cx);
    for (auto &c : tiles.cells) {
        float x = ox + c.first * tiles.size;
        if (x > scene::VIEW_W || x + tiles.size < 0) continue;
        Quad(tiles.tex.id, x, (float)c.second * tiles.size, (float)tiles.size, (float)tiles.size, 0, 0, 1, 1, tiles.z, WHITE);
    }
    for (int i = (int)layers.size() - 1; i >= 0; i--) layers[i]->DrawCells(cx, true);
    rlDrawRenderBatchActive();
    // 2. see-through cells, back to front, blended, tested against the depth of the solid ones
    rlEnableColorBlend();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for (auto &l : layers) l->DrawCells(cx, false);
    rlDrawRenderBatchActive();
    rlDisableDepthTest();
    EndBlendMode();
    // 3. sprites (grouped by sheet: one draw call per sheet), then world texts
    for (auto &s : sprites) {
        if (!s->visible) continue;
        float x = s->x - cx;
        if (x > scene::VIEW_W || x + s->sheet->fw < 0) continue;
        Rectangle src = {(float)(s->frame * s->sheet->fw), 0, (float)(s->flipX ? -s->sheet->fw : s->sheet->fw), (float)s->sheet->fh};
        DrawTextureRec(s->sheet->tex, src, {x, s->y}, WHITE);
    }
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for (auto &t : texts)
        if (!t->hud && t->rt.id && t->x - cx < scene::VIEW_W && t->x - cx + t->rt.texture.width > 0) DrawTextQuad(*t, t->x - cx, t->y);
    EndBlendMode();
    EndMode2D();
}

void Scene::DrawHud() {
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for (auto &t : texts)
        if (t->hud && t->rt.id) DrawTextQuad(*t, t->x, t->y);
    EndBlendMode();
}

}  // namespace r2d
