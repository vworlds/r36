// Many worlds in one program, as in every game's tests (a world per test). Flecs' C++ API keeps the id of each
// component type; r36 builds Flecs with FLECS_MULTI_WORLD so those ids are per world (sdk/cmake/r36.cmake).
// Without it, a world that imports modules in another order than an earlier world could give two types the same
// id: importing r36::box2d after a world that imported only r36::sim aborted inside Flecs.
#include <gtest/gtest.h>

#include "r36_box2d.hpp"

namespace {

struct Thing {
    int n = 0;
};

// A game module of its own, like a game's rules.
struct game_rules {
    explicit game_rules(flecs::world &world) {
        world.module<game_rules>();
        world.import<r36::sim>();
        world.component<Thing>();
    }
};

}  // namespace

TEST(Worlds, SimThenBox2D) {
    {
        flecs::world world;
        world.import<r36::sim>();
        r36::Step(world);
    }
    flecs::world world;
    world.import<r36::box2d>();
    r36::Step(world);
    EXPECT_TRUE(world.has<r36::Impacts>());
}

TEST(Worlds, Box2DThenSim) {
    {
        flecs::world world;
        world.import<r36::box2d>();
        r36::Step(world);
    }
    flecs::world world;
    world.import<r36::sim>();
    r36::Step(world);
    EXPECT_TRUE(world.has<r36::Pad>());
}

// Types registered in different orders in two worlds that live at the same time keep their own ids.
TEST(Worlds, TwoWorldsAtOnceInDifferentOrders) {
    flecs::world a, b;
    a.import<game_rules>();
    b.import<r36::box2d>();
    b.import<game_rules>();
    flecs::entity ea = a.entity().set(Thing{1}).set(r36::Position{1, 2});
    flecs::entity eb = b.entity().set(Thing{2}).set(r36::Position{3, 4});
    r36::Step(a);
    r36::Step(b);
    EXPECT_EQ(ea.get<Thing>().n, 1);
    EXPECT_EQ(eb.get<Thing>().n, 2);
    EXPECT_EQ(ea.get<r36::Position>().x, 1);
    EXPECT_EQ(eb.get<r36::Position>().x, 3);
}

// A Box2D body falls in a world made after many others (the ids of vphysics' components are per world too).
TEST(Worlds, Box2DWorksInALaterWorld) {
    for (int i = 0; i < 3; i++) {
        flecs::world other;
        other.import<r36::sim>();
    }
    flecs::world world;
    world.import<r36::box2d>();
    world.set(r36::Gravity{0, 600});
    flecs::entity box = world.entity()
        .set(r36::Position{100, 100})
        .set(r36::RigidBody{})
        .set(r36::Collider{.w = 32, .h = 32});
    r36::Step(world, 60);
    EXPECT_GT(box.get<r36::Position>().y, 300) << "it fell for a second";
}
