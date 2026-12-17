// Version B: the same scene with the r2d prototype (Phaser-style objects; the layer caches and orders the drawing).
#include <cstdio>
#include <cstdlib>

#include "common/bench.h"
#include "common/scene.h"
#include "r2d.h"

using namespace scene;

static r2d::Scene world;
static r2d::Sprite *robots[ROBOTS], *coins[COINS];
static r2d::Text *signs[SIGN_COUNT], *score;
static Texture2D heart;
static Bench bench("r2d");

static Color Col(unsigned rgb) { return Color{(unsigned char)(rgb >> 16), (unsigned char)(rgb >> 8), (unsigned char)rgb, 255}; }

static void Init() {
    world.Load(LoadFontEx("assets/font.ttf", 48, nullptr, 0));
    for (int l = 0; l < 3; l++) PaintLayer(l, world.AddLayer(FACTOR[l], LayerWidth(l), VIEW_H));

    r2d::Tiles &bricks = world.AddTiles("assets/brick.png", TILE);
    Platform ps[32];
    for (int i = 0, n = Platforms(ps); i < n; i++)
        for (int c = 0; c < ps[i].len; c++) bricks.cells.push_back({ps[i].col + c, ps[i].row});

    r2d::Sheet *robot = world.LoadSheet("assets/robot.png", ROBOT_W, ROBOT_W);
    robot->Add("walk", 0, ROBOT_FRAMES, 8);
    r2d::Sheet *coin = world.LoadSheet("assets/coin.png", COIN_W, COIN_W);
    coin->Add("spin", 0, COIN_FRAMES, 10);
    for (int i = 0; i < ROBOTS; i++) (robots[i] = world.AddSprite(robot, 0, 0))->Play("walk");
    for (int i = 0; i < COINS; i++) (coins[i] = world.AddSprite(coin, 0, 0))->Play("spin");

    for (int i = 0; i < SIGN_COUNT; i++)
        signs[i] = world.AddText(SIGNS[i].text, SIGNS[i].x, SIGNS[i].y, {.size = SIGN_SIZE, .fill = Col(SIGNS[i].rgb)});
    score = world.AddText("SCORE 00000", 24, 18, {.size = HUD_SIZE}, true);
    world.AddText("ZONE 3-2", 840, 18, {.size = HUD_SIZE, .fill = YELLOW}, true);
    heart = LoadTexture("assets/heart.png");
}

static void Update(float dt) {
    bench.FrameStart();
    double t = bench.T();
    world.cameraX = CameraX(t);
    // Same positions and frames as the other versions (a real game would just move its sprites).
    for (int i = 0; i < ROBOTS; i++) Robot(i, t, &robots[i]->x, &robots[i]->y, &robots[i]->flipX, &robots[i]->frame);
    for (int i = 0; i < COINS; i++) Coin(i, t, &coins[i]->x, &coins[i]->y, &coins[i]->frame);
    for (int i = 0; i < SIGN_COUNT; i++) signs[i]->alpha = SignAlpha(i, t);
    char s[32];
    snprintf(s, sizeof s, "SCORE %05d", (int)t * 37 % 100000);
    score->Set(s);
    world.Update(0);   // 0: frames are set above; with real animations, pass dt
    (void)dt;
}

static void Draw() { world.Draw(); }

static void DrawHud() {
    world.DrawHud();
    for (int i = 0; i < 3; i++) DrawTexture(heart, 24 + i * 30, 60, WHITE);
    bench.CpuEnd();
}

int main() {
    int w = 1024, h = 768;
    if (getenv("BENCH_RES")) sscanf(getenv("BENCH_RES"), "%dx%d", &w, &h);
    return R36Run(R36Game{.title = "gfx2d r2d", .width = w, .height = h, .init = Init, .update = Update, .draw = Draw,
                          .drawHud = DrawHud});
}
