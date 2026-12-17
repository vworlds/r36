// Version A: plain raylib on r36, written the usual way: every shape, tile, sprite and text redrawn every frame.
#include <cstdio>
#include <cstdlib>

#include "common/bench.h"
#include "common/scene.h"
#include "r36.h"

using namespace scene;

static Texture2D robot, coin, brick, heart;
static Font font;
static Bench bench("raylib");
static float camX;
static double t;

static Color Col(unsigned rgb, float a) {
    return Color{(unsigned char)(rgb >> 16), (unsigned char)(rgb >> 8), (unsigned char)rgb, (unsigned char)(a * 255)};
}

// Draws a layer's shapes straight away, shifted by the layer's scroll, skipping what is off screen.
struct DrawNow : Painter {
    float ox = 0;
    bool Off(float x, float w) const { return x + ox > VIEW_W || x + w + ox < 0; }
    void Rect(float x, float y, float w, float h, unsigned rgb, float a) override {
        if (!Off(x, w)) DrawRectangleRec({x + ox, y, w, h}, Col(rgb, a));
    }
    void Circle(float x, float y, float r, unsigned rgb, float a) override {
        if (!Off(x - r, 2 * r)) DrawCircleV({x + ox, y}, r, Col(rgb, a));
    }
    void Triangle(float x1, float y1, float x2, float y2, float x3, float y3, unsigned rgb, float a) override {
        if (!Off(x1, x3 - x1)) DrawTriangle({x1 + ox, y1}, {x3 + ox, y3}, {x2 + ox, y2}, Col(rgb, a));
    }
    void RoundRect(float x, float y, float w, float h, float r, unsigned rgb, float a) override {
        if (!Off(x, w)) DrawRectangleRounded({x + ox, y, w, h}, 2 * r / fminf(w, h), 6, Col(rgb, a));
    }
    void RoundRectLines(float x, float y, float w, float h, float r, float th, unsigned rgb, float a) override {
        if (!Off(x, w)) DrawRectangleRoundedLinesEx({x + ox, y, w, h}, 2 * r / fminf(w, h), 6, th, Col(rgb, a));
    }
};

static void OutlinedText(const char *text, Vector2 pos, float size, Color fill, Color outline) {
    for (int dx = -2; dx <= 2; dx += 2)
        for (int dy = -2; dy <= 2; dy += 2)
            if (dx || dy) DrawTextEx(font, text, {pos.x + dx, pos.y + dy}, size, 1, outline);
    DrawTextEx(font, text, pos, size, 1, fill);
}

static void Init() {
    robot = LoadTexture("assets/robot.png");
    coin = LoadTexture("assets/coin.png");
    brick = LoadTexture("assets/brick.png");
    heart = LoadTexture("assets/heart.png");
    font = LoadFontEx("assets/font.ttf", 48, nullptr, 0);
    SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
}

static void Update(float dt) {
    (void)dt;
    bench.FrameStart();
    t = bench.T();
    camX = CameraX(t);
}

static void Draw() {
    ClearBackground(BLACK);
    Camera2D view = {};
    view.zoom = R36CanvasWidth() / VIEW_W;   // the scene is 1024 wide whatever the canvas size
    BeginMode2D(view);
    DrawNow painter;
    for (int layer = 0; layer < 3; layer++) {
        painter.ox = -camX * FACTOR[layer];
        PaintLayer(layer, painter);
    }
    Platform ps[32];
    int n = Platforms(ps);
    for (int i = 0; i < n; i++)
        for (int c = 0; c < ps[i].len; c++) {
            float x = (ps[i].col + c) * TILE - camX;
            if (x > -TILE && x < VIEW_W) DrawTexture(brick, (int)x, ps[i].row * TILE, WHITE);
        }
    for (int i = 0; i < COINS; i++) {
        float x, y;
        int f;
        Coin(i, t, &x, &y, &f);
        DrawTextureRec(coin, {(float)f * COIN_W, 0, COIN_W, COIN_W}, {x - camX, y}, WHITE);
    }
    for (int i = 0; i < ROBOTS; i++) {
        float x, y;
        bool flip;
        int f;
        Robot(i, t, &x, &y, &flip, &f);
        Rectangle src = {(float)f * ROBOT_W, 0, flip ? -(float)ROBOT_W : ROBOT_W, ROBOT_W};
        DrawTextureRec(robot, src, {x - camX, y}, WHITE);
    }
    for (int i = 0; i < SIGN_COUNT; i++) {
        const Sign &s = SIGNS[i];
        if (s.x - camX > VIEW_W || s.x - camX < -400) continue;
        OutlinedText(s.text, {s.x - camX, s.y}, SIGN_SIZE, Fade(Col(s.rgb, 1), SignAlpha(i, t)), Fade(BLACK, SignAlpha(i, t)));
    }
    EndMode2D();
}

static void DrawHud() {
    char score[32];
    snprintf(score, sizeof score, "SCORE %05d", (int)t * 37 % 100000);
    OutlinedText(score, {24, 18}, HUD_SIZE, WHITE, BLACK);
    OutlinedText("ZONE 3-2", {840, 18}, HUD_SIZE, YELLOW, BLACK);
    for (int i = 0; i < 3; i++) DrawTexture(heart, 24 + i * 30, 60, WHITE);
    bench.CpuEnd();
}

int main() {
    int w = 1024, h = 768;
    if (getenv("BENCH_RES")) sscanf(getenv("BENCH_RES"), "%dx%d", &w, &h);
    return R36Run(R36Game{.title = "gfx2d raylib", .width = w, .height = h, .init = Init, .update = Update,
                          .draw = Draw, .drawHud = DrawHud});
}
