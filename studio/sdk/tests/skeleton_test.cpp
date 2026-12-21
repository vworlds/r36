// Skeleton actors (r36_character.h): a picture cut into triangles that follow bones, with moves, without a window.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../src/character.h"
#include "r36.h"

extern "C" {
int R36InternalSkeletonPose(const R36Sprite *s, Vector2 *out, int max);
int R36InternalSkeletonOrder(const R36Sprite *s, int *out, int max);
const char *R36InternalSkeletonImage(const R36Sprite *s);
}

namespace {

// A creature of our own: a body standing 5 px above its feet and an arm from the body's middle. Vertex 3 is the arm's
// tip, 10 px along it; vertex 6 follows both, half each. Three pieces, one triangle each.
const char *CREATURE = R"({
  "type": "r36-skeleton", "version": 1, "name": "test creature",
  "image": "green.png", "skins": {"green": "green.png", "red": "red.png"},
  "bones": [
    {"name": "root"},
    {"name": "body", "parent": "root", "y": -5},
    {"name": "arm", "parent": "body"}
  ],
  "mesh": {
    "vertices": [[0, 0, 1, 1, 0, 0, 1], [4, 0, 1, 1, 4, 0, 1], [0, 4, 1, 1, 0, -4, 1],
                 [8, 0, 1, 2, 10, 0, 1], [8, 2, 1, 2, 10, 2, 1], [8, 4, 1, 2, 12, 0, 1],
                 [2, 2, 2, 1, 2, 0, 0.5, 2, 2, 0, 0.5]],
    "triangles": [0, 1, 2, 3, 4, 5, 0, 3, 6],
    "pieces": [[0, 1], [1, 1], [2, 1]]
  },
  %START%
  "clips": {
    "idle": {"seconds": 1, "repeat": true, "bones": {"body": {"y": [[0, -5], [1, -7]]}}},
    "walk": {"seconds": 1, "repeat": true, "bones": {"arm": {"angle": [[0, 0, "step"], [0.5, 90, "step"], [1, 0]]}}},
    "wave": {"seconds": 0.5, "bones": {"arm": {"angle": [[0, 90]]}}, "order": [[0.25, [2, 1, 0]]]},
    "mirror": {"seconds": 1, "repeat": true, "bones": {"arm": {"sx": [[0, -1]]}}},
    "shrink": {"seconds": 1, "repeat": true, "bones": {"arm": {"sx": [[0, 0]], "sy": [[0, 0]]}}},
    "flap": {"seconds": 1, "repeat": true, "layer": 1, "bones": {"arm": {"angle": [[0, 180]]}}},
    "hurt": {"seconds": 0.3, "bones": {}},
    "death": {"seconds": 0.5, "bones": {"body": {"angle": [[0, 0], [0.5, 90]]}}}
  }
})";

std::string Write(const char *name, const std::string &text) {
    std::string path = testing::TempDir() + name;
    SaveFileText(path.c_str(), const_cast<char *>(text.c_str()));
    return path;
}

std::string Creature(const char *start = "") {
    std::string text = CREATURE;
    text.replace(text.find("%START%"), 7, start);
    return text;
}

R36Sprite *Add(const char *start = "", const char *file = "r36_creature.json") {
    return R36AddActor(0, 0, Write(file, Creature(start)).c_str());
}

std::vector<Vector2> Pose(const R36Sprite *s) {
    std::vector<Vector2> out(16);
    int n = R36InternalSkeletonPose(s, out.data(), (int)out.size());
    out.resize(n > 0 ? (size_t)n : 0);
    return out;
}

void Wait(float seconds) {
    for (float t = 0; t < seconds - 1e-4f; t += 1 / 60.0f) R36World2DUpdate(1 / 60.0f);
}

#define EXPECT_AT(p, X, Y)            \
    do {                              \
        EXPECT_NEAR((p).x, X, 1e-3f); \
        EXPECT_NEAR((p).y, Y, 1e-3f); \
    } while (0)

}  // namespace

TEST(Skeleton, IsAnActorWithoutACharacter) {
    R36Sprite *s = Add();
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(s->character, nullptr);
    EXPECT_STREQ(s->anim, "idle");
    EXPECT_FLOAT_EQ(s->originY, 1);
    EXPECT_FLOAT_EQ(s->scaleX, 3);
    EXPECT_FLOAT_EQ(R36Width(s), 12 * 3);   // standing: from x 0 to 12, and 9 px above its feet
    EXPECT_FLOAT_EQ(R36Height(s), 9 * 3);
    std::vector<Vector2> p = Pose(s);
    ASSERT_EQ(p.size(), 7u);
    EXPECT_AT(p[0], 0, -5);
    EXPECT_AT(p[2], 0, -9);
    EXPECT_AT(p[3], 10, -5);
    EXPECT_AT(p[6], 2, -5);
    R36World2DReset();
}

TEST(Skeleton, BonesTurnMirrorAndHide) {
    R36Sprite *s = Add();
    R36Act(s, "walk");
    EXPECT_AT(Pose(s)[3], 10, -5);   // a step key holds
    Wait(0.4f);
    EXPECT_AT(Pose(s)[3], 10, -5);
    Wait(0.2f);
    EXPECT_AT(Pose(s)[3], 0, 5);     // turned 90 degrees: pointing down the screen
    EXPECT_AT(Pose(s)[4], -2, 5);
    R36Act(s, "mirror");
    EXPECT_AT(Pose(s)[3], -10, -5);
    EXPECT_AT(Pose(s)[4], -10, -3);
    R36Act(s, "shrink");
    EXPECT_AT(Pose(s)[3], 0, -5);    // all of it at the bone
    R36World2DReset();
}

TEST(Skeleton, KeysAreLinearAndRepeat) {
    R36Sprite *s = Add();
    Wait(0.5f);
    EXPECT_NEAR(Pose(s)[0].y, -6, 0.05f);   // body y from -5 to -7 in a second
    Wait(0.75f);
    EXPECT_NEAR(Pose(s)[0].y, -5.5f, 0.05f);   // round again
    R36World2DReset();
}

TEST(Skeleton, AHigherLayerWinsWhatItKeys) {
    R36Sprite *s = Add();
    R36Act(s, "walk");
    Wait(0.6f);
    R36Act(s, "flap");                 // layer 1: the arm, at 180
    EXPECT_STREQ(s->anim, "flap");
    EXPECT_AT(Pose(s)[3], -10, -5);
    R36Act(s, "idle");                 // layer 0 changes under it; flap goes on
    Wait(0.5f);
    std::vector<Vector2> p = Pose(s);
    EXPECT_NEAR(p[3].x, -10, 1e-3f);
    EXPECT_NEAR(p[0].y, -6, 0.05f);    // what flap does not key comes from below
    R36World2DReset();
}

TEST(Skeleton, StartsWithOneMovePerLayer) {
    R36Sprite *s = Add(R"("start": ["idle", "flap"],)", "r36_creature_start.json");
    EXPECT_STREQ(s->anim, "flap");
    EXPECT_AT(Pose(s)[3], -10, -5);
    R36Act(s, "wave");                 // layer 0, over idle: flap still wins the arm
    EXPECT_AT(Pose(s)[3], -10, -5);
    R36StopAct(s);
    EXPECT_STREQ(s->anim, "flap");
    R36World2DReset();
}

TEST(Skeleton, AFlyerFliesWhenToldToWalk) {
    std::string text = Creature();
    text.replace(text.find("\"walk\":"), 7, "\"fly\":");   // its walk is called fly: it only flies
    R36Sprite *s = R36AddActor(0, 0, Write("r36_flyer.json", text).c_str());
    R36Act(s, "walk");
    EXPECT_STREQ(s->anim, "fly");
    R36Act(s, "run");                  // run -> walk -> fly
    EXPECT_STREQ(s->anim, "fly");
    R36Act(s, "fly_up");
    EXPECT_STREQ(s->anim, "fly");
    R36World2DReset();
}

TEST(Skeleton, MovesOnceAndFallsBack) {
    R36Sprite *s = Add();
    R36Act(s, "run");                  // it has no run: it walks
    EXPECT_STREQ(s->anim, "walk");
    R36Act(s, "hurt_back");            // nor hurt_back
    EXPECT_STREQ(s->anim, "hurt");
    EXPECT_FALSE(R36AnimDone(s));
    Wait(0.35f);
    EXPECT_STREQ(s->anim, "walk");
    EXPECT_TRUE(R36AnimDone(s));
    R36Act(s, "teleport");             // nothing near it: nothing changes
    EXPECT_STREQ(s->anim, "walk");
    R36Act(s, "death");
    Wait(1);
    R36Act(s, "hurt");
    EXPECT_STREQ(s->anim, "death");    // it stays down
    EXPECT_TRUE(R36AnimDone(s));
    EXPECT_NEAR(R36ActTime(s), 0.5f, 1e-3f);
    R36StopAct(s);
    EXPECT_STREQ(s->anim, "idle");
    R36World2DReset();
}

TEST(Skeleton, MovesChangeTheOrderOfThePieces) {
    R36Sprite *s = Add();
    int order[3];
    ASSERT_EQ(R36InternalSkeletonOrder(s, order, 3), 3);
    EXPECT_EQ(order[0], 0);
    EXPECT_EQ(order[2], 2);
    R36Act(s, "wave");
    Wait(0.1f);
    R36InternalSkeletonOrder(s, order, 3);
    EXPECT_EQ(order[0], 0);            // before its first key: the rest order
    Wait(0.2f);
    R36InternalSkeletonOrder(s, order, 3);
    EXPECT_EQ(order[0], 2);
    EXPECT_EQ(order[2], 0);
    R36World2DReset();
}

TEST(Skeleton, SkinsChangeThePicture) {
    R36Sprite *s = Add();
    std::string image = R36InternalSkeletonImage(s);
    EXPECT_EQ(image, testing::TempDir() + "green.png");
    R36SetActorSkin(s, "red");
    EXPECT_EQ(std::string(R36InternalSkeletonImage(s)), testing::TempDir() + "red.png");
    R36SetActorSkin(s, "blue");        // it has none: it stays red
    EXPECT_EQ(std::string(R36InternalSkeletonImage(s)), testing::TempDir() + "red.png");
    R36SetActorSkin(s, "green");
    EXPECT_EQ(std::string(R36InternalSkeletonImage(s)), image);
    R36Sprite *person = R36AddActor(0, 0, nullptr);
    R36SetActorSkin(person, "red");    // (nothing for a character)
    EXPECT_EQ(R36InternalSkeletonImage(person), nullptr);
    R36World2DReset();
}

TEST(Skeleton, BrokenFilesAreLeftOut) {
    std::string text = Creature();
    text.replace(text.find("[0, 1, 2, 3, 4, 5, 0, 3, 6]"), 27, "[0, 1, 2, 3, 4, 99]");
    R36Sprite *s = R36AddActor(0, 0, Write("r36_broken_creature.json", text).c_str());
    EXPECT_NE(s->character, nullptr);  // someone dressed simply, as for a missing file
    EXPECT_EQ(R36InternalSkeletonImage(s), nullptr);
    R36World2DReset();
}
