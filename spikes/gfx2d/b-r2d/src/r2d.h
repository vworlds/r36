// r2d.h - prototype of a Phaser-style 2D layer for r36 (spike, not the real API).
//
// A game builds a Scene from objects instead of drawing everything every frame:
//   Layer   scenery painted once with shapes (like Phaser's Graphics), scrolling with a factor. It is cut into
//           256x256 tiles at load; each 64x64 cell is classed as empty, solid or see-through, and only the
//           cells on screen with something in them are drawn (solid ones front to back with the depth buffer,
//           so hidden pixels are skipped).
//   Sheet   a sprite sheet with named animations; Sprite plays them.
//   Tiles   a tilemap of one tile texture (platforms).
//   Text    text drawn once (with an outline) into a texture; changing it redraws it once.
//   Camera  scroll position (follow a sprite or set it).
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/scene.h"
#include "r36.h"

namespace r2d {

struct Shape {
    char kind;   // r c t o l
    float v[8];
    Color color;
};

class Layer : public scene::Painter {
public:
    Layer(float factor, float width, float height, float depth) : factor(factor), w(width), h(height), z(depth) {}
    // Painter: record shapes (the scene's paint functions call these)
    void Rect(float x, float y, float w, float h, unsigned rgb, float a) override;
    void Circle(float x, float y, float r, unsigned rgb, float a) override;
    void Triangle(float x1, float y1, float x2, float y2, float x3, float y3, unsigned rgb, float a) override;
    void RoundRect(float x, float y, float w, float h, float r, unsigned rgb, float a) override;
    void RoundRectLines(float x, float y, float w, float h, float r, float th, unsigned rgb, float a) override;

    void Bake();
    void DrawCells(float camX, bool solid);   // solid pass or see-through pass
    int Count(int kind) const;

    float factor, w, h, z;

private:
    struct Tile {
        RenderTexture2D rt{};
        unsigned char cell[16]{};   // 4x4 cells: 0 empty, 1 see-through, 2 solid
    };
    std::vector<Shape> shapes;
    std::vector<Tile> tiles;
    int nx = 0, ny = 0;
};

struct Anim {
    int first, count;
    float fps;
};

struct Sheet {
    Texture2D tex{};
    int fw = 0, fh = 0;
    std::map<std::string, Anim> anims;
    void Add(const std::string &name, int first, int count, float fps) { anims[name] = {first, count, fps}; }
};

struct Sprite {
    Sheet *sheet = nullptr;
    float x = 0, y = 0;
    bool flipX = false, visible = true;
    int frame = 0;
    const Anim *anim = nullptr;
    float animTime = 0;
    void Play(const std::string &name) {
        auto it = sheet->anims.find(name);
        anim = it == sheet->anims.end() ? nullptr : &it->second;
        animTime = 0;
    }
};

struct TextStyle {
    float size = 32;
    Color fill = WHITE, outline = BLACK;
    float outlineWidth = 2;
};

struct Text {
    std::string text;
    TextStyle style;
    float x = 0, y = 0, alpha = 1;
    bool hud = false;   // drawn at full resolution on top, not scrolled
    void Set(const std::string &t) {
        if (t != text) { text = t; dirty = true; }
    }
    RenderTexture2D rt{};
    bool dirty = true;
};

struct Tiles {
    Texture2D tex{};
    int size = 32;
    std::vector<std::pair<int, int>> cells;   // col, row
    float z = -0.1f;
};

class Scene {
public:
    Layer &AddLayer(float factor, float width, float height);
    Sheet *LoadSheet(const char *path, int frameW, int frameH);
    Sprite *AddSprite(Sheet *sheet, float x, float y);
    Tiles &AddTiles(const char *path, int size);
    Text *AddText(const std::string &text, float x, float y, TextStyle style, bool hud = false);
    void Load(Font f) { font = f; }

    void Update(float dt);   // animations
    void Draw();             // the world (call from the game's draw)
    void DrawHud();          // HUD texts (call from drawHud)

    float cameraX = 0;
    Font font{};

private:
    void Bake();
    void RenderText(Text &t);
    std::vector<std::unique_ptr<Layer>> layers;
    std::vector<std::unique_ptr<Sheet>> sheets;
    std::vector<std::unique_ptr<Sprite>> sprites;
    std::vector<std::unique_ptr<Text>> texts;
    Tiles tiles;
    bool baked = false;
};

}  // namespace r2d
