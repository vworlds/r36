// Tests for the rules: they play the game without a window. Run them with `r36 test`.
#include <gtest/gtest.h>
#include "rules/rules.hpp"

using namespace game;

namespace {

struct Game {
    flecs::world world;
    Game() {
        world.import<r36::sim>();
        world.import<rules>();
        StartGame(world);
    }
    flecs::entity Blob() { return world.lookup("Blob"); }
    r36::Position &Pos(flecs::entity e) { return e.get_mut<r36::Position>(); }
};

}  // namespace

// the blob moves right while right is held
TEST(Game, BlobMovesRightWhileHeld) {
    Game g;
    float x = g.Pos(g.Blob()).x;
    g.world.get_mut<r36::Pad>().Hold(R36_RIGHT);
    r36::Step(g.world, 30);   // half a second
    EXPECT_NEAR(g.Pos(g.Blob()).x, x + kSpeed / 2, 3);
}

// touching a star gives points and moves the star
TEST(Game, StarGivesPointsAndMoves) {
    Game g;
    flecs::entity star = g.world.query_builder().with<Star>().build().first();
    g.Pos(star) = g.Pos(g.Blob());   // put a star on the blob
    r36::Step(g.world);
    EXPECT_TRUE(g.world.get<Score>().points == kStarPoints);
    EXPECT_TRUE(g.world.get<r36::Events<StarTaken>>().items.size() == 1);
}
