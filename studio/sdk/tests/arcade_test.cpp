// The arcade physics exists twice: in the 2D layer (R36Body on sprites) and in r36::sim (Flecs). Both use one kernel
// (src/arcade.c). These tests run the same scenario through both and check that they agree step by step, and pin
// the numbers they give (made with the code before the kernel was shared), so a change to the kernel shows.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "r36_ecs.hpp"
#include "../src/r36_internal.h"

namespace {

const float kStep = 1 / 60.0f;

struct Spec {
    float x, y, w, h;          // top-left and size
    float vx, vy, ax, ay;
    float dragX, maxVx, bounce;
    bool immovable, worldBounds, gravity;
};

// 16 x 10 tiles of 8 px: the floor (row 9) and a wall on the right (column 15) are solid.
R36Tilemap *ArenaMap() {
    FILE *f = fopen("/tmp/r36-arcade-arena.tmj", "w");
    if (!f) return nullptr;
    std::string data;
    for (int r = 0; r < 10; r++)
        for (int c = 0; c < 16; c++) data += (r == 9 || c == 15 ? "1," : "0,");
    data.pop_back();
    fprintf(f, R"({"type": "map", "orientation": "orthogonal", "width": 16, "height": 10, "tilewidth": 8, "tileheight": 8,
              "tilesets": [], "layers": [{"type": "tilelayer", "name": "ground", "data": [%s]}]})", data.c_str());
    fclose(f);
    return R36LoadTilemap("/tmp/r36-arcade-arena.tmj");
}

// Bodies that meet only in pairs (E on D, F against G), so the order the two engines visit them in does not matter.
const std::vector<Spec> &Scenario() {
    static const std::vector<Spec> s = {
        // x    y    w   h    vx    vy   ax  ay  dragX maxVx bounce imm    wb     grav
        {20,   0,  10, 10,   10,    0,   0,  0,   5,    0,   0.3f, false, false, true},    // A: falls, slides, drag, bounces
        {68,  10,   8,  8,    0,  -80,   0,  0,   0,    0,   0,    false, false, true},    // B: jumps
        {20,  30,   6,  6,  -60,    0,   0,  0,  20,    0,   0.5f, false, true,  true},    // C: bounces off the world bounds
        {50,  60,  12, 12,    0,    0,   0,  0,   0,    0,   0,    true,  false, false},   // D: immovable platform
        {53,   0,   8,  8,    0,    0,   0,  0,   0,    0,   0,    false, false, true},    // E: falls onto D
        {80,  60,  10, 10,   40,    0,   0,  0,   0,    0,   0,    false, false, true},    // F: against G
        {95,  60,  10, 10,  -40,    0,   0,  0,   0,    0,   0,    false, false, true},    // G
        {108,  0,   9,  9,   60,  -30,   0,  0,   0,   40,   0,    false, false, true},    // H: speed limit, hits the wall on the right
    };
    return s;
}

struct State {
    float x, y, vx, vy;
    bool up, down, left, right, onFloor;
};

std::vector<State> Run2D(int steps, std::vector<std::vector<State>> *trace = nullptr) {
    R36World2DReset();
    R36Tilemap *map = ArenaMap();
    R36TileLayer *ground = R36AddTileLayer(map, "ground");
    R36SetTileCollision(ground, true);
    R36SetGravity(0, 600);
    R36SetWorldBounds(4, 0, 112, 100);
    std::vector<R36Sprite *> sprites;
    for (const Spec &p : Scenario()) {
        R36Sprite *s = R36AddSprite(p.x, p.y, nullptr);
        s->originX = s->originY = 0;
        R36Body &b = s->body;
        b.enabled = true;
        b.width = p.w;
        b.height = p.h;
        b.vx = p.vx; b.vy = p.vy; b.ax = p.ax; b.ay = p.ay;
        b.dragX = p.dragX; b.maxVx = p.maxVx; b.bounce = p.bounce;
        b.immovable = p.immovable;
        b.collideWorldBounds = p.worldBounds;
        b.allowGravity = p.gravity;
        R36AddCollider(s, ground, nullptr);
        sprites.push_back(s);
    }
    R36AddCollider(sprites[4], sprites[3], nullptr);   // E on D
    R36AddCollider(sprites[5], sprites[6], nullptr);   // F with G
    auto read = [&] {
        std::vector<State> out;
        for (R36Sprite *s : sprites)
            out.push_back({s->x, s->y, s->body.vx, s->body.vy, s->body.blocked.up, s->body.blocked.down,
                           s->body.blocked.left, s->body.blocked.right, s->body.onFloor});
        return out;
    };
    for (int i = 0; i < steps; i++) {
        R36World2DUpdate(kStep);
        if (trace) trace->push_back(read());
    }
    return read();
}

std::vector<State> RunFlecs(int steps, std::vector<std::vector<State>> *trace = nullptr) {
    R36World2DReset();
    R36Tilemap *map = ArenaMap();
    flecs::world world;
    world.import<r36::sim>();
    world.set(r36::Gravity{0, 600});
    world.set(r36::WorldBounds{4, 0, 112, 100});
    flecs::entity layer = r36::SpawnTileLayer(world, map, "ground", true, false);
    layer.set(r36::TileCollider{true});   // every tile is solid (the tiles have no tileset)
    std::vector<flecs::entity> entities;
    for (const Spec &p : Scenario()) {
        r36::Body b;
        b.w = p.w; b.h = p.h;
        b.vx = p.vx; b.vy = p.vy; b.ax = p.ax; b.ay = p.ay;
        b.dragX = p.dragX; b.maxVx = p.maxVx; b.bounce = p.bounce;
        b.immovable = p.immovable;
        b.worldBounds = p.worldBounds;
        b.gravity = p.gravity;
        entities.push_back(world.entity().set(r36::Position{p.x + p.w / 2, p.y + p.h / 2}).set(b));
    }
    auto read = [&] {
        std::vector<State> out;
        for (size_t i = 0; i < entities.size(); i++) {
            const r36::Position &p = entities[i].get<r36::Position>();
            const r36::Body &b = entities[i].get<r36::Body>();
            out.push_back({p.x - Scenario()[i].w / 2, p.y - Scenario()[i].h / 2, b.vx, b.vy, b.blocked.top, b.blocked.bottom,
                           b.blocked.left, b.blocked.right, b.onFloor});
        }
        return out;
    };
    std::vector<State> last;
    for (int i = 0; i < steps; i++) {
        r36::Step(world);
        if (trace) trace->push_back(read());
    }
    last = read();
    layer.destruct();
    return last;
}

void Expect(const State &a, const State &b, const char *what, int step, int body) {
    EXPECT_NEAR(a.x, b.x, 1e-3) << what << " step " << step << " body " << body << " x";
    EXPECT_NEAR(a.y, b.y, 1e-3) << what << " step " << step << " body " << body << " y";
    EXPECT_NEAR(a.vx, b.vx, 1e-3) << what << " step " << step << " body " << body << " vx";
    EXPECT_NEAR(a.vy, b.vy, 1e-3) << what << " step " << step << " body " << body << " vy";
    EXPECT_EQ(a.down, b.down) << what << " step " << step << " body " << body << " blocked.down";
    EXPECT_EQ(a.up, b.up) << what << " step " << step << " body " << body << " blocked.up";
    EXPECT_EQ(a.left, b.left) << what << " step " << step << " body " << body << " blocked.left";
    EXPECT_EQ(a.right, b.right) << what << " step " << step << " body " << body << " blocked.right";
    EXPECT_EQ(a.onFloor, b.onFloor) << what << " step " << step << " body " << body << " onFloor";
}

}  // namespace

// The 2D layer and the Flecs module move, stop and push the same bodies the same way, every step.
TEST(Arcade, TheTwoEnginesAgreeStepByStep) {
    std::vector<std::vector<State>> a, b;
    Run2D(300, &a);
    RunFlecs(300, &b);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); i++)
        for (size_t k = 0; k < a[i].size(); k++) Expect(a[i][k], b[i][k], "2D vs Flecs", (int)i, (int)k);
    R36World2DReset();
}

// The numbers themselves (made with the code before the kernel was shared).
TEST(Arcade, PinnedStates) {
    struct Pin { float x, y, vx, vy; bool up, down, left, right, onFloor; };
    static const Pin k30[] = {
        {24.3542f, 58.9500f, 7.5000f, -51.0000f, 0, 0, 0, 0, 0},
        {68.0000f, 47.5000f, 0.0000f, 220.0000f, 0, 0, 0, 0, 0},
        {9.3806f, 57.7500f, 22.8333f, -15.0000f, 0, 0, 0, 0, 0},
        {50.0000f, 60.0000f, 0.0000f, 0.0000f, 0, 0, 0, 0, 0},
        {53.0000f, 52.0000f, 0.0000f, 0.0000f, 0, 0, 0, 0, 1},
        {82.5000f, 62.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {92.5000f, 62.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {111.0000f, 62.5000f, 0.0000f, 270.0000f, 0, 0, 0, 0, 0},
    };
    static const Pin k90[] = {
        {29.3125f, 62.0000f, 2.5000f, -2.3077f, 0, 1, 0, 0, 1},
        {68.0000f, 64.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {22.0472f, 66.0000f, 2.8333f, -3.3333f, 0, 1, 0, 0, 1},
        {50.0000f, 60.0000f, 0.0000f, 0.0000f, 0, 0, 0, 0, 0},
        {53.0000f, 52.0000f, 0.0000f, 0.0000f, 0, 0, 0, 0, 1},
        {82.5000f, 62.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {92.5000f, 62.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {111.0000f, 63.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
    };
    static const Pin k300[] = {
        {29.9167f, 62.0000f, 0.0000f, -2.3077f, 0, 1, 0, 0, 1},
        {68.0000f, 64.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {22.2250f, 66.0000f, 0.0000f, -3.3333f, 0, 1, 0, 0, 1},
        {50.0000f, 60.0000f, 0.0000f, 0.0000f, 0, 0, 0, 0, 0},
        {53.0000f, 52.0000f, 0.0000f, 0.0000f, 0, 0, 0, 0, 1},
        {82.5000f, 62.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {92.5000f, 62.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
        {111.0000f, 63.0000f, 0.0000f, -0.0000f, 0, 1, 0, 0, 1},
    };
    auto check = [](int steps, const Pin *pins) {
        std::vector<State> s = Run2D(steps);
        for (size_t k = 0; k < s.size(); k++) {
            State want = {pins[k].x, pins[k].y, pins[k].vx, pins[k].vy, pins[k].up, pins[k].down, pins[k].left, pins[k].right, pins[k].onFloor};
            Expect(s[k], want, "pinned", steps, (int)k);
        }
    };
    check(30, k30);
    check(90, k90);
    check(300, k300);
    R36World2DReset();
}
