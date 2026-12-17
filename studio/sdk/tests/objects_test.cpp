// The drawing module's 2D objects (sprites, labels) live exactly as long as their entities. CreateSprites makes the
// object at once and sets the entity's handle with a command: when a command queued earlier in the same frame
// destroys the entity, that set is dropped, and the object must still go (it used to leak and stay on screen).
#include <gtest/gtest.h>

#include "r36_ecs.hpp"
#include "../src/r36_internal.h"

namespace {

struct DiesThisFrame {};

}  // namespace

TEST(Objects, SpriteGoesWithItsEntity) {
    flecs::world world;
    world.import<r36::drawing>();
    int before = R36InternalObjectCount();
    flecs::entity e = world.entity().set(r36::Position{10, 20}).set(r36::Sprite{});
    r36::Step(world);
    EXPECT_EQ(R36InternalObjectCount(), before + 1);
    e.destruct();
    r36::Step(world);
    EXPECT_EQ(R36InternalObjectCount(), before);
}

TEST(Objects, EntityDestroyedTheFrameItsSpriteIsMade) {
    flecs::world world;
    world.import<r36::drawing>();
    // A game system, earlier in the frame, that destroys new entities (a command, merged after the frame's systems).
    world.system("Kill").kind(flecs::OnUpdate).with<DiesThisFrame>().each([](flecs::entity e) { e.destruct(); });
    int before = R36InternalObjectCount();
    world.entity().set(r36::Position{1, 2}).set(r36::Sprite{}).add<DiesThisFrame>();
    world.entity().set(r36::Position{1, 2}).set(r36::Label{"hi"}).add<DiesThisFrame>();
    r36::Step(world);   // the sprite and label are made, the entities die in the same merge
    r36::Step(world);   // the next frame drops the objects nobody holds
    EXPECT_EQ(R36InternalObjectCount(), before);
}

TEST(Objects, KeptObjectsStay) {
    flecs::world world;
    world.import<r36::drawing>();
    int before = R36InternalObjectCount();
    for (int i = 0; i < 5; i++) world.entity().set(r36::Position{(float)i, 0}).set(r36::Sprite{});
    for (int i = 0; i < 3; i++) r36::Step(world);
    EXPECT_EQ(R36InternalObjectCount(), before + 5);
}
