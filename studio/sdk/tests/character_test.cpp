// Characters (r36_character.h): what they wear, their files, their sprites and the editor, without a window.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "../src/character.h"
#include "r36.h"

namespace {

R36Character Hero() { return R36NewCharacter(); }

int Pixels(const Image &img) {
    int n = 0;
    for (int i = 0; i < img.width * img.height; i++) n += ((Color *)img.data)[i].a > 0;
    return n;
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
            int first[32];
            Image a = R36InternalCharacterImage(&with, 1, "idle", first), b = R36InternalCharacterImage(&without, 1, "idle", first);
            EXPECT_NE(memcmp(a.data, b.data, (size_t)(a.width * a.height * 4)), 0) << R36PartName(slot, i);
            UnloadImage(a);
            UnloadImage(b);
        }
    }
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
    ASSERT_TRUE(R36SaveCharacter(&c, path.c_str()));
    ASSERT_TRUE(R36LoadCharacter(&back, path.c_str()));
    EXPECT_STREQ(R36Equipped(&back, R36_SLOT_HAND), "axe");
    EXPECT_FALSE(FileExists((path + ".tmp").c_str()));
}

TEST(Character, OnlyLongHairShowsUnderAHelmet) {
    int first[32];
    auto painted = [&](const char *hair) {
        R36Character c = {};
        if (hair) R36Equip(&c, hair);
        R36Equip(&c, "iron_helmet");
        return R36InternalCharacterImage(&c, 1, "idle", first);
    };
    Image bald = painted(nullptr), shortHair = painted("hair_31"), longHair = painted("hair_17");
    EXPECT_EQ(Pixels(shortHair), Pixels(bald));
    EXPECT_GT(Pixels(longHair), Pixels(bald));
    for (Image i : {bald, shortHair, longHair}) UnloadImage(i);
}

// The frame has room for everything: nothing is cut off, whatever it holds and does, on a horse or not.
TEST(Character, FitsItsFrame) {
    const char **anims;
    int n = R36InternalCharacterAnims(&anims);
    for (int horse = 0; horse < 2; horse++) {
        for (int i = 0; i < R36PartCount(R36_SLOT_HAND); i++) {
            R36Character c = Hero();
            R36EquipIn(&c, R36_SLOT_HAND, R36PartName(R36_SLOT_HAND, i));
            R36EquipIn(&c, R36_SLOT_OTHER_HAND, R36PartName(R36_SLOT_HAND, i));
            if (horse) R36Equip(&c, "red_horse");
            for (int a = 0; a < n; a++) {
                for (int t = 0; t <= 15; t++) {
                    Rectangle b = R36InternalCharacterBounds(&c, anims[a], R36CharacterAnimSeconds(anims[a]) * t / 15.01f);
                    ASSERT_TRUE(b.x >= -CHAR_CELL_W / 2 && b.x + b.width <= CHAR_CELL_W / 2 && b.y >= -CHAR_FEET &&
                                b.y + b.height <= CHAR_CELL_H - CHAR_FEET)
                        << anims[a] << " with " << R36PartName(R36_SLOT_HAND, i) << (horse ? " on a horse" : "");
                }
            }
        }
    }
}

TEST(Character, SheetsMakeSpritesAndNewWeaponsShow) {
    R36Character c = Hero();
    ASSERT_TRUE(R36CharacterSheet(&c, "hero", 3, NULL));
    float w, h;
    ASSERT_TRUE(R36SheetFrameSize("hero", &w, &h));
    EXPECT_EQ(w, CHAR_CELL_W * 3);
    EXPECT_EQ(h, CHAR_CELL_H * 3);
    R36Sprite *s = R36AddCharacter(400, 600, "hero");
    EXPECT_STREQ(s->anim, "hero.idle");
    R36CharacterBody(s);
    EXPECT_FLOAT_EQ(s->y - s->originY * h + s->body.offsetY + s->body.height, 600);   // it stands on its feet
    EXPECT_FLOAT_EQ(s->x - s->originX * w + s->body.offsetX + s->body.width / 2, 400);
    for (const char *a : {"idle", "run", "stun", "attack", "attack_bow", "attack_magic", "skill", "skill_bow", "skill_magic", "death"})
        EXPECT_TRUE(R36InternalHasAnim(TextFormat("hero.%s", a))) << a;

    R36Play(s, "hero.run");
    R36Equip(&c, "fire_sword");
    ASSERT_TRUE(R36CharacterSheet(&c, "hero", 3, NULL));
    EXPECT_STREQ(s->anim, "hero.run");   // goes on, with the sword

    ASSERT_TRUE(R36CharacterSheet(&c, "guard", 2, "idle, attack"));
    EXPECT_TRUE(R36InternalHasAnim("guard.attack"));
    EXPECT_FALSE(R36InternalHasAnim("guard.attack_bow"));
    EXPECT_FALSE(R36CharacterSheet(&c, "nobody", 2, "dance"));
    R36World2DReset();
}

TEST(Character, ASwordAddsPixels) {
    R36Character c = Hero();
    int first[32];
    Image without = R36InternalCharacterImage(&c, 2, "idle run", first);
    EXPECT_EQ(first[0], 0);
    EXPECT_GT(first[1], 0);
    EXPECT_EQ(first[2], -1);
    R36Equip(&c, "long_sword");
    Image with = R36InternalCharacterImage(&c, 2, "idle run", first);
    EXPECT_GT(Pixels(with), Pixels(without) + 100);
    UnloadImage(without);
    UnloadImage(with);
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
    e.Press(R36_RIGHT, 2);   // hair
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
    e.Press(R36_RIGHT, 2);   // hair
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

TEST(CharacterEditor, LockedPagesAreSkippedAndEveryCellIsSafe) {
    R36Character c = Hero();
    Editor e;
    R36CharacterEditorOpen(&c, R36_EDITOR_NO_WEAPONS | R36_EDITOR_NO_ARMOR | R36_EDITOR_NO_MOUNT | R36_EDITOR_NO_NAME);
    for (int page = 0; page < 20; page++) {
        e.Press(R36_RIGHT);
        e.Press(R36_X);
        e.Press(R36_DOWN, 12);
        e.Press(R36_RIGHT, 7);
        e.Press(R36_A);
        e.Press(R36_B);
    }
    e.Press(R36_START);
    for (int s : {R36_SLOT_HAND, R36_SLOT_OTHER_HAND, R36_SLOT_ARMOR, R36_SLOT_HELMET, R36_SLOT_MOUNT})
        EXPECT_EQ(R36Equipped(&c, (R36CharacterSlot)s), nullptr) << R36SlotName((R36CharacterSlot)s);
}
