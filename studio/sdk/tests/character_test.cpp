// Characters (r36_character.h): what they wear, their files, their sprites and the editor, without a window.
#include <gtest/gtest.h>
#include <algorithm>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "../src/character.h"
#include "../src/r36_internal.h"
#include "r36.h"

namespace {

R36Character Hero() { return R36NewCharacter(); }

std::vector<CharQuad> Quads(const R36Character &c, const char *anim = "idle", float time = 0, bool turned = false) {
    CharItem items[CHAR_MAX_ITEMS];
    std::vector<CharQuad> quads(CHAR_MAX_ITEMS);
    int n = R36InternalCharacterItems(&c, turned, items);
    R36InternalCharacterQuads(&c, items, n, R36InternalClipFor(&c, R36InternalClip(anim)), time, turned, quads.data());
    quads.resize((size_t)n);
    return quads;
}

// What a person looks like, 100x100 art pixels, painted as the GPU does.
std::vector<unsigned> Picture(const R36Character &c) {
    static const Image atlas = R36InternalCharacterAtlas();
    std::vector<unsigned> out(100 * 100);
    for (const CharQuad &q : Quads(c)) {
        Vector2 o = q.p[0], d = {q.p[1].x - o.x, q.p[1].y - o.y}, r = {q.p[3].x - o.x, q.p[3].y - o.y};   // down, right
        float det = r.x * d.y - r.y * d.x;
        for (int i = 0; i < 100 * 100; i++) {
            float x = (float)(i % 100) - 49.5f - o.x, y = (float)(i / 100) - 69.5f - o.y;
            float u = (x * d.y - y * d.x) / det, v = (r.x * y - r.y * x) / det;
            if (u < 0 || v < 0 || u >= 1 || v >= 1) continue;
            Color t = ColorTint(GetImageColor(atlas, (int)(q.uv[0].x + u * (q.uv[3].x - q.uv[0].x)), (int)(q.uv[0].y + v * (q.uv[1].y - q.uv[0].y))), q.tint);
            if (t.a > 0) out[(size_t)i] = (unsigned)ColorToInt(t);
        }
    }
    return out;
}

struct Editor {   // plays buttons to the editor, as r36.c does
    bool down[R36_BUTTON_COUNT] = {}, prev[R36_BUTTON_COUNT] = {};
    bool Step() {
        bool took = R36InternalCharacterEditorUpdate(down, prev, {0, 0}, 1 / 60.0f);
        memcpy(prev, down, sizeof down);
        return took;
    }
    void Press(R36Button b, int times = 1) {
        for (int i = 0; i < times; i++) {
            down[b] = true;
            Step();
            down[b] = false;
            Step();
        }
    }
};

}  // namespace

TEST(Character, ACrownLeavesTheHairAsItIsAndAHelmetDoesNot) {
    auto hair = [](const char *onHead) {   // how many of its pieces show, and how much of them is cut off
        R36Character c = Hero();
        R36Equip(&c, "hair_long");
        if (onHead) R36Equip(&c, onHead);
        CharItem items[CHAR_MAX_ITEMS];
        int n = R36InternalCharacterItems(&c, false, items), pieces = 0, cut = 0;
        for (int i = 0; i < n; i++) cut += items[i].cut;
        for (int i = 0; i < n; i++) pieces += items[i].cut == 0;
        return std::make_pair(pieces, cut);
    };
    EXPECT_EQ(hair("princess_crown").second, 0);
    EXPECT_EQ(hair("princess_crown").first, hair(nullptr).first + 1);   // the crown
    EXPECT_EQ(hair("veil").first, hair(nullptr).first + 2);             // on the head, and what falls behind
    EXPECT_GT(hair("iron_helmet").second, 0);
}

TEST(Character, ASkirtGoesOverTheLegsAndUnderTheShirt) {
    R36Character bare = {}, c = {};
    R36Equip(&c, "royal_skirt");
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_PANTS), "royal_skirt");
    EXPECT_EQ(Quads(c).size(), Quads(bare).size() + 3);   // two shoes and the skirt
    EXPECT_TRUE(R36Equip(&c, "royal_bodice"));
}

// The studio's own parts, brought by a "game" under other names: they must look exactly like the studio's, so
// R36LoadParts and sdk/tools/make_characters.py cut and place pictures the same way.
TEST(Character, AGameBringsItsOwnParts) {
    char dir[] = "/tmp/r36-parts-test-XXXXXX";
    ASSERT_NE(mkdtemp(dir), nullptr);
    std::string here = __FILE__, sdk = here.substr(0, here.rfind("/tests/")), at = dir;
    ASSERT_EQ(symlink((sdk + "/characters/art").c_str(), (at + "/art").c_str()), 0);
    std::ifstream in(sdk + "/characters/parts.txt");
    std::ofstream out(at + "/parts.txt");
    std::vector<std::string> names;
    bool skip = false;
    for (std::string line; std::getline(in, line);) {
        line = line.substr(0, line.find('#'));
        std::istringstream words(line);
        std::string name, picture, option;
        if (!(words >> name)) continue;
        if (name[0] == '[') {
            skip = name == "[mount]" || name == "[body]";   // (only the studio has those)
            if (!skip) out << name << "\n";
            continue;
        }
        if (skip) continue;
        words >> picture;
        names.push_back(name);
        out << "my_" << name << " art/" << picture;
        while (words >> option) {
            for (const char *second : {"behind=", "skirt=", "collar="})
                if (option.rfind(second, 0) == 0) option.insert(strlen(second), "art/");
            out << " " << option;
        }
        out << "\n";
    }
    out.close();
    ASSERT_GT(names.size(), 200u);
    int before = R36PartCount(R36_SLOT_HAND), version = R36InternalCharacterAtlasVersion();
    R36Character old = Hero();
    R36Equip(&old, "fire_sword");
    ASSERT_TRUE(R36LoadParts((at + "/parts.txt").c_str()));
    EXPECT_TRUE(R36LoadParts((at + "/parts.txt").c_str()));   // again: nothing happens
    EXPECT_TRUE(R36PartHasLabel("my_quiver", "weapon"));   // labels=weapon,quiver, as the studio's
    EXPECT_TRUE(R36PartHasLabel("my_quiver", "back"));
    EXPECT_STREQ(R36PartLabels("my_fire_sword"), "weapon blade");
    std::ofstream(at + "/parts.es.txt") << "# names\nmy_quiver = Mi carcaj\n";   // the game's own names, by language
    char shown[64];
    R36SetLanguage("es");
    R36InternalNameText("part", "my_quiver", shown, sizeof shown);
    EXPECT_STREQ(shown, "Mi carcaj");
    R36InternalNameText("part", "my_horn", shown, sizeof shown);
    EXPECT_STREQ(shown, "My horn");   // no name given: its own, made readable
    R36SetLanguage("en");
    EXPECT_EQ(R36PartCount(R36_SLOT_HAND), 2 * before);
    EXPECT_NE(R36InternalCharacterAtlasVersion(), version);
    EXPECT_STREQ(R36PartName(R36_SLOT_HAND, before), "my_sword");   // after the studio's
    EXPECT_STREQ(R36Equipped(&old, R36_SLOT_HAND), "fire_sword");
    Image atlas = R36InternalCharacterAtlas();
    auto pixel = [&](const CharQuad &q, int x, int y) { return ColorToInt(GetImageColor(atlas, (int)q.uv[0].x + x, (int)q.uv[0].y + y)); };
    for (const std::string &name : names) {
        SCOPED_TRACE(name);
        R36Character a = {}, b = {};
        ASSERT_TRUE(R36Equip(&a, name.c_str()));
        ASSERT_TRUE(R36Equip(&b, ("my_" + name).c_str()));
        std::vector<CharQuad> qa = Quads(a, "attack", 0.2f), qb = Quads(b, "attack", 0.2f);
        ASSERT_EQ(qa.size(), qb.size());
        int wrong = 0;
        for (size_t i = 0; i < qa.size(); i++) {
            for (int k = 0; k < 4; k++) {
                EXPECT_NEAR(qa[i].p[k].x, qb[i].p[k].x, 0.01f);
                EXPECT_NEAR(qa[i].p[k].y, qb[i].p[k].y, 0.01f);
            }
            int w = (int)(qa[i].uv[3].x - qa[i].uv[0].x), h = (int)(qa[i].uv[1].y - qa[i].uv[0].y);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) wrong += pixel(qa[i], x, y) != pixel(qb[i], x, y);
        }
        EXPECT_EQ(wrong, 0);
    }
    UnloadImage(atlas);
    char *json = R36CharacterToJson(&old);
    std::string text = json;
    free(json);
    text.replace(text.find("fire_sword"), 10, "my_fire_sword");
    ASSERT_TRUE(R36CharacterFromJson(&old, text.c_str()));
    EXPECT_STREQ(R36Equipped(&old, R36_SLOT_HAND), "my_fire_sword");
    for (int i = 0; i < 300; i++) {
        R36Character r = R36RandomCharacter();
        for (int s = 0; s < R36_SLOT_COUNT; s++) {
            const char *part = R36Equipped(&r, (R36CharacterSlot)s);
            EXPECT_FALSE(part && strncmp(part, "my_", 3) == 0) << part;
        }
    }

    // what is wrong is left out, and the rest is there; see-through pixels stay so
    Image glass = GenImageColor(5, 9, Color{10, 200, 30, 90});
    ASSERT_TRUE(ExportImage(glass, (at + "/glass.png").c_str()));
    UnloadImage(glass);
    std::ofstream(at + "/bad.txt") << "lost glass\n[hand]\nsword glass\nno_picture nowhere\nodd glass wings\nonly_a_name\n"
                                      "glass_sword glass pivot=2,8 # fine\r\n[mount]\ncow glass\n[helmet]\nglass_hat glass open";
    EXPECT_FALSE(R36LoadParts((at + "/bad.txt").c_str()));
    EXPECT_FALSE(R36LoadParts((at + "/not_there.txt").c_str()));
    EXPECT_FALSE(R36LoadParts(nullptr));
    R36Character c = {};
    for (const char *no : {"lost", "no_picture", "odd", "only_a_name", "cow"}) EXPECT_FALSE(R36Equip(&c, no)) << no;
    EXPECT_TRUE(R36Equip(&c, "glass_hat"));
    ASSERT_TRUE(R36Equip(&c, "glass_sword"));
    CharItem items[CHAR_MAX_ITEMS];
    EXPECT_GT(R36InternalCharacterItems(&c, false, items), 0);
    atlas = R36InternalCharacterAtlas();
    int see = 0;
    for (const CharQuad &q : Quads(c)) see += GetImageColor(atlas, (int)q.uv[0].x, (int)q.uv[0].y).a == 90;
    EXPECT_EQ(see, 2);
    UnloadImage(atlas);
    for (const char *f : {"/art", "/parts.txt", "/parts.es.txt", "/bad.txt", "/glass.png"}) unlink((at + f).c_str());
    EXPECT_EQ(rmdir(dir), 0);
}

TEST(Character, EquipsPartsInTheirSlots) {
    R36Character c = {};
    EXPECT_EQ(R36Equipped(&c, R36_SLOT_HAND), nullptr);
    EXPECT_TRUE(R36Equip(&c, "fire_sword"));
    EXPECT_TRUE(R36Equip(&c, "blue_shield"));
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAND), "fire_sword");
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_OTHER_HAND), "blue_shield");
    EXPECT_TRUE(R36EquipIn(&c, R36_SLOT_OTHER_HAND, "dagger"));
    EXPECT_FALSE(R36Equip(&c, "banana"));
    EXPECT_FALSE(R36EquipIn(&c, R36_SLOT_HAIR, "dagger"));
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_OTHER_HAND), "dagger");
    R36Unequip(&c, R36_SLOT_HAND);
    EXPECT_EQ(R36Equipped(&c, R36_SLOT_HAND), nullptr);
}

TEST(Character, EveryPartCanBeWornAndSeen) {
    for (int s = 0; s < R36_SLOT_COUNT; s++) {
        auto slot = (R36CharacterSlot)s;
        ASSERT_GT(R36PartCount(slot), 0) << R36SlotName(slot);
        EXPECT_EQ(R36PartName(slot, R36PartCount(slot)), nullptr);
        for (int i = 0; i < R36PartCount(slot); i++) {
            R36Character with = {}, without = {};
            with.hair = with.eyes = RED;
            ASSERT_TRUE(R36EquipIn(&with, slot, R36PartName(slot, i)));
                    EXPECT_NE(Picture(with), Picture(without)) << R36PartName(slot, i);
        }
    }
}

TEST(Character, ASkeletonIsABodyThatWearsTheSameThings) {
    R36Character c = {};
    ASSERT_TRUE(R36CharacterFromJson(&c, R"({"type": "r36-character", "parts": {"body": "skeleton", "hand": "sword", "helmet": "iron_helmet"}})"));
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_BODY), "skeleton");
    R36Character person = c;
    R36Unequip(&person, R36_SLOT_BODY);
    EXPECT_NE(Picture(c), Picture(person));
    EXPECT_EQ(Quads(c).size(), Quads(person).size()) << "instead of the person's body, not over it";
}

TEST(Character, CreaturesHaveTheirOwnColoursUntilTheSkinChanges) {
    R36Character goblin = {}, person = {};
    ASSERT_TRUE(R36Equip(&goblin, "goblin"));
    const auto greens = [](const R36Character &c) {
        int n = 0;
        for (unsigned v : Picture(c)) {
            const Color p = GetColor(v);
            n += p.a > 0 && p.g > p.r + 30 && p.g > p.b + 30;
        }
        return n;
    };
    EXPECT_GT(greens(goblin), 100);
    EXPECT_EQ(greens(person), 0);
    const auto usual = Picture(goblin);
    goblin.skin = Color{132, 180, 232, 255};
    EXPECT_NE(Picture(goblin), usual);
}

TEST(Character, JsonKeepsEverything) {
    R36Character c = Hero();
    snprintf(c.name, sizeof c.name, "Ñandú \"the\" 3rd");
    c.hair = Color{1, 2, 3, 255};
    R36Equip(&c, "lance");
    R36Equip(&c, "gold_shield");
    R36Equip(&c, "white_horse");
    char *json = R36CharacterToJson(&c);
    R36Character back = {};
    ASSERT_TRUE(R36CharacterFromJson(&back, json)) << json;
    free(json);
    EXPECT_EQ(memcmp(&back.parts, &c.parts, sizeof c.parts), 0);
    EXPECT_STREQ(back.name, c.name);
    EXPECT_EQ(ColorToInt(back.hair), ColorToInt(c.hair));
    EXPECT_EQ(ColorToInt(back.skin), ColorToInt(c.skin));
}

TEST(Character, BrokenFilesLeaveItAsItWas) {
    R36Character c = Hero(), before = c;
    for (const char *bad : {"", "{", "[]", "{\"type\": \"something\"}", "null"}) EXPECT_FALSE(R36CharacterFromJson(&c, bad)) << bad;
    EXPECT_FALSE(R36CharacterFromJson(&c, nullptr));
    EXPECT_FALSE(R36LoadCharacter(&c, "no/such/file.json"));
    EXPECT_EQ(memcmp(&c, &before, sizeof c), 0);
    // unknown and wrong things inside a good file are skipped
    EXPECT_TRUE(R36CharacterFromJson(&c, R"({"type": "r36-character", "colors": {"skin": "blue", "hair": 7},
        "parts": {"hand": "sword", "hair": "from_the_future", "back": 3, "nose": "big"}})"));
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAND), "sword");
    EXPECT_EQ(R36Equipped(&c, R36_SLOT_HAIR), nullptr);
}

TEST(Character, SavesInANewFolder) {
    std::string dir = std::string(testing::TempDir()) + "r36_characters/a", path = dir + "/hero.json";
    remove(path.c_str());
    R36Character c = Hero(), back = {};
    R36Equip(&c, "axe");
    char *json = R36CharacterToJson(&c);
    ASSERT_TRUE(R36InternalSaveText(path.c_str(), json));   // (the character maker's way)
    free(json);
    ASSERT_TRUE(R36LoadCharacter(&back, path.c_str()));
    EXPECT_STREQ(R36Equipped(&back, R36_SLOT_HAND), "axe");
    EXPECT_FALSE(FileExists((path + ".tmp").c_str()));
}

TEST(Character, OnlyLongHairShowsUnderAHelmet) {
    auto pieces = [&](const char *hair) {
        R36Character c = {};
        if (hair) R36Equip(&c, hair);
        R36Equip(&c, "iron_helmet");
        return Quads(c).size();
    };
    EXPECT_EQ(pieces("hair_31"), pieces(nullptr));
    EXPECT_EQ(pieces("hair_17"), pieces(nullptr) + 1);
}

// The 2D layer skips actors further than this from the view: nothing may reach further, whatever it holds and does.
TEST(Character, StaysWithinReach) {
    for (int horse = 0; horse < 2; horse++)
        for (int i = 0; i < R36PartCount(R36_SLOT_HAND); i++) {
            R36Character c = Hero();
            R36EquipIn(&c, R36_SLOT_HAND, R36PartName(R36_SLOT_HAND, i));
            R36EquipIn(&c, R36_SLOT_OTHER_HAND, R36PartName(R36_SLOT_HAND, i));
            if (horse) R36Equip(&c, "red_horse");
            for (int n = 0; n < R36AnimationCount(); n++)
                for (int t = 0; t <= 15; t++)
                    for (const CharQuad &q : Quads(c, R36AnimationName(n), R36CharacterAnimSeconds(R36AnimationName(n)) * t / 15.01f))
                        for (Vector2 p : q.p) ASSERT_LT(fmaxf(fabsf(p.x), fabsf(p.y)), 90) << R36AnimationName(n) << " with " << R36PartName(R36_SLOT_HAND, i);
        }
}

TEST(Character, TurnedItIsMirroredAndItsHandsChangePlaces) {
    R36Character c = Hero();
    size_t bare = Quads(c).size();
    R36Equip(&c, "fire_sword");
    auto right = Quads(c), left = Quads(c, "idle", 0, true);
    ASSERT_EQ(right.size(), bare + 1);
    ASSERT_EQ(left.size(), right.size());
    R36Character only = {};
    R36Equip(&only, "fire_sword");
    float u = 0;   // the sword's place in the atlas
    for (const CharQuad &q : Quads(only)) {
        bool body = false;
        for (const CharQuad &b : Quads(R36Character{})) body = body || (b.uv[0].x == q.uv[0].x && b.uv[0].y == q.uv[0].y);
        if (!body) u = q.uv[0].x + q.uv[0].y * 1000;
    }
    size_t atRight = 0, atLeft = 0;
    for (size_t i = 0; i < right.size(); i++) {
        if (right[i].uv[0].x + right[i].uv[0].y * 1000 == u) atRight = i;
        if (left[i].uv[3].x + left[i].uv[3].y * 1000 == u) atLeft = i;
    }
    EXPECT_FLOAT_EQ(right[atRight].p[0].x, -left[atLeft].p[3].x);
    EXPECT_LT(atRight, right.size() / 2);   // behind the body
    EXPECT_GT(atLeft, left.size() / 2);     // in front of it
}

TEST(Actor, StandsOnItsFeetAndHasThePersonsBody) {
    R36Sprite *s = R36AddActor(400, 600, nullptr);
    ASSERT_NE(s->character, nullptr);
    EXPECT_STREQ(s->anim, "idle");
    R36EnableBody(s);
    EXPECT_FLOAT_EQ(R36Height(s), 28 * 3);
    EXPECT_FLOAT_EQ(s->y - s->originY * R36Height(s) + s->body.offsetY + s->body.height, 600);
    EXPECT_FLOAT_EQ(s->x - s->originX * R36Width(s) + s->body.offsetX + s->body.width / 2, 400);
    R36Sprite *wall = R36AddZone(430, 500, 50, 200);
    EXPECT_FALSE(R36Overlaps(s, wall));
    s->x += 20;
    EXPECT_TRUE(R36Overlaps(s, wall));
    EXPECT_TRUE(R36Equip(s->character, "fire_sword"));
    R36Destroy(s);
    R36World2DUpdate(1 / 60.0f);
    R36World2DReset();
}

TEST(Actor, AttacksPlayOnceOverWhatItDoes) {
    R36Sprite *s = R36AddActor(0, 0, nullptr);
    auto wait = [&](float seconds, const char *every) {
        for (float t = 0; t < seconds; t += 1 / 60.0f) {
            if (every) R36Act(s, every);
            R36World2DUpdate(1 / 60.0f);
        }
    };
    R36Act(s, "run");
    wait(0.2f, "run");
    EXPECT_NEAR(R36ActTime(s), 0.2f, 0.03f);   // saying it again does not start it again
    R36Act(s, "attack");
    EXPECT_STREQ(s->anim, "attack");
    EXPECT_FALSE(R36AnimDone(s));
    wait(0.1f, "idle");
    EXPECT_STREQ(s->anim, "attack");           // not interrupted
    wait(R36CharacterAnimSeconds("attack"), "idle");
    EXPECT_STREQ(s->anim, "idle");
    EXPECT_TRUE(R36AnimDone(s));
    R36Act(s, "attack");
    R36Act(s, "death");                        // that does interrupt
    wait(R36CharacterAnimSeconds("death") + 1, "run");
    R36Act(s, "attack");
    EXPECT_STREQ(s->anim, "death");            // and it stays down
    EXPECT_TRUE(R36AnimDone(s));
    R36StopAct(s);
    EXPECT_STREQ(s->anim, "idle");
    R36World2DReset();
}

// Animation files.

bool Load(const char *json) {
    std::string path = testing::TempDir() + "r36_animations.json";
    SaveFileText(path.c_str(), const_cast<char *>(json));
    bool ok = R36LoadAnimations(path.c_str());
    std::remove(path.c_str());
    return ok;
}

TEST(Animations, TheStudiosAreThere) {
    for (const char *a : {"walk", "jump", "fall", "duck", "cheer", "stun", "idle", "run"}) {
        ASSERT_GE(R36InternalClip(a), 0) << a;
        EXPECT_TRUE(R36InternalClipData(R36InternalClip(a))->loop) << a;
    }
    for (const char *a : {"wave", "hurt", "attack", "death"}) {
        ASSERT_GE(R36InternalClip(a), 0) << a;
        EXPECT_FALSE(R36InternalClipData(R36InternalClip(a))->loop) << a;
    }
}

TEST(Animations, AGameBringsItsOwn) {
    int before = R36AnimationCount();
    ASSERT_TRUE(Load(R"({"type": "r36-animations", "animations": {
        "test_rise": {"seconds": 1, "stay": true, "poses": [{"at": 0}, {"at": 1, "whole_lift": 10}]},
        "test_sway": {"seconds": 1, "repeat": true, "poses": [{"at": 0, "whole_forward": 0}, {"at": 0.5, "whole_forward": 8}]}}})"));
    EXPECT_EQ(R36AnimationCount(), before + 2);
    R36Character c = Hero();
    auto foot = [&](const char *a, float t) { return Quads(c, a, t)[2].p[0]; };
    EXPECT_NEAR(foot("test_rise", 0).y - foot("test_rise", 1).y, 10, 0.01f);
    EXPECT_NEAR(foot("test_rise", 0).y - foot("test_rise", 0.5f).y, 5, 0.1f);
    EXPECT_NEAR(foot("test_sway", 0.5f).x - foot("test_sway", 0).x, 8, 0.01f);
    EXPECT_NEAR(foot("test_sway", 0.999f).x, foot("test_sway", 0).x, 0.1f);   // comes back by itself

    R36Sprite *s = R36AddActor(0, 0, nullptr);
    R36Act(s, "test_rise");
    for (int i = 0; i < 90; i++) R36World2DUpdate(1 / 60.0f);
    EXPECT_STREQ(s->anim, "test_rise");   // stays
    R36World2DReset();

    int number = R36InternalClip("test_rise");
    ASSERT_TRUE(Load(R"({"type": "r36-animations", "animations": {"test_rise": {"seconds": 2, "poses": [{"at": 0, "head_lean": 5}]}}})"));
    EXPECT_EQ(R36InternalClip("test_rise"), number);   // replaced, not added
    EXPECT_FLOAT_EQ(R36CharacterAnimSeconds("test_rise"), 2);
}

TEST(Animations, BrokenOnesAreLeftOut) {
    int before = R36AnimationCount();
    EXPECT_FALSE(R36LoadAnimations("no/such/file.json"));
    EXPECT_FALSE(Load("{ not json"));
    EXPECT_FALSE(Load(R"({"type": "r36-character"})"));
    EXPECT_FALSE(Load(R"({"type": "r36-animations", "animations": {"x1": {"poses": [{"at": 0}]}, "x2": {"seconds": 1},
        "x3": {"seconds": 1, "poses": [{"at": 0.5}, {"at": 0.2}]}, "x4": 3, "x5": {"seconds": 1, "poses": []}}})"));
    EXPECT_EQ(R36AnimationCount(), before);
}

TEST(Actor, AttacksWithWhatItHolds) {
    R36Character c = Hero();
    int attack = R36InternalClip("attack"), skill = R36InternalClip("skill"), run = R36InternalClip("run");
    EXPECT_EQ(R36InternalClipFor(&c, attack), attack);
    R36Equip(&c, "elf_bow");
    EXPECT_EQ(R36InternalClipFor(&c, attack), R36InternalClip("attack_bow"));
    EXPECT_EQ(R36InternalClipFor(&c, run), run);
    R36Equip(&c, "staff");
    EXPECT_EQ(R36InternalClipFor(&c, skill), R36InternalClip("skill_magic"));
}

TEST(Character, RandomOnesAreWhole) {
    for (int i = 0; i < 200; i++) {
        R36Character c = R36RandomCharacter();
        for (int s : {R36_SLOT_EYES, R36_SLOT_HAIR, R36_SLOT_SHIRT, R36_SLOT_PANTS}) EXPECT_NE(R36Equipped(&c, (R36CharacterSlot)s), nullptr);
    }
}

TEST(CharacterEditor, MovesWithTheCrossWearsWithAAndKeepsWithStart) {
    R36Character c = Hero();
    Editor e;
    EXPECT_FALSE(e.Step());   // closed: the game has the buttons
    R36CharacterEditorOpen(&c, 0);
    EXPECT_TRUE(e.Step());
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_OPEN);
    e.Press(R36_LEFT, 4);   // along the menu: name, horse, other hand, weapon
    e.Press(R36_DOWN);      // into the weapons
    e.Press(R36_RIGHT);     // from "nothing" to the first weapon
    e.Press(R36_A);
    e.Press(R36_RIGHT);     // only moves the cursor
    EXPECT_EQ(R36Equipped(&c, R36_SLOT_HAND), nullptr);   // not before it is done
    e.Press(R36_START);
    EXPECT_FALSE(R36CharacterEditorIsOpen());
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_DONE);
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_CLOSED);   // reported once
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAND), R36PartName(R36_SLOT_HAND, 0));
}

TEST(CharacterEditor, SelectLeavesItAsItWas) {
    R36Character c = Hero(), before = c;
    Editor e;
    R36CharacterEditorOpen(&c, 0);
    e.Press(R36_RIGHT, 3);   // hair
    e.Press(R36_DOWN);       // its colours
    e.Press(R36_RIGHT, 3);
    e.Press(R36_A);
    e.Press(R36_X);
    e.Press(R36_SELECT);
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_CANCELLED);
    EXPECT_EQ(memcmp(&c, &before, sizeof c), 0);
}

TEST(CharacterEditor, UpAndBGoBackToTheMenuAndXClears) {
    R36Character c = Hero();
    R36EquipIn(&c, R36_SLOT_HAIR, R36PartName(R36_SLOT_HAIR, 0));
    R36EquipIn(&c, R36_SLOT_EYES, R36PartName(R36_SLOT_EYES, 0));
    R36EquipIn(&c, R36_SLOT_SHIRT, R36PartName(R36_SLOT_SHIRT, 0));
    R36EquipIn(&c, R36_SLOT_PANTS, R36PartName(R36_SLOT_PANTS, 0));
    Editor e;
    R36CharacterEditorOpen(&c, 0);
    e.Press(R36_RIGHT, 3);   // hair
    e.Press(R36_DOWN, 3);    // colours, parts, the second row
    e.Press(R36_UP, 3);      // and all the way back
    e.Press(R36_LEFT);       // the menu again: eyes
    e.Press(R36_X);          // clears from the menu too
    e.Press(R36_RIGHT, 3);   // shirt
    e.Press(R36_DOWN);
    e.Press(R36_B);          // back
    e.Press(R36_RIGHT);      // trousers
    e.Press(R36_A);          // opens it, as down does
    e.Press(R36_X);
    e.Press(R36_START);
    EXPECT_EQ(R36Equipped(&c, R36_SLOT_EYES), nullptr);
    EXPECT_EQ(R36Equipped(&c, R36_SLOT_PANTS), nullptr);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAIR), R36PartName(R36_SLOT_HAIR, 0));
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_SHIRT), R36PartName(R36_SLOT_SHIRT, 0));
}

TEST(Character, PartsHaveLabels) {
    EXPECT_TRUE(R36PartHasLabel("quiver", "weapon"));
    EXPECT_TRUE(R36PartHasLabel("quiver", "back"));        // its slot's name is one too
    EXPECT_FALSE(R36PartHasLabel("red_cape", "weapon"));
    EXPECT_TRUE(R36PartHasLabel("round_shield", "shield"));
    EXPECT_FALSE(R36PartHasLabel("round_shield", "weapon"));
    EXPECT_TRUE(R36PartHasLabel("knight_helmet", "armor"));
    EXPECT_TRUE(R36PartHasLabel("tiara", "hat"));
    EXPECT_STREQ(R36PartLabels("sword"), "weapon blade");
    EXPECT_STREQ(R36PartLabels("hair_1"), "");
    EXPECT_STREQ(R36PartLabels("no_such_part"), "");
    EXPECT_FALSE(R36PartHasLabel("no_such_part", "weapon"));
    EXPECT_FALSE(R36PartHasLabel("sword", "weap"));        // whole words
}

TEST(CharacterEditor, AGameHidesPartsByLabel) {
    R36Character c = Hero();
    Editor e;
    R36CharacterEditorOpenWith(&c, {.hide = "weapon"});
    e.Press(R36_LEFT, 5);    // name, horse, other hand, hand, back
    e.Press(R36_DOWN);
    e.Press(R36_RIGHT, 5);   // red, purple, brown and hero capes, then the horn: the quiver is not there
    e.Press(R36_A);
    e.Press(R36_B);
    e.Press(R36_RIGHT);      // the hand: no swords, so the first thing is the staff
    e.Press(R36_DOWN);
    e.Press(R36_RIGHT);
    e.Press(R36_A);
    e.Press(R36_START);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_BACK), "horn");
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAND), "staff");
}

TEST(CharacterEditor, AGameShowsOnlySomeLabels) {
    R36Character c = Hero();
    Editor e;
    R36CharacterEditorOpenWith(&c, {.show = "cape"});   // one page, with the capes alone
    R36Character before = c;
    e.Press(R36_RIGHT, 3);   // there is no other page to go to
    e.Press(R36_DOWN);
    e.Press(R36_RIGHT, 5);   // four capes, then the long red one: no quiver, no horn
    e.Press(R36_A);
    e.Press(R36_START);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_BACK), "long_red_cape");
    for (int s = 0; s < R36_SLOT_COUNT; s++) {
        if (s == R36_SLOT_BACK) continue;
        EXPECT_EQ(c.parts[s], before.parts[s]) << R36SlotName((R36CharacterSlot)s);
    }
    R36CharacterEditorOpenWith(&c, {.show = "no_such_label"});   // nothing to offer: everything, not an empty screen
    e.Press(R36_SELECT);
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_CANCELLED);
}

TEST(CharacterEditor, WhatThePlayerDoesNotHaveIsOnlyTriedOn) {
    R36Character c = Hero();
    R36Equip(&c, "purple_cape");
    Editor e;
    R36CharacterEditorOpenWith(&c, {.owned = "red_cape tiara"});
    e.Press(R36_LEFT, 5);    // back
    e.Press(R36_DOWN);
    e.Press(R36_RIGHT, 3);   // the brown cape: not the player's
    e.Press(R36_A);
    e.Press(R36_START);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_BACK), "purple_cape");   // back to what it wore, which is its own
    R36CharacterEditorOpenWith(&c, {.owned = "red_cape tiara"});
    e.Press(R36_LEFT, 5);
    e.Press(R36_DOWN);
    e.Press(R36_LEFT);       // from the purple one it wears to the red one, which it has
    e.Press(R36_A);
    e.Press(R36_START);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_BACK), "red_cape");
    R36CharacterEditorOpenWith(&c, {.owned = "red_cape tiara"});   // the purple one is not its own any more
    e.Press(R36_LEFT, 5);
    e.Press(R36_DOWN);
    e.Press(R36_RIGHT);
    e.Press(R36_A);
    e.Press(R36_START);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_BACK), "red_cape");
}

TEST(CharacterEditor, ItsTextsComeInTheLanguageSet) {
    char text[64];
    EXPECT_STREQ(R36Language(), "en");
    EXPECT_STREQ(R36InternalText("Hair"), "Hair");
    R36SetLanguage("es");
    EXPECT_STREQ(R36InternalText("Hair"), "Pelo");
    EXPECT_STREQ(R36InternalText("Save the changes?"), "¿Guardar los cambios?");
    EXPECT_STREQ(R36InternalText("A text nobody translated"), "A text nobody translated");
    R36InternalNameText("part", "fire_sword", text, sizeof text);
    EXPECT_STREQ(text, "Espada de fuego");
    R36InternalNameText("part", "hair_12", text, sizeof text);
    EXPECT_STREQ(text, "Pelo 12");
    R36InternalNameText("part", "hair_long", text, sizeof text);
    EXPECT_STREQ(text, "Pelo largo");
    for (int s = 0; s < R36_SLOT_COUNT; s++)   // every part of the studio has a name
        for (int i = 0; i < R36PartCount((R36CharacterSlot)s); i++) {
            std::string name = R36PartName((R36CharacterSlot)s, i), plain = name;
            if (name.rfind("my_", 0) == 0 || name.rfind("glass_", 0) == 0) continue;   // (another test's)
            if (name == "tiara" || name == "gnoll") continue;                           // (the same word)
            std::replace(plain.begin(), plain.end(), '_', ' ');
            plain[0] = (char)toupper(plain[0]);
            R36InternalNameText("part", name.c_str(), text, sizeof text);
            EXPECT_NE(plain, text) << name;
        }
    R36SetLanguage("xx");   // one the studio does not have: English
    EXPECT_STREQ(R36InternalText("Hair"), "Hair");
    R36SetLanguage(nullptr);
    EXPECT_STREQ(R36Language(), "en");
    R36InternalNameText("part", "fire_sword", text, sizeof text);
    EXPECT_STREQ(text, "Fire sword");
}

TEST(CharacterEditor, LockedPagesAreSkippedAndEveryCellIsSafe) {
    R36Character c = Hero();
    Editor e;
    R36CharacterEditorOpen(&c, R36_EDITOR_NO_WEAPONS | R36_EDITOR_NO_ARMOR | R36_EDITOR_NO_MOUNT | R36_EDITOR_NO_NAME | R36_EDITOR_NO_BODY);
    for (int page = 0; page < 20; page++) {
        e.Press(R36_RIGHT);
        e.Press(R36_X);
        e.Press(R36_DOWN, 12);
        e.Press(R36_RIGHT, 7);
        e.Press(R36_A);
        e.Press(R36_B);
    }
    e.Press(R36_START);
    for (int s : {R36_SLOT_HAND, R36_SLOT_OTHER_HAND, R36_SLOT_ARMOR, R36_SLOT_HELMET, R36_SLOT_MOUNT, R36_SLOT_BODY})
        EXPECT_EQ(R36Equipped(&c, (R36CharacterSlot)s), nullptr) << R36SlotName((R36CharacterSlot)s);
}
