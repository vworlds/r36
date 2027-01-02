// The 2D layer without a window (no drawing): colliders whose callbacks change the world, one-shot animations of
// Flecs sprites, and small things that used to crash on bad arguments.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "r36_ecs.hpp"
#include "../src/r36_internal.h"

// from src/world2d_internal.h (a C header)
extern "C" {
struct TileLayerImpl;
bool W2PieceEmpty(const TileLayerImpl *tl, int tx, int ty);
unsigned char W2CellKind(const unsigned char *px, int stride, Color bg);
}

namespace {

const float kFrame = 1 / 60.0f;

R36Group *group;
int hits, otherHits;

void GrowGroup(R36Sprite *, R36Sprite *) {   // e.g. an enemy that splits when it is hit
    hits++;
    for (int i = 0; i < 200; i++) R36GroupAdd(group, R36AddZone(5000 + i * 10.0f, 5000, 4, 4));
}

void DropGroup(R36Sprite *, R36Sprite *) {
    hits++;
    R36Destroy(group);
    group = nullptr;
}

void CountOther(R36Sprite *, R36Sprite *) { otherHits++; }

void Sweep(std::initializer_list<R36Sprite *> sprites) {   // leave the shared 2D layer as it was
    for (R36Sprite *s : sprites) R36Destroy(s);
    R36World2DUpdate(kFrame);
}

// Every test starts from an empty 2D layer (and leaves one).
class Layer2D : public ::testing::Test {
   protected:
    void SetUp() override { R36World2DReset(); }
    void TearDown() override { R36World2DReset(); }
};

}  // namespace

// A hit callback that adds sprites to the group being looped over: the group's list moves (realloc), and the loop
// used to keep reading the old one.
TEST_F(Layer2D, AHitCallbackMayGrowItsGroup) {
    int before = R36InternalObjectCount();
    R36Sprite *player = R36AddZone(0, 0, 10, 10);
    group = R36AddGroup();
    for (int i = 0; i < 3; i++) R36GroupAdd(group, R36AddZone(2, 2, 10, 10));
    hits = 0;
    R36AddOverlap(player, group, GrowGroup);
    R36World2DUpdate(kFrame);
    EXPECT_EQ(hits, 3) << "the three that overlap, once each; the new ones are far away";
    EXPECT_EQ(R36GroupCount(group), 603);
    for (int i = R36GroupCount(group) - 1; i >= 0; i--) R36Destroy(R36GroupGet(group, i));
    Sweep({player});
    R36Destroy(group);
    EXPECT_EQ(R36InternalObjectCount(), before);
}

// A hit callback that destroys its own group (the collider goes with it): the loop stops there, and the collider
// that takes its place in the list still runs this step.
TEST_F(Layer2D, AHitCallbackMayDestroyItsGroup) {
    R36Sprite *player = R36AddZone(0, 0, 10, 10);
    R36Sprite *one = R36AddZone(2, 2, 10, 10), *two = R36AddZone(3, 3, 10, 10), *wall = R36AddZone(4, 4, 10, 10);
    group = R36AddGroup();
    R36GroupAdd(group, one);
    R36GroupAdd(group, two);
    hits = otherHits = 0;
    R36AddOverlap(player, group, DropGroup);
    R36AddOverlap(player, wall, CountOther);
    R36World2DUpdate(kFrame);
    EXPECT_EQ(hits, 1);
    EXPECT_EQ(otherHits, 1);
    Sweep({player, one, two, wall});
}

// A Sprite's animation that does not loop plays once and stays on its last frame (SyncSprites used to call R36Play
// every frame, which starts a finished animation again: one-shot animations looped).
TEST_F(Layer2D, AOneShotAnimationOfAnEntityPlaysOnce) {
    Image strip = GenImageColor(64, 16, WHITE);
    R36AddSheet("layer2d_strip", strip, 16, 16);   // 4 frames
    UnloadImage(strip);
    R36AddAnim("layer2d_once", "layer2d_strip", 0, 3, 60, 0);
    {
        flecs::world world;
        world.import<r36::drawing>();
        flecs::entity e = world.entity().set(r36::Position{0, 0}).set(r36::Sprite{.sheet = "layer2d_strip", .anim = "layer2d_once"});
        bool done = false;
        for (int i = 0; i < 30; i++) {
            r36::Step(world);
            R36World2DUpdate(kFrame);
            R36Sprite *s = r36::SpriteOf(e);
            ASSERT_NE(s, nullptr);
            if (done) {
                EXPECT_TRUE(R36AnimDone(s)) << "frame " << i;
                EXPECT_EQ(s->frame, 3) << "frame " << i;
            }
            done = done || R36AnimDone(s);
        }
        EXPECT_TRUE(done);
        // another key, then the first again: it plays again
        e.get_mut<r36::Sprite>().anim = nullptr;
        r36::Step(world);
        e.get_mut<r36::Sprite>().anim = "layer2d_once";
        r36::Step(world);
        EXPECT_FALSE(R36AnimDone(r36::SpriteOf(e)));
        EXPECT_EQ(r36::SpriteOf(e)->frame, 0);
    }
    R36World2DUpdate(kFrame);
}

// Texts have no size without a window, and asking does not crash (no fonts or textures there).
TEST_F(Layer2D, TextsWithoutAWindow) {
    R36Text *t = R36AddText(0, 0, "hello", R36TextStyle{});
    EXPECT_EQ(R36TextWidth(t), 0);
    EXPECT_EQ(R36TextHeight(t), 0);
    R36SetText(t, "a longer text");   // measuring again after a change: still safe, no GPU work
    EXPECT_EQ(R36TextWidth(t), 0);
    R36World2DUpdate(kFrame);
    R36Destroy(t);
    R36World2DUpdate(kFrame);
}

// Saving: every test in a folder of its own, as a game's is.
struct InItsOwnFolder {
    std::string before = GetWorkingDirectory();
    char dir[32] = "/tmp/r36-save-test-XXXXXX";
    InItsOwnFolder() {
        EXPECT_NE(mkdtemp(dir), nullptr);
        EXPECT_EQ(chdir(dir), 0);
    }
    ~InItsOwnFolder() {
        EXPECT_EQ(chdir(before.c_str()), 0);
        EXPECT_EQ(system((std::string("rm -rf ") + dir).c_str()), 0);
    }
};

static std::string LoadString(const char *name) {
    int size = -1;
    char *data = (char *)R36LoadFile(name, &size);
    std::string s = data ? std::string(data, (size_t)size) : "(nothing)";
    if (data) EXPECT_EQ(data[size], 0);   // a text is a string
    else EXPECT_EQ(size, 0);
    free(data);
    return s;
}

TEST_F(Layer2D, SavedFilesComeBackUntilDeleted) {
    InItsOwnFolder folder;
    EXPECT_EQ(LoadString("run.bin"), "(nothing)");
    EXPECT_TRUE(R36DeleteFile("run.bin"));   // nothing to delete: fine
    std::string big(300000, 'x');
    big[1000] = 0;   // any bytes, not only text
    big[1001] = (char)0xff;
    EXPECT_TRUE(R36SaveFile("run.bin", big.data(), (int)big.size()));
    EXPECT_TRUE(R36SaveFile("ghosts/cup-1/track_2.bin", "abc", 3));   // folders are made
    EXPECT_EQ(LoadString("run.bin"), big);
    EXPECT_TRUE(FileExists("saves/ghosts/cup-1/track_2.bin"));
    EXPECT_TRUE(R36SaveFile("run.bin", "shorter", 7));
    EXPECT_EQ(LoadString("run.bin"), "shorter");
    EXPECT_TRUE(R36SaveFile("run.bin", nullptr, 0));   // an empty file is a file
    EXPECT_EQ(LoadString("run.bin"), "");
    void *noSize = R36LoadFile("ghosts/cup-1/track_2.bin", nullptr);   // size may be NULL
    EXPECT_NE(noSize, nullptr);
    free(noSize);
    EXPECT_TRUE(R36DeleteFile("run.bin"));
    EXPECT_EQ(LoadString("run.bin"), "(nothing)");
    EXPECT_EQ(LoadString("ghosts/cup-1/track_2.bin"), "abc");
    EXPECT_TRUE(R36DeleteFile("ghosts/cup-1/track_2.bin"));
    EXPECT_EQ(system("find saves -type f | grep -q ."), 256) << "no file left behind, no .tmp either";
}

TEST_F(Layer2D, SaveNamesStayInsideSaves) {
    InItsOwnFolder folder;
    std::string longName(97, 'a');
    for (const char *bad : {(const char *)nullptr, "", "../up", "a/../../up", "/tmp/x", "a b", "a//b", "folder/", "x.tmp", "a\\b", "ñ", longName.c_str()}) {
        EXPECT_FALSE(R36SaveFile(bad, "x", 1)) << (bad ? bad : "(null)");
        EXPECT_EQ(R36LoadFile(bad, nullptr), nullptr);
        EXPECT_FALSE(R36DeleteFile(bad));
        EXPECT_FALSE(R36SaveJson(bad, cJSON_CreateObject()));
        EXPECT_EQ(R36LoadJson(bad), nullptr);
    }
    EXPECT_FALSE(R36SaveFile("run.bin", nullptr, 5));
    EXPECT_FALSE(R36SaveFile("run.bin", "x", -1));
    EXPECT_FALSE(DirectoryExists("saves") && system("find saves -type f | grep -q .") == 0);
    EXPECT_FALSE(FileExists("up"));
}

TEST_F(Layer2D, AFailedSaveKeepsTheLastOne) {
    InItsOwnFolder folder;
    ASSERT_TRUE(R36SaveFile("run.bin", "first", 5));
    ASSERT_EQ(mkdir("saves/run.bin.tmp", 0755), 0);   // the new one cannot be written
    EXPECT_FALSE(R36SaveFile("run.bin", "second", 6));
    EXPECT_EQ(LoadString("run.bin"), "first");
    ASSERT_EQ(rmdir("saves/run.bin.tmp"), 0);
    EXPECT_TRUE(R36SaveFile("run.bin", "second", 6));
    EXPECT_EQ(LoadString("run.bin"), "second");
}

TEST_F(Layer2D, JsonSavesComeBack) {
    InItsOwnFolder folder;
    EXPECT_EQ(R36LoadJson("save"), nullptr);
    EXPECT_EQ(R36JsonInt(nullptr, "best", 7), 7);   // no save yet: the fallbacks
    cJSON *save = cJSON_CreateObject();
    cJSON_AddNumberToObject(save, "best", 1200);
    cJSON_AddNumberToObject(save, "low", -3);
    cJSON_AddBoolToObject(save, "sound", true);
    cJSON_AddBoolToObject(save, "hints", false);
    cJSON_AddStringToObject(save, "said", "¡Continúa! 100%");
    int stars[200];
    for (int i = 0; i < 200; i++) {   // far more values than the old 64 names
        stars[i] = i % 4;
        cJSON_AddNumberToObject(save, TextFormat("stars_%d", i), i);
    }
    cJSON_AddItemToObject(save, "stars", cJSON_CreateIntArray(stars, 200));
    EXPECT_TRUE(R36SaveJson("save", save));   // (and frees it: the leak checker of r36 test --asan sees that)
    EXPECT_TRUE(FileExists("saves/save.json"));
    cJSON *back = R36LoadJson("save");
    ASSERT_NE(back, nullptr);
    EXPECT_EQ(R36JsonInt(back, "best", 0), 1200);
    EXPECT_EQ(R36JsonInt(back, "low", 0), -3);
    EXPECT_EQ(R36JsonInt(back, "sound", 0), 1);
    EXPECT_EQ(R36JsonInt(back, "hints", 1), 0);
    EXPECT_EQ(R36JsonInt(back, "stars_199", 0), 199);
    EXPECT_EQ(R36JsonInt(back, "missing", 42), 42);
    EXPECT_EQ(R36JsonInt(back, "said", 42), 42);   // not a number
    EXPECT_EQ(R36JsonInt(back, nullptr, 42), 42);
    EXPECT_STREQ(cJSON_GetStringValue(cJSON_GetObjectItem(back, "said")), "¡Continúa! 100%");
    EXPECT_EQ(cJSON_GetArraySize(cJSON_GetObjectItem(back, "stars")), 200);
    cJSON_Delete(back);
    back = R36LoadJson("save.json");   // the same file
    EXPECT_EQ(R36JsonInt(back, "best", 0), 1200);
    cJSON_Delete(back);
    EXPECT_FALSE(R36SaveJson("save", nullptr));   // nothing to write: the last save stays
    ASSERT_TRUE(R36SaveFile("broken.json", "{\"best\": 12", 11));
    EXPECT_EQ(R36LoadJson("broken"), nullptr);
    EXPECT_TRUE(R36DeleteFile("save.json"));
    EXPECT_EQ(R36LoadJson("save"), nullptr);
}

TEST_F(Layer2D, ACharacterIsSavedLikeAnyFile) {
    InItsOwnFolder folder;
    R36Character hero = R36NewCharacter(), back = R36NewCharacter();
    R36Equip(&hero, "axe");
    char *json = R36CharacterToJson(&hero);
    ASSERT_NE(json, nullptr);
    EXPECT_TRUE(R36SaveFile("hero.json", json, (int)strlen(json)));
    free(json);
    json = (char *)R36LoadFile("hero.json", nullptr);
    ASSERT_NE(json, nullptr);
    EXPECT_TRUE(R36CharacterFromJson(&back, json));
    free(json);
    EXPECT_STREQ(R36Equipped(&back, R36_SLOT_HAND), "axe");
}

// What is outside the view is not drawn, nor counted in `screens=`.
TEST(Render2D, HowMuchOfAQuadIsInTheView) {
    auto in = [](float x, float y, float w, float h) {
        const Vector2 p[4] = {{x, y}, {x, y + h}, {x + w, y + h}, {x + w, y}};
        return R36InternalInView(p, 640, 480);
    };
    EXPECT_FLOAT_EQ(in(10, 10, 100, 100), 1);
    EXPECT_FLOAT_EQ(in(0, 0, 640, 480), 1);
    EXPECT_FLOAT_EQ(in(-50, 0, 100, 100), 0.5f);
    EXPECT_FLOAT_EQ(in(590, 430, 100, 100), 0.25f);
    EXPECT_FLOAT_EQ(in(-640, -480, 1920, 1440), 1.0f / 9);   // around the view: it is drawn
    EXPECT_FLOAT_EQ(in(-100, 0, 100, 100), 0);
    EXPECT_FLOAT_EQ(in(640, 0, 100, 100), 0);
    EXPECT_FLOAT_EQ(in(0, 480, 100, 100), 0);
    EXPECT_FLOAT_EQ(in(0, -500, 100, 100), 0);
    EXPECT_FLOAT_EQ(in(5, 5, 0, 10), 0);   // no size: nothing to see
    const Vector2 turned[4] = {{-20, 50}, {30, 100}, {80, 50}, {30, 0}};   // a corner is outside
    EXPECT_FLOAT_EQ(R36InternalInView(turned, 640, 480), 0.8f);
}

// A tileset without tilewidth/tileheight used to divide by zero.
TEST_F(Layer2D, ATilesetWithoutATileSize) {
    Image img = GenImageColor(32, 32, WHITE);
    ASSERT_TRUE(ExportImage(img, "/tmp/r36-layer2d-tiles.png"));
    UnloadImage(img);
    FILE *f = fopen("/tmp/r36-layer2d-test.tmj", "w");
    ASSERT_NE(f, nullptr);
    fputs(R"({"type": "map", "orientation": "orthogonal", "width": 2, "height": 2, "tilewidth": 32, "tileheight": 32,
              "tilesets": [{"firstgid": 1, "name": "broken", "image": "r36-layer2d-tiles.png"}],
              "layers": [{"type": "tilelayer", "name": "ground", "data": [1, 0, 0, 1]}]})", f);
    fclose(f);
    R36Tilemap *map = R36LoadTilemap("/tmp/r36-layer2d-test.tmj");
    ASSERT_NE(map, nullptr);
    EXPECT_EQ(map->width, 2);
}

// A map is freed when the next scene starts. A game that kept it (loaded in init, or in a global) gets NULL and a log
// line, not freed memory.
namespace {
void NoCreate(void) {}
const R36Scene kEmptyScene = {"empty", NoCreate, nullptr};
}  // namespace

TEST_F(Layer2D, AMapKeptAcrossSceneStartsIsRefused) {
    FILE *f = fopen("/tmp/r36-layer2d-stale.tmj", "w");
    ASSERT_NE(f, nullptr);
    fputs(R"({"type": "map", "orientation": "orthogonal", "width": 2, "height": 1, "tilewidth": 8, "tileheight": 8,
              "tilesets": [],
              "layers": [{"type": "tilelayer", "name": "ground", "data": [0, 0]},
                         {"type": "objectgroup", "name": "things", "objects": [{"id": 1, "name": "a", "x": 1, "y": 2}]}]})", f);
    fclose(f);
    R36Tilemap *map = R36LoadTilemap("/tmp/r36-layer2d-stale.tmj");
    ASSERT_NE(map, nullptr);
    R36MapObject objs[4];
    EXPECT_EQ(R36MapObjects(map, "things", objs, 4), 1);
    R36StartScene(&kEmptyScene, nullptr);
    R36World2DBeginFrame();
    EXPECT_EQ(R36AddTileLayer(map, "ground"), nullptr);
    EXPECT_EQ(R36MapObjects(map, "things", objs, 4), 0);
    EXPECT_FALSE(R36FindMapObject(map, "a", objs));
    EXPECT_EQ(R36MapProps(map), nullptr);
    R36Tilemap *fresh = R36LoadTilemap("/tmp/r36-layer2d-stale.tmj");   // a new load works
    ASSERT_NE(fresh, nullptr);
    EXPECT_EQ(R36MapObjects(fresh, "things", objs, 4), 1);
}

// A tool or test that loads many maps frees each one itself. The map's layers go with it, other maps stay, and the
// freed one is refused afterwards (and may be unloaded again).
TEST_F(Layer2D, AMapCanBeUnloaded) {
    FILE *f = fopen("/tmp/r36-layer2d-unload.tmj", "w");
    ASSERT_NE(f, nullptr);
    fputs(R"({"type": "map", "orientation": "orthogonal", "width": 2, "height": 1, "tilewidth": 8, "tileheight": 8,
              "tilesets": [], "properties": [{"name": "music", "type": "string", "value": "cave"}],
              "layers": [{"type": "tilelayer", "name": "ground", "data": [0, 0]},
                         {"type": "objectgroup", "name": "things", "objects": [{"id": 1, "name": "a", "x": 1, "y": 2}]}]})", f);
    fclose(f);
    R36Tilemap *first = R36LoadTilemap("/tmp/r36-layer2d-unload.tmj"), *second = R36LoadTilemap("/tmp/r36-layer2d-unload.tmj");
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    R36TileLayer *layer = R36AddTileLayer(first, "ground"), *kept = R36AddTileLayer(second, "ground");
    ASSERT_NE(layer, nullptr);
    R36UnloadTilemap(first);
    R36World2DBeginFrame();   // destroyed objects leave here
    R36MapObject objs[4];
    EXPECT_EQ(R36AddTileLayer(first, "ground"), nullptr);
    EXPECT_EQ(R36MapObjects(first, "things", objs, 4), 0);
    EXPECT_EQ(R36MapProps(first), nullptr);
    EXPECT_EQ(R36MapObjects(second, "things", objs, 4), 1);   // the other map is whole
    EXPECT_STREQ(R36PropString(R36MapProps(second), "music", ""), "cave");
    EXPECT_EQ(R36GetTile(kept, 1, 0), 0);
    EXPECT_EQ(kept->map, second);
    R36UnloadTilemap(first);   // again, and nothing: both are fine
    R36UnloadTilemap(nullptr);
    R36UnloadTilemap(second);
}

// A map that is not a file (downloaded, made while playing): its text, and the folder its tilesets are looked for from.
TEST_F(Layer2D, AMapIsLoadedFromText) {
    std::string dir = testing::TempDir() + "r36-maptext/";
    MakeDirectory(dir.c_str());
    Image img = GenImageColor(16, 8, WHITE);
    ASSERT_TRUE(ExportImage(img, (dir + "tiles.png").c_str()));
    UnloadImage(img);
    ASSERT_TRUE(SaveFileText((dir + "tiles.tsj").c_str(), const_cast<char *>(R"({"name": "t", "image": "tiles.png", "tilewidth": 8,
        "tileheight": 8, "tilecount": 2, "columns": 2, "tiles": [{"id": 1, "properties": [{"name": "collides", "type": "bool", "value": true}]}]})")));
    const char *text = R"({"type": "map", "orientation": "orthogonal", "width": 2, "height": 1, "tilewidth": 8, "tileheight": 8,
        "tilesets": [{"firstgid": 1, "source": "tiles.tsj"}],
        "layers": [{"type": "tilelayer", "name": "ground", "data": [1, 2]},
                   {"type": "objectgroup", "name": "things", "objects": [{"id": 1, "name": "door", "x": 3, "y": 4}]}]})";
    for (std::string folder : {dir, dir.substr(0, dir.size() - 1)}) {   // with and without the last /
        R36Tilemap *map = R36LoadTilemapText(text, folder.c_str());
        ASSERT_NE(map, nullptr);
        EXPECT_EQ(map->width, 2);
        R36TileLayer *ground = R36AddTileLayer(map, "ground");
        ASSERT_NE(ground, nullptr);
        EXPECT_EQ(R36GetTile(ground, 1, 0), 2);
        EXPECT_FALSE(R36TileSolid(ground, 0, 0));
        EXPECT_TRUE(R36TileSolid(ground, 1, 0));   // the tileset's file was found
        R36MapObject door;
        EXPECT_TRUE(R36FindMapObject(map, "door", &door));
        R36UnloadTilemap(map);
    }
    EXPECT_EQ(R36LoadTilemapText("{ not a map", dir.c_str()), nullptr);
    EXPECT_EQ(R36LoadTilemapText(nullptr, dir.c_str()), nullptr);
}

// The sheets made for a map's tile objects go with the map. Each restart (a death) used to leave one more per tileset,
// until the console had no memory left.
TEST_F(Layer2D, RestartingASceneDoesNotPileUpTilesetSheets) {
    Image img = GenImageColor(64, 32, WHITE);
    ASSERT_TRUE(ExportImage(img, "/tmp/r36-layer2d-restart.png"));
    UnloadImage(img);
    FILE *f = fopen("/tmp/r36-layer2d-restart.tmj", "w");
    ASSERT_NE(f, nullptr);
    fputs(R"({"type": "map", "orientation": "orthogonal", "width": 2, "height": 2, "tilewidth": 32, "tileheight": 32,
              "tilesets": [{"firstgid": 1, "name": "t", "image": "r36-layer2d-restart.png", "tilewidth": 32, "tileheight": 32,
                            "tilecount": 2, "columns": 2, "imagewidth": 64, "imageheight": 32}],
              "layers": [{"type": "objectgroup", "name": "things", "objects": [
                {"id": 1, "name": "crate", "gid": 2, "x": 0, "y": 32, "width": 32, "height": 32}]}]})", f);
    fclose(f);
    for (int life = 0; life < 4; life++) {
        R36StartScene(&kEmptyScene, nullptr);
        R36World2DBeginFrame();
        R36Tilemap *map = R36LoadTilemap("/tmp/r36-layer2d-restart.tmj");
        ASSERT_NE(map, nullptr);
        R36MapObject crate;
        ASSERT_TRUE(R36FindMapObject(map, "crate", &crate));
        for (int copy = 0; copy < 2; copy++) {
            R36Sprite *s = R36AddMapSprite(map, &crate);
            ASSERT_NE(s, nullptr);
            EXPECT_EQ(s->frame, 1);
        }
        float w = 0, h = 0;
        EXPECT_TRUE(R36SheetFrameSize("tileset#1", &w, &h));
        EXPECT_FLOAT_EQ(w, 32);
        EXPECT_FALSE(R36SheetFrameSize("tileset#2", &w, &h)) << "life " << life;
    }
}

// Overlaps and contacts with a tile layer: any non-empty tile of the layer counts.
namespace {
R36Tilemap *HazardMap() {
    FILE *f = fopen("/tmp/r36-layer2d-hazard.tmj", "w");
    if (!f) return nullptr;
    fputs(R"({"type": "map", "orientation": "orthogonal", "width": 4, "height": 1, "tilewidth": 8, "tileheight": 8,
              "tilesets": [], "layers": [{"type": "tilelayer", "name": "spikes", "data": [0, 1, 0, 0]}]})", f);
    fclose(f);
    return R36LoadTilemap("/tmp/r36-layer2d-hazard.tmj");
}
int hazardHits;
R36Sprite *hazardSprite;
void OnHazard(R36Sprite *s, R36Sprite *other) {
    if (!other) {
        hazardHits++;
        hazardSprite = s;
    }
}
}  // namespace

TEST_F(Layer2D, AnOverlapWithATileLayerReports) {
    R36Tilemap *map = HazardMap();
    ASSERT_NE(map, nullptr);
    R36TileLayer *spikes = R36AddTileLayer(map, "spikes");
    ASSERT_NE(spikes, nullptr);
    R36Sprite *near = R36AddZone(9, 0, 4, 4), *far = R36AddZone(20, 0, 4, 4);   // the tile is x 8..16
    hazardHits = 0;
    hazardSprite = nullptr;
    R36AddOverlap(near, spikes, OnHazard);
    R36AddOverlap(spikes, far, OnHazard);   // either order
    R36World2DUpdate(kFrame);
    EXPECT_EQ(hazardHits, 1);
    EXPECT_EQ(hazardSprite, near);
    far->x = 10;
    R36World2DUpdate(kFrame);
    EXPECT_EQ(hazardHits, 3) << "once per step for each sprite touching";
    Sweep({near, far, (R36Sprite *)spikes});
}

TEST_F(Layer2D, TileLayerColliderNoOpsLogOnce) {
    R36Tilemap *map = HazardMap();
    ASSERT_NE(map, nullptr);
    R36TileLayer *a = R36AddTileLayer(map, "spikes"), *b = R36AddTileLayer(map, "spikes");
    R36Sprite *noBody = R36AddZone(9, 0, 4, 4);
    R36AddCollider(a, b, nullptr);
    R36AddCollider(noBody, a, nullptr);
    for (int i = 0; i < 3; i++) R36World2DUpdate(kFrame);   // does not crash or loop; the log lines are one each
    Sweep({noBody, (R36Sprite *)a, (R36Sprite *)b});
}

TEST_F(Layer2D, ABodyOverTilesOfASceneryLayerGetsAContact) {
    R36Tilemap *map = HazardMap();
    ASSERT_NE(map, nullptr);
    flecs::world world;
    world.import<r36::sim>();
    flecs::entity layer = r36::SpawnTileLayer(world, map, "spikes", false);
    ASSERT_TRUE(layer);
    layer.add<r36::TileSensor>();
    flecs::entity in = world.entity().set(r36::Position{12, 4}).set(r36::Body{.w = 4, .h = 4});
    flecs::entity out = world.entity().set(r36::Position{28, 4}).set(r36::Body{.w = 4, .h = 4});
    r36::Step(world);
    int n = 0;
    for (const r36::Contact &c : world.get<r36::Contacts>().items) {
        if (c.b == layer) {
            n++;
            EXPECT_EQ(c.a, in);
            EXPECT_EQ(c.side, r36::Side::None);
        }
    }
    EXPECT_EQ(n, 1);
    (void)out;
    layer.destruct();
}

TEST_F(Layer2D, ADecorLayerWithoutTileSensorGivesNoContacts) {
    R36Tilemap *map = HazardMap();
    ASSERT_NE(map, nullptr);
    flecs::world world;
    world.import<r36::sim>();
    flecs::entity layer = r36::SpawnTileLayer(world, map, "spikes", false);
    ASSERT_TRUE(layer);
    world.entity().set(r36::Position{12, 4}).set(r36::Body{.w = 4, .h = 4});
    r36::Step(world);
    for (const r36::Contact &c : world.get<r36::Contacts>().items) EXPECT_NE(c.b, layer);
    layer.destruct();
}

// Text longer than the 255 bytes the object holds is cut at a character boundary (never inside a UTF-8 character).
TEST_F(Layer2D, LongTextIsCutAtACharacter) {
    std::string s;
    for (int i = 0; i < 200; i++) s += "é";   // 2 bytes each: 400 bytes
    R36Text *t = R36AddText(0, 0, s.c_str(), R36TextStyle{});
    size_t n = strlen(t->text);
    EXPECT_LE(n, sizeof t->text - 1);
    EXPECT_EQ(n % 2, 0u);   // whole characters only
    R36SetText(t, "%s", s.c_str());
    EXPECT_EQ(strlen(t->text) % 2, 0u);
    R36Destroy(t);
    R36World2DUpdate(kFrame);
}

// Bad names do not crash.
TEST_F(Layer2D, NullLayerNames) {
    FILE *f = fopen("/tmp/r36-layer2d-null.tmj", "w");
    ASSERT_NE(f, nullptr);
    fputs(R"({"type": "map", "orientation": "orthogonal", "width": 1, "height": 1, "tilewidth": 8, "tileheight": 8,
              "tilesets": [], "layers": [{"type": "tilelayer", "name": "ground", "data": [0]}]})", f);
    fclose(f);
    R36Tilemap *map = R36LoadTilemap("/tmp/r36-layer2d-null.tmj");
    ASSERT_NE(map, nullptr);
    EXPECT_EQ(R36AddTileLayer(map, nullptr), nullptr);
    EXPECT_EQ(R36MapObjects(map, nullptr, nullptr, 0), 0);
}

// A tween on a field of an object destroyed in the same frame is refused (the object is freed at the end of the frame).
TEST_F(Layer2D, TweenOnADestroyedObjectIsRefused) {
    R36Sprite *s = R36AddZone(0, 0, 4, 4);
    R36Destroy(s);
    EXPECT_EQ(R36TweenTo(&s->x, 10, 1, R36_EASE_LINEAR), nullptr);
    R36World2DUpdate(kFrame);
}

// R36World2DReset returns the layer to a fresh start (sheets, animations, objects, timers, colliders, scene).
TEST_F(Layer2D, ResetEmptiesTheLayer) {
    Image img = GenImageColor(32, 16, WHITE);
    R36AddSheet("reset-sheet", img, 16, 16);
    UnloadImage(img);
    R36AddAnim("reset-anim", "reset-sheet", 0, 1, 5, -1);
    R36Sprite *a = R36AddZone(0, 0, 4, 4), *b = R36AddZone(1, 1, 4, 4);
    R36AddCollider(a, b, nullptr);
    R36After(10, nullptr, nullptr);
    R36TweenTo(&a->x, 5, 1, R36_EASE_LINEAR);
    R36StartScene(&kEmptyScene, nullptr);
    R36World2DBeginFrame();
    EXPECT_TRUE(R36World2DActive());
    R36World2DReset();
    EXPECT_FALSE(R36World2DActive());
    EXPECT_EQ(R36InternalObjectCount(), 0);
    float w, h;
    EXPECT_FALSE(R36SheetFrameSize("reset-sheet", &w, &h));
    EXPECT_EQ(R36CurrentScene(), nullptr);
    R36World2DUpdate(kFrame);   // still runs on the empty layer
}

// Painted scenery: pieces (256x256) with no tile in them are not painted at all, so none may be missed.
TEST_F(Layer2D, OnlyPiecesNoTileTouchesAreEmpty) {
    std::string data;   // 24x24 tiles of 32: 3x3 pieces. One tile, in the corner of the middle piece (column 8, row 15)
    for (int i = 0; i < 24 * 24; i++) data += i == 15 * 24 + 8 ? "1," : "0,";
    data.pop_back();
    const auto load = [&](int tileW, int tileH) {
        Image img = GenImageColor(tileW, tileH, WHITE);   // (a tileset without its picture is left out)
        ExportImage(img, "/tmp/r36-layer2d-pieces.png");
        UnloadImage(img);
        FILE *f = fopen("/tmp/r36-layer2d-pieces.tmj", "w");
        fprintf(f, R"({"type": "map", "orientation": "orthogonal", "width": 24, "height": 24, "tilewidth": 32, "tileheight": 32,
                  "tilesets": [{"firstgid": 1, "name": "t", "image": "r36-layer2d-pieces.png", "imagewidth": %d, "imageheight": %d, "tilewidth": %d,
                  "tileheight": %d, "columns": 1, "tilecount": 1, "margin": 0, "spacing": 0}],
                  "layers": [{"type": "tilelayer", "name": "ground", "data": [%s]}]})", tileW, tileH, tileW, tileH, data.c_str());
        fclose(f);
        return R36AddTileLayer(R36LoadTilemap("/tmp/r36-layer2d-pieces.tmj"), "ground");
    };
    const auto empty = [](R36TileLayer *l, int x, int y) { return W2PieceEmpty((const TileLayerImpl *)l, x, y); };

    R36TileLayer *small = load(32, 32);
    ASSERT_NE(small, nullptr);
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 3; x++) EXPECT_EQ(empty(small, x, y), !(x == 1 && y == 1)) << x << "," << y;
    R36SetTile(small, 0, 0, 1);
    EXPECT_FALSE(empty(small, 0, 0)) << "a tile put there later";

    R36TileLayer *big = load(320, 320);   // from its cell it reaches up and to the right, over the next pieces
    ASSERT_NE(big, nullptr);
    for (const auto &[x, y] : {std::pair{1, 1}, {2, 1}, {1, 0}, {2, 0}}) EXPECT_FALSE(empty(big, x, y)) << x << "," << y;
    EXPECT_TRUE(empty(big, 1, 2)) << "nothing below it";
}

TEST_F(Layer2D, CellsAreEmptySeeThroughSolidOrBackground) {
    const Color bg = {24, 18, 20, 255};
    std::vector<Color> px(100 * 64);      // a cell of 64x64 in rows of 100: what is beside it does not count
    const auto fill = [&](Color c) {
        std::fill(px.begin(), px.end(), Color{9, 9, 9, 128});
        for (int y = 0; y < 64; y++) std::fill_n(px.begin() + y * 100, 64, c);
    };
    const auto kind = [&] { return (int)W2CellKind((const unsigned char *)px.data(), 100 * 4, bg); };
    fill({0, 0, 0, 0});
    EXPECT_EQ(kind(), 0) << "empty";
    px[63 * 100 + 63] = {0, 0, 0, 1};
    EXPECT_EQ(kind(), 1) << "one faint pixel, the last";
    fill({200, 10, 10, 255});
    EXPECT_EQ(kind(), 2) << "solid";
    px[0].a = 254;
    EXPECT_EQ(kind(), 1) << "one pixel not quite solid";
    fill(bg);
    EXPECT_EQ(kind(), 3) << "the background's colour";
    px[31 * 100 + 7].g++;
    EXPECT_EQ(kind(), 2) << "one pixel of another colour";
}
