// scene.h - the benchmark scene, shared by the three versions (plain raylib, r2d prototype, Axmol) so they draw
// the same thing. Modelled on RoboChancler's street zone: three parallax layers of vector shapes, brick platforms,
// a few dozen animated sprites, blinking outlined signs and an outlined HUD, with a scripted camera.
#pragma once
#include <cmath>

namespace scene {

constexpr float VIEW_W = 1024, VIEW_H = 768;
constexpr float WORLD_W = 6000;
constexpr float FACTOR[3] = {0.25f, 0.5f, 0.8f};   // far, middle, near: how fast each layer scrolls
constexpr int TILE = 32;                           // brick size
constexpr int ROBOTS = 40, COINS = 30;
constexpr int ROBOT_W = 48, ROBOT_FRAMES = 4, COIN_W = 16, COIN_FRAMES = 6;
constexpr double WARMUP = 3, MEASURE = 20;         // seconds

// The camera goes right and back in 24 seconds (frozen at `freeze` when it is >= 0: for screenshots).
inline float CameraX(double t) {
    double span = WORLD_W - VIEW_W, k = std::fmod(t / 12.0, 2.0);
    return (float)(span * (k < 1 ? k : 2 - k));
}

// A shape painter: each version implements these (draw now, or record into a cached layer).
struct Painter {
    virtual ~Painter() = default;
    virtual void Rect(float x, float y, float w, float h, unsigned rgb, float a) = 0;
    virtual void Circle(float x, float y, float r, unsigned rgb, float a) = 0;
    virtual void Triangle(float x1, float y1, float x2, float y2, float x3, float y3, unsigned rgb, float a) = 0;
    virtual void RoundRect(float x, float y, float w, float h, float r, unsigned rgb, float a) = 0;
    virtual void RoundRectLines(float x, float y, float w, float h, float r, float thick, unsigned rgb, float a) = 0;
};

// Width a layer needs so it covers the screen for every camera position.
inline float LayerWidth(int layer) { return VIEW_W + FACTOR[layer] * (WORLD_W - VIEW_W); }

// The scenery, in each layer's own coordinates (like the Phaser original's Graphics objects).
inline void PaintLayer(int layer, Painter &p) {
    float w = LayerWidth(layer);
    if (layer == 0) {
        p.Rect(0, 0, w, VIEW_H, 0x61c8e8, 1);
        p.Rect(0, 300, w, 330, 0xbcecf0, 0.38f);
        p.Circle(850, 115, 58, 0xffdf75, 0.92f);
        for (float x = 0; x < w; x += 700) {
            p.Circle(x + 180, 105, 48, 0xffffff, 0.64f);
            p.Circle(x + 230, 105, 62, 0xffffff, 0.64f);
            p.Circle(x + 285, 105, 42, 0xffffff, 0.64f);
            p.Circle(x + 520, 155, 34, 0xffffff, 0.64f);
            p.Circle(x + 560, 148, 48, 0xffffff, 0.64f);
        }
    } else if (layer == 1) {
        for (float x = -100; x < w; x += 300) {
            float roof = 214 + std::fmod(x / 300 + 10, 3.0f) * 24;
            p.Rect(x + 14, roof + 16, 238, 560, 0x263f55, 0.28f);
            p.Rect(x, roof, 235, 560, std::fmod(x + 100, 600.0f) != 0 ? 0x456b83 : 0x395e77, 0.9f);
            p.Triangle(x - 12, roof, x + 118, roof - 48, x + 247, roof, 0x29485f, 0.9f);
            p.Rect(x + 14, roof + 15, 8, 500, 0x7aa5b5, 0.48f);
            for (float wy = roof + 67; wy < roof + 400; wy += 110)
                for (float wx = x + 34; wx < x + 205; wx += 73) {
                    p.RoundRect(wx, wy, 33, 56, 4, 0xffd166, 0.82f);
                    p.Rect(wx + 14, wy + 2, 4, 52, 0x2d5268, 0.55f);
                    p.Rect(wx + 2, wy + 27, 29, 4, 0x2d5268, 0.55f);
                }
        }
    } else {
        for (float x = 0; x < w; x += 300) {
            p.Rect(x + 18, 448, 9, 256, 0x233a46, 0.9f);
            p.Rect(x + 210, 430, 8, 274, 0x233a46, 0.9f);
            p.RoundRect(x + 8, 438, 29, 11, 4, 0x1b2c36, 1);
            p.Circle(x + 22, 439, 12, 0x1b2c36, 1);
            p.RoundRect(x + 71, 402, 96, 35, 6, 0xff4f81, 1);
            p.RoundRectLines(x + 71, 402, 96, 35, 6, 3, 0xffffff, 0.8f);
            p.Rect(x + 84, 414, 68, 5, 0xffffff, 1);
            p.Rect(x + 108, 520, 8, 184, 0x315964, 1);
            p.Circle(x + 112, 508, 31, 0x4d8a78, 1);
            p.Circle(x + 94, 513, 21, 0x72b08c, 1);
            p.Circle(x + 130, 498, 23, 0x72b08c, 1);
            p.RoundRect(x + 250, 640, 24, 64, 6, 0xd74848, 1);
            p.Circle(x + 262, 641, 14, 0xd74848, 1);
            p.Circle(x + 262, 640, 6, 0xebe0c2, 1);
        }
    }
}

// Platforms in world coordinates, in tiles: the ground (two rows) and floating platforms.
struct Platform { int col, row, len; };
inline int Platforms(Platform *out) {
    int n = 0;
    out[n++] = {0, 22, (int)(WORLD_W / TILE)};
    out[n++] = {0, 23, (int)(WORLD_W / TILE)};
    for (int i = 0; i < 14; i++) out[n++] = {6 + i * 13, 12 + (i * 5) % 7, 6 + (i % 3) * 2};
    return n;
}

// Robots walk back and forth on the platforms; coins spin in the air. Positions at time t.
inline void Robot(int i, double t, float *x, float *y, bool *flip, int *frame) {
    Platform ps[32];
    int n = Platforms(ps);
    const Platform &p = ps[2 + i % (n - 2)];
    float span = (p.len - 2) * TILE, base = p.col * TILE + TILE;
    double k = std::fmod(t * (40 + (i * 7) % 30) / span + i * 0.37, 2.0);
    *x = base + (float)(k < 1 ? k : 2 - k) * span;
    if (i >= n - 2) *x += (i / (n - 2)) * 9;   // more robots than platforms: spread them a bit
    *y = p.row * TILE - ROBOT_W;
    *flip = k >= 1;
    *frame = (int)(t * 8 + i) % ROBOT_FRAMES;
}
inline void Coin(int i, double t, float *x, float *y, int *frame) {
    *x = 150 + i * 190.0f;
    *y = 300 + std::sin(t * 2 + i) * 20 + (i % 4) * 40;
    *frame = (int)(t * 10 + i) % COIN_FRAMES;
}

// Neon signs (outlined text that blinks) in world coordinates.
struct Sign { float x, y; const char *text; unsigned rgb; };
constexpr Sign SIGNS[] = {
    {400, 250, "ARCADE", 0xff4f81}, {1300, 210, "ROBO BAR", 0xffd166}, {2200, 260, "PIXELS", 0x7fffd4},
    {3100, 220, "HIGH SCORE", 0xff7f50}, {4000, 250, "INSERT COIN", 0xdda0dd}, {4900, 230, "GAME ON", 0x98fb98},
};
constexpr int SIGN_COUNT = sizeof SIGNS / sizeof SIGNS[0];
constexpr float SIGN_SIZE = 40, HUD_SIZE = 30;
inline float SignAlpha(int i, double t) { double k = std::fmod(t / 0.8 + i * 0.3, 2.0); return 0.45f + 0.55f * (float)(k < 1 ? k : 2 - k); }

}  // namespace scene
