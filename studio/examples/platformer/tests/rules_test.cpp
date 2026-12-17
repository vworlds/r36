// The rules of Hill Hopper, played without a window (`r36 test`). Each test builds the real level, puts things
// where it needs them and runs fixed steps of 1/60 s.
#include <gtest/gtest.h>
#include "rules/rules.hpp"

using namespace hopper;

namespace {

struct Game {
    flecs::world world;
    int jumps = 0, coins = 0, stomps = 0, deaths = 0, wins = 0;   // events seen so far

    Game() {
        world.import<r36::sim>();
        world.import<rules>();
        EXPECT_TRUE(StartLevel(world, "assets/level1.tmj")) << "the map did not load";
    }
    template <typename E>
    int Seen() { return (int)world.get<r36::Events<E>>().items.size(); }
    template <typename T>
    flecs::entity First() { return world.query_builder().with<T>().build().first(); }
    template <typename T>
    int Count() { return world.query_builder().with<T>().build().count(); }
    flecs::entity Hero() { return First<Player>(); }
    r36::Position &Pos(flecs::entity e) { return e.get_mut<r36::Position>(); }
    r36::Body &Body(flecs::entity e) { return e.get_mut<r36::Body>(); }
    const Level &Lv() { return world.get<Level>(); }
    void Steps(int n) {   // (event buffers hold one step's events: count them after each step)
        for (int i = 0; i < n; i++) {
            r36::Step(world);
            jumps += Seen<Jumped>();
            coins += Seen<CoinTaken>();
            stomps += Seen<Stomped>();
            deaths += Seen<Died>();
            wins += Seen<Won>();
        }
    }
    void Hold(R36Button b, bool on = true) { world.get_mut<r36::Pad>().Hold(b, on); }
    void Land() {   // let the hero fall onto the ground at the start
        for (int i = 0; i < 120 && !Body(Hero()).onFloor; i++) Steps(1);
        ASSERT_TRUE(Body(Hero()).onFloor);
    }
};

}  // namespace

// the level has its hero, coins and slimes
TEST(HillHopper, LevelHasHeroCoinsAndSlimes) {
    Game g;
    ASSERT_TRUE(g.Hero());
    EXPECT_NEAR(g.Pos(g.Hero()).x, 96, 0.01);
    EXPECT_EQ(g.Lv().coinsLeft, 30);
    EXPECT_TRUE(g.Count<Coin>() == 30);
    EXPECT_TRUE(g.Count<Slime>() == 7);
    EXPECT_NEAR(g.First<Slime>().get<Patrol>().speed, 80, 0.01);   // from the map's Patrol.speed
    EXPECT_TRUE(g.Count<Goal>() == 1);
    EXPECT_NEAR(g.First<Goal>().get<r36::Body>().h, 96, 0.01);      // the goal's size from the map
}

// the hero falls onto the ground and stays there
TEST(HillHopper, HeroLandsAndStays) {
    Game g;
    g.Land();
    float y = g.Pos(g.Hero()).y;
    g.Steps(60);
    EXPECT_NEAR(g.Pos(g.Hero()).y, y, 0.01);
    EXPECT_TRUE(g.Body(g.Hero()).onFloor);
}

// right runs right, up to the top speed
TEST(HillHopper, RightRunsUpToTopSpeed) {
    Game g;
    g.Land();
    float x = g.Pos(g.Hero()).x;
    g.Hold(R36_RIGHT);
    g.Steps(30);
    EXPECT_TRUE(g.Pos(g.Hero()).x > x + 80);
    EXPECT_NEAR(g.Body(g.Hero()).vx, kRunSpeed, 0.01);
    g.Hold(R36_RIGHT, false);
    g.Steps(30);
    EXPECT_NEAR(g.Body(g.Hero()).vx, 0, 0.01);   // drag stops it
}

// A jumps, only from the ground; letting go early makes a short hop
TEST(HillHopper, JumpOnlyFromGroundShortHop) {
    Game g;
    g.Land();
    g.Hold(R36_A);
    g.Steps(1);
    EXPECT_TRUE(g.Body(g.Hero()).vy < -kShortHopSpeed);
    EXPECT_EQ(g.jumps, 1);
    g.Hold(R36_A, false);
    g.Steps(1);
    EXPECT_TRUE(g.Body(g.Hero()).vy >= -kShortHopSpeed);
    g.Hold(R36_A);   // pressed again in the air: nothing
    g.Steps(1);
    EXPECT_EQ(g.jumps, 1);
}

// touching a coin takes it
TEST(HillHopper, TouchingACoinTakesIt) {
    Game g;
    flecs::entity coin = g.First<Coin>();
    g.Pos(g.Hero()) = g.Pos(coin);
    g.Steps(1);
    EXPECT_FALSE(coin.is_alive());
    EXPECT_EQ(g.Lv().score, kCoinPoints);
    EXPECT_EQ(g.Lv().coinsLeft, 29);
    EXPECT_EQ(g.coins, 1);
}

// walking into a slime loses
TEST(HillHopper, WalkingIntoASlimeLoses) {
    Game g;
    flecs::entity slime = g.First<Slime>();
    g.Steps(30);   // everyone on the ground
    g.Pos(g.Hero()) = g.Pos(slime);
    g.Steps(1);
    EXPECT_TRUE(g.Lv().lost);
    EXPECT_TRUE(g.Hero().has<Dead>());
    EXPECT_EQ(g.deaths, 1);
    g.Steps(120);   // it jumps up and falls off the map
    EXPECT_TRUE(g.Pos(g.Hero()).y > g.Lv().map->heightPixels);
}

// falling onto a slime squashes it and bounces
TEST(HillHopper, StompSquashesAndBounces) {
    Game g;
    flecs::entity slime = g.First<Slime>();
    g.Steps(30);
    r36::Position s = g.Pos(slime);
    g.Pos(g.Hero()) = {s.x, s.y - 40};
    for (int i = 0; i < 30 && !slime.has<Squashed>() && !g.Lv().lost; i++) g.Steps(1);
    EXPECT_TRUE(slime.has<Squashed>());
    EXPECT_FALSE(g.Lv().lost);
    EXPECT_TRUE(g.Body(g.Hero()).vy < 0);
    EXPECT_EQ(g.Lv().score, kStompPoints);
    EXPECT_EQ(g.stomps, 1);
    g.Steps(31);   // its Lifetime removes it
    EXPECT_FALSE(slime.is_alive());
}

// spikes and falling off the map lose
TEST(HillHopper, SpikesAndFallingLose) {
    Game g;
    int col = -1, row = -1;
    for (int r = 0; r < g.Lv().map->height && col < 0; r++)
        for (int c = 0; c < g.Lv().map->width && col < 0; c++)
            if (R36GetTile(g.Lv().decor, c, r) == kSpikeTile) col = c, row = r;
    ASSERT_TRUE(col >= 0);
    g.Pos(g.Hero()) = {col * 32.0f + 16, row * 32.0f + 4};
    g.Steps(1);
    EXPECT_TRUE(g.Lv().lost);

    Game g2;
    g2.Pos(g2.Hero()) = {200, g2.Lv().map->heightPixels + 60};
    g2.Steps(1);
    EXPECT_TRUE(g2.Lv().lost);
}

// slimes turn around at walls and at the ends of the level
TEST(HillHopper, SlimesTurnAtWallsAndEnds) {
    Game g;
    bool turned = false;
    for (int i = 0; i < 1200 && !turned; i++) {
        g.Steps(1);
        g.world.each([&](const Patrol &p) { turned = turned || p.dir > 0; });
    }
    EXPECT_TRUE(turned);
}

// reaching the goal wins, and the hero stops
TEST(HillHopper, GoalWinsAndHeroStops) {
    Game g;
    g.Pos(g.Hero()) = g.Pos(g.First<Goal>());
    g.Hold(R36_RIGHT);
    g.Steps(2);
    EXPECT_TRUE(g.Lv().won);
    EXPECT_EQ(g.wins, 1);
    EXPECT_NEAR(g.Body(g.Hero()).vx, 0, 0.01);
}

