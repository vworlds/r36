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

// Tile objects (Insert Tile) take their tile's class and properties from the tileset; tiles animate.
namespace {

const char *kTileMap = R"({
  "type": "map", "orientation": "orthogonal", "width": 4, "height": 4, "tilewidth": 16, "tileheight": 16,
  "infinite": false,
  "tilesets": [{"firstgid": 1, "name": "t", "tilewidth": 16, "tileheight": 16, "tilecount": 4, "columns": 4,
    "image": "r36-tiled-test.png", "imagewidth": 64, "imageheight": 16, "margin": 0, "spacing": 0,
    "tiles": [
      {"id": 1, "type": "Coin", "properties": [{"name": "points", "type": "int", "value": 10},
                                              {"name": "sound", "type": "string", "value": "coin"}],
       "animation": [{"tileid": 1, "duration": 100}, {"tileid": 2, "duration": 300}]}
    ]}],
  "layers": [{"type": "objectgroup", "name": "things", "x": 0, "y": 0, "objects": [
    {"id": 1, "name": "plain", "gid": 2, "x": 0, "y": 16, "width": 16, "height": 16},
    {"id": 2, "name": "special", "class": "BigCoin", "gid": 2147483650, "x": 0, "y": 16, "width": 16, "height": 16,
     "properties": [{"name": "points", "type": "int", "value": 50}]}
  ]}]
})";

R36Tilemap *LoadTileMap() {
    Image img = GenImageColor(64, 16, RED);
    ExportImage(img, "/tmp/r36-tiled-test.png");
    UnloadImage(img);
    FILE *f = fopen("/tmp/r36-tiled-tiles.tmj", "w");
    fputs(kTileMap, f);
    fclose(f);
    return R36LoadTilemap("/tmp/r36-tiled-tiles.tmj");
}

}  // namespace

TEST(Tiled, ATileObjectTakesItsTilesClassAndProperties) {
    R36Tilemap *map = LoadTileMap();
    ASSERT_NE(map, nullptr);
    R36MapObject plain = Find(map, "plain");
    EXPECT_EQ(plain.tile, 2);
    EXPECT_STREQ(plain.className, "Coin");
    EXPECT_EQ(R36PropInt(plain.props, "points", 0), 10);
    EXPECT_STREQ(R36PropString(plain.props, "sound", ""), "coin");
    EXPECT_FALSE(plain.flipX);
}

TEST(Tiled, ATileObjectsOwnClassAndPropertiesWin) {
    R36Tilemap *map = LoadTileMap();
    ASSERT_NE(map, nullptr);
    R36MapObject special = Find(map, "special");
    EXPECT_EQ(special.tile, 2);
    EXPECT_TRUE(special.flipX);   // gid with the horizontal flip bit
    EXPECT_STREQ(special.className, "BigCoin");
    EXPECT_EQ(R36PropInt(special.props, "points", 0), 50);
    EXPECT_STREQ(R36PropString(special.props, "sound", ""), "coin");   // the rest still from the tile
}

namespace {

// Polygons (closed) and polylines (open): points relative to (x, y), turned around it.
const char *kShapeMap = R"({
  "type": "map", "orientation": "orthogonal", "width": 20, "height": 20, "tilewidth": 32, "tileheight": 32,
  "infinite": false, "tilesets": [],
  "layers": [{"type": "objectgroup", "name": "areas", "x": 0, "y": 0, "objects": [
    {"id": 1, "name": "path", "x": 100, "y": 50, "polyline": [{"x": 0, "y": 0}, {"x": 60, "y": 0}, {"x": 60, "y": 40}]},
    {"id": 2, "name": "field", "x": 200, "y": 200, "polygon": [{"x": 0, "y": 0}, {"x": 100, "y": 0}, {"x": 0, "y": 100}]},
    {"id": 3, "name": "turned", "x": 0, "y": 0, "rotation": 90, "polygon": [{"x": 0, "y": 0}, {"x": 10, "y": 0}, {"x": 0, "y": 10}]},
    {"id": 4, "name": "door", "x": 300, "y": 300, "width": 40, "height": 20},
    {"id": 5, "name": "pond", "x": 400, "y": 400, "width": 100, "height": 50, "ellipse": true}
  ]}]
})";

R36Tilemap *LoadShapeMap() {
    FILE *f = fopen("/tmp/r36-tiled-shapes.tmj", "w");
    fputs(kShapeMap, f);
    fclose(f);
    return R36LoadTilemap("/tmp/r36-tiled-shapes.tmj");
}

}  // namespace

TEST(Tiled, PolylinesAndPolygonsGiveTheirPointsInWorldPixels) {
    R36Tilemap *map = LoadShapeMap();
    ASSERT_NE(map, nullptr);
    R36MapObject path = Find(map, "path"), field = Find(map, "field"), turned = Find(map, "turned");
    EXPECT_EQ(path.shape, R36_SHAPE_POLYLINE);
    ASSERT_EQ(path.pointCount, 3);
    EXPECT_FLOAT_EQ(path.points[1].x, 160);
    EXPECT_FLOAT_EQ(path.points[2].y, 90);
    EXPECT_EQ(field.shape, R36_SHAPE_POLYGON);
    EXPECT_EQ(field.pointCount, 3);
    ASSERT_EQ(turned.pointCount, 3);   // turned 90 degrees clockwise around (0, 0): (10, 0) goes to (0, 10)
    EXPECT_NEAR(turned.points[1].x, 0, 1e-4);
    EXPECT_NEAR(turned.points[1].y, 10, 1e-4);
    EXPECT_EQ(Find(map, "door").pointCount, 0);
}

TEST(Tiled, MapObjectContainsTellsInsideFromOutside) {
    R36Tilemap *map = LoadShapeMap();
    ASSERT_NE(map, nullptr);
    R36MapObject field = Find(map, "field"), path = Find(map, "path"), door = Find(map, "door"), pond = Find(map, "pond");
    EXPECT_TRUE(R36MapObjectContains(&field, 220, 220));
    EXPECT_FALSE(R36MapObjectContains(&field, 290, 290));   // past the slanted side
    EXPECT_FALSE(R36MapObjectContains(&path, 130, 50));     // a polyline has no inside
    EXPECT_TRUE(R36MapObjectContains(&door, 320, 310));
    EXPECT_FALSE(R36MapObjectContains(&door, 345, 310));
    EXPECT_TRUE(R36MapObjectContains(&pond, 450, 425));
    EXPECT_FALSE(R36MapObjectContains(&pond, 402, 402));    // inside the box, outside the oval
}
