// The rules of Crate Tumble, played without a window (`r36 test`), with the real level and Box2D. Each test
// runs fixed steps of 1/60 s.
#include <gtest/gtest.h>
#include "rules/rules.hpp"

#include <algorithm>
#include <vector>

using namespace crates;

namespace {

struct Game {
    flecs::world world;
    int fired = 0, down = 0, towers = 0;   // events seen so far

    Game() {
        world.import<rules>();
        EXPECT_TRUE(StartLevel(world)) << "the map did not load";
    }
    template <typename E>
    int Seen() { return (int)world.get<r36::Events<E>>().items.size(); }
    template <typename T>
    std::vector<flecs::entity> All() {
        std::vector<flecs::entity> out;
        world.query_builder().with<T>().build().each([&](flecs::entity e) { out.push_back(e); });
        return out;
    }
    flecs::entity CannonEntity() { return All<Cannon>().at(0); }
    flecs::entity Ground() { return world.lookup("ground"); }
    const r36::Position &Pos(flecs::entity e) { return e.get<r36::Position>(); }
    const r36::RigidBody &Rb(flecs::entity e) { return e.get<r36::RigidBody>(); }
    const Level &Lv() { return world.get<Level>(); }
    void Steps(int n) {   // (event buffers hold one step's events: count them after each step)
        for (int i = 0; i < n; i++) {
            r36::Step(world);
            fired += Seen<Fired>();
            down += Seen<CrateDown>();
            towers += Seen<TowerDown>();
        }
    }
    void Hold(R36Button b, bool on = true) { world.get_mut<r36::Pad>().Hold(b, on); }
    flecs::entity DropBall(float x, float y, r36::RigidBody rb = {}) {
        flecs::entity ball = world.entity().is_a(world.lookup("ball")).set(r36::Position{x, y}).set(rb);
        Steps(1);   // (bodies are made at the start of a step)
        return ball;
    }
    bool Touching(flecs::entity a, flecs::entity b, r36::Side side) {
        for (const r36::Contact &c : world.get<r36::Contacts>().items) {
            if (c.a == a && c.b == b && c.side == side) return true;
            if (c.a == b && c.b == a) return true;   // (b's side is the opposite one)
        }
        return false;
    }
};

}  // namespace

TEST(CrateTumble, TheLevelHasACannonSixteenCratesAndSolidGround) {
    Game g;
    EXPECT_EQ(g.Lv().crates, 16);
    EXPECT_EQ(g.All<Crate>().size(), 16u);
    EXPECT_EQ(g.All<Cannon>().size(), 1u);
    g.Steps(1);
    EXPECT_TRUE(g.Ground().has<vphysics::Body>()) << "the tile layer has no Box2D body";
    for (flecs::entity c : g.All<Crate>()) EXPECT_TRUE(c.has<vphysics::Body>());
}

// Box2D stacks: 16 crates stand on the cliff and on each other, and stay where Tiled put them.
TEST(CrateTumble, TheTowerStandsStill) {
    Game g;
    std::vector<r36::Position> start;
    for (flecs::entity c : g.All<Crate>()) start.push_back(g.Pos(c));
    g.Steps(240);
    EXPECT_EQ(g.Lv().knocked, 0);
    const std::vector<flecs::entity> crates = g.All<Crate>();
    ASSERT_EQ(crates.size(), start.size());
    for (size_t i = 0; i < crates.size(); i++) {
        EXPECT_NEAR(g.Pos(crates[i]).x, start[i].x, 2.0f);
        EXPECT_NEAR(g.Pos(crates[i]).y, start[i].y, 2.0f);
        EXPECT_TRUE(g.Rb(crates[i]).onFloor) << "every crate stands on the cliff or on a crate";
        EXPECT_NEAR(g.Rb(crates[i]).angle, 0.0f, 1.0f);
    }
}

TEST(CrateTumble, UpRaisesTheBarrelUntilItsHighest) {
    Game g;
    const float start = g.CannonEntity().get<Cannon>().aim;
    g.Hold(R36_UP);
    g.Steps(30);
    EXPECT_NEAR(g.CannonEntity().get<Cannon>().aim, start - kAimSpeed / 2, 0.5f);
    g.Steps(120);
    EXPECT_EQ(g.CannonEntity().get<Cannon>().aim, kAimHighest);
}

TEST(CrateTumble, HoldingAChargesAndLettingGoFires) {
    Game g;
    g.Hold(R36_A);
    g.Steps(36);   // 0.6 s: half power
    const Cannon charged = g.CannonEntity().get<Cannon>();
    EXPECT_NEAR(charged.power, 0.5f, 0.02f);
    EXPECT_TRUE(g.All<Ball>().empty());
    g.Hold(R36_A, false);
    g.Steps(2);
    EXPECT_EQ(g.fired, 1);
    EXPECT_EQ(g.Lv().shots, 1);
    ASSERT_EQ(g.All<Ball>().size(), 1u);
    const r36::RigidBody &ball = g.Rb(g.All<Ball>()[0]);
    const Vector2 v = ShotVelocity(charged);
    EXPECT_NEAR(ball.vx, v.x, 25.0f);
    EXPECT_NEAR(ball.vy, v.y, 25.0f);
    EXPECT_EQ(g.CannonEntity().get<Cannon>().power, 0.0f);
}

// A full-power shot at 30 degrees flies into the tower: crates are hit and some fall off the cliff.
TEST(CrateTumble, AFullPowerShotKnocksCratesOffTheCliff) {
    Game g;
    g.CannonEntity().get_mut<Cannon>().aim = -30;
    g.Hold(R36_A);
    g.Steps(80);
    g.Hold(R36_A, false);
    bool hit = false;
    for (int i = 0; i < 600; i++) {
        g.Steps(1);
        for (flecs::entity c : g.All<Crate>()) hit = hit || c.get<Crate>().hit;
    }
    EXPECT_TRUE(hit) << "no crate was touched by the ball";
    EXPECT_GT(g.Lv().knocked, 0);
    EXPECT_EQ(g.down, g.Lv().knocked);
}

// Solid tiles are solid for Box2D: a ball dropped on the meadow rests on its grass (top at y = 672).
TEST(CrateTumble, ABallRestsOnTheGround) {
    Game g;
    const flecs::entity ball = g.DropBall(200, 500);
    g.Steps(180);
    EXPECT_NEAR(g.Pos(ball).y, 672 - kBallSize / 2, 1.0f);
    EXPECT_TRUE(g.Rb(ball).onFloor);
    EXPECT_TRUE(g.Touching(ball, g.Ground(), r36::Side::Bottom));
}

// The log bridge's tile has its own collision shape in the tileset (rows 3 to 13 of the tile): balls rest on the
// logs, and pass under them where the tile's square would have stopped them.
TEST(CrateTumble, TheLogBridgeCollidesOnlyWhereItsLogsAre) {
    Game g;
    const R36TileLayer *layer = g.Ground().get<r36::TileLayer>().layer;
    R36TileShape shapes[4];
    ASSERT_EQ(R36TileShapes(layer, 8, 13, shapes, 4), 1);
    EXPECT_EQ(shapes[0].shape, R36_SHAPE_RECT);
    EXPECT_EQ(shapes[0].y, 3);
    EXPECT_EQ(shapes[0].height, 11);
    EXPECT_EQ(R36TileShapes(layer, 2, 21, shapes, 4), 0) << "grass collides as its whole square";

    const flecs::entity on = g.DropBall(272, 300);
    const flecs::entity under = g.DropBall(150, 13 * 32 + 30, {.gravityScale = 0, .vx = 400});
    g.Steps(120);
    EXPECT_NEAR(g.Pos(on).y, 13 * 32 + 3 - kBallSize / 2, 1.0f);
    EXPECT_GT(g.Pos(under).x, 450) << "the ball under the bridge was stopped";
}

TEST(CrateTumble, ACrateThatFallsOffTheWorldCounts) {
    Game g;
    g.Steps(1);
    const std::vector<flecs::entity> crates = g.All<Crate>();
    const flecs::entity top = *std::min_element(crates.begin(), crates.end(),
        [&](flecs::entity a, flecs::entity b) { return g.Pos(a).y < g.Pos(b).y; });
    r36::Teleport(top, 920, 300);   // above the right pit
    g.Steps(120);
    EXPECT_FALSE(top.is_alive());
    EXPECT_EQ(g.Lv().knocked, 1);
    EXPECT_EQ(g.down, 1);
    EXPECT_FALSE(g.Lv().won);
}

TEST(CrateTumble, KnockingEveryCrateDownWinsOnce) {
    Game g;
    g.Steps(1);
    float y = 100;
    for (flecs::entity c : g.All<Crate>()) {   // a column of crates above the right pit
        r36::Teleport(c, 928, y);
        y -= 60;
    }
    g.Steps(300);
    EXPECT_EQ(g.Lv().knocked, 16);
    EXPECT_TRUE(g.Lv().won);
    EXPECT_EQ(g.towers, 1);
}
