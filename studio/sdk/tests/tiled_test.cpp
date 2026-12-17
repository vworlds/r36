// Tiled objects turned in the editor: R36MapObjects keeps the box around the object's centre, and SpawnMapObjects
// gives entities that centre, the angle (ObjectSize.angle) and Box2D bodies that start turned.
#include <gtest/gtest.h>

#include <cstdio>

#include "r36_box2d.hpp"
#include "vphysics/queries.h"

namespace {

// Tiled turns an object around its origin: the top-left of a rectangle, the bottom-left of a tile object (gid).
const char *kMap = R"({
  "type": "map", "orientation": "orthogonal", "width": 20, "height": 20, "tilewidth": 32, "tileheight": 32,
  "infinite": false, "tilesets": [],
  "layers": [{"type": "objectgroup", "name": "things", "x": 0, "y": 0, "objects": [
    {"id": 1, "name": "flat", "class": "Plank", "x": 100, "y": 100, "width": 40, "height": 20, "rotation": 0},
    {"id": 2, "name": "turned", "class": "Plank", "x": 100, "y": 100, "width": 40, "height": 20, "rotation": 90},
    {"id": 3, "name": "tile", "class": "Plank", "gid": 1, "x": 200, "y": 300, "width": 32, "height": 32, "rotation": 0},
    {"id": 4, "name": "tileTurned", "class": "Plank", "gid": 1, "x": 200, "y": 300, "width": 32, "height": 32, "rotation": 90},
    {"id": 5, "name": "slanted", "class": "Crate", "x": 300, "y": 100, "width": 20, "height": 20, "rotation": 30}
  ]}]
})";

R36Tilemap *LoadMap() {
    const char *path = "/tmp/r36-tiled-test.tmj";
    FILE *f = fopen(path, "w");
    fputs(kMap, f);
    fclose(f);
    return R36LoadTilemap(path);
}

bool SomethingAt(const flecs::world &world, float x, float y) {
    return !vphysics::overlap_shape(world, vphysics::circle_shape(r36::ToMetres(world, x, y), 0.01)).empty();
}

R36MapObject Find(R36Tilemap *map, const char *name) {
    R36MapObject o{};
    EXPECT_TRUE(R36FindMapObject(map, name, &o)) << name;
    return o;
}

}  // namespace

TEST(Tiled, AnUnturnedObjectIsWhereTiledDrawsIt) {
    R36Tilemap *map = LoadMap();
    ASSERT_NE(map, nullptr);
    R36MapObject flat = Find(map, "flat"), tile = Find(map, "tile");
    EXPECT_FLOAT_EQ(flat.x, 100);
    EXPECT_FLOAT_EQ(flat.y, 100);
    EXPECT_FLOAT_EQ(flat.rotation, 0);
    EXPECT_FLOAT_EQ(tile.x, 200);
    EXPECT_FLOAT_EQ(tile.y, 268);   // a tile object's y is its bottom
}

TEST(Tiled, ATurnedObjectKeepsItsBoxAroundItsCentre) {
    R36Tilemap *map = LoadMap();
    ASSERT_NE(map, nullptr);
    // 40x20 turned 90° clockwise around its top-left (100, 100): it covers x 80..100, y 100..140
    R36MapObject turned = Find(map, "turned");
    EXPECT_FLOAT_EQ(turned.rotation, 90);
    EXPECT_NEAR(turned.x + turned.width / 2, 90, 1e-3);
    EXPECT_NEAR(turned.y + turned.height / 2, 120, 1e-3);
    EXPECT_FLOAT_EQ(turned.width, 40);   // the box before turning
    // a 32x32 tile turned 90° around its bottom-left (200, 300): it covers x 200..232, y 300..332
    R36MapObject tile = Find(map, "tileTurned");
    EXPECT_NEAR(tile.x + tile.width / 2, 216, 1e-3);
    EXPECT_NEAR(tile.y + tile.height / 2, 316, 1e-3);
}

TEST(Tiled, SpawnedEntitiesGetTheCentreAndTheAngle) {
    R36Tilemap *map = LoadMap();
    ASSERT_NE(map, nullptr);
    flecs::world world;
    world.import<r36::sim>();
    world.prefab("Plank");
    world.prefab("Crate");
    EXPECT_EQ(r36::SpawnMapObjects(world, map, "things"), 5);
    flecs::entity turned = world.lookup("turned");
    ASSERT_TRUE(turned);
    EXPECT_NEAR(turned.get<r36::Position>().x, 90, 1e-3);
    EXPECT_NEAR(turned.get<r36::Position>().y, 120, 1e-3);
    EXPECT_FLOAT_EQ(turned.get<r36::ObjectSize>().angle, 90);
    EXPECT_FLOAT_EQ(turned.get<r36::ObjectSize>().w, 40);
    EXPECT_FLOAT_EQ(world.lookup("flat").get<r36::ObjectSize>().angle, 0);
}

TEST(Tiled, Box2DBodiesStartTurnedOnce) {
    R36Tilemap *map = LoadMap();
    ASSERT_NE(map, nullptr);
    flecs::world world;
    world.import<r36::box2d>();
    world.set(r36::Gravity{0, 0});
    world.prefab("Plank").set(r36::RigidBody{.kind = r36::BodyKind::Static}).set(r36::Collider{});
    world.prefab("Crate").set(r36::RigidBody{}).set(r36::Collider{});
    r36::SpawnMapObjects(world, map, "things");
    r36::Step(world, 3);
    flecs::entity plank = world.lookup("turned"), crate = world.lookup("slanted");
    EXPECT_FLOAT_EQ(plank.get<r36::RigidBody>().angle, 90);
    EXPECT_NEAR(crate.get<r36::RigidBody>().angle, 30, 0.5) << "a moving body is not turned twice";
    // the turned plank is 20 wide and 40 tall now: something at x 90, y 135 is inside it
    EXPECT_TRUE(SomethingAt(world, 90, 135));
    EXPECT_FALSE(SomethingAt(world, 106, 126)) << "where the unturned plank would reach";
}
