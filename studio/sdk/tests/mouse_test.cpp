// The mouse for tools: clicked hints press their button, and the character editor and the keyboard obey it. No window.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "r36.h"
#include "../src/character.h"
#include "../src/r36_internal.h"

namespace {

struct Hand {   // a mouse over an SDK page, driven as r36.c does
    bool down[R36_BUTTON_COUNT] = {}, prev[R36_BUTTON_COUNT] = {};
    void Frame(float x, float y, bool pressed, float wheel = 0) {
        memcpy(prev, down, sizeof down);
        memset(down, 0, sizeof down);
        R36InternalMouseUpdate({x, y}, pressed, wheel, true, down);
        if (!R36InternalKeyboardUpdate(down, prev, {0, 0}, {0, 0}, 1 / 60.0f)) R36InternalCharacterEditorUpdate(down, prev, {0, 0}, 1 / 60.0f);
    }
    void Click(float x, float y) {
        Frame(x, y, false);
        Frame(x, y, true);
        Frame(x, y, false);
    }
};

}  // namespace

TEST(Mouse, AClickedHintHoldsItsButtonUntilItIsLetGo) {
    bool buttons[R36_BUTTON_COUNT] = {};
    R36InternalMouseUpdate({10, 10}, false, 0, true, buttons);
    R36InternalMouseTarget({100, 100, 80, 30}, R36_X);
    R36InternalMouseUpdate({120, 110}, true, 0, true, buttons);
    EXPECT_TRUE(buttons[R36_X]);
    EXPECT_FALSE(R36InternalMouse()->pressed);   // used: nothing under the hint is clicked too
    buttons[R36_X] = false;
    R36InternalMouseUpdate({500, 500}, true, 0, true, buttons);
    EXPECT_TRUE(buttons[R36_X]);
    buttons[R36_X] = false;
    R36InternalMouseUpdate({500, 500}, false, 0, true, buttons);
    EXPECT_FALSE(buttons[R36_X]);
}

TEST(Mouse, APageHidesTheHintsUnderIt) {
    bool buttons[R36_BUTTON_COUNT] = {};
    R36InternalMouseTarget({100, 100, 80, 30}, R36_X);
    R36InternalMousePage();
    R36InternalMouseUpdate({120, 110}, true, 0, false, buttons);
    EXPECT_FALSE(buttons[R36_X]);
    EXPECT_TRUE(R36InternalMouse()->pressed);
    R36InternalMouseUpdate({120, 110}, false, 0, false, buttons);   // no page and not a tool: a game sees no mouse
    EXPECT_FALSE(R36InternalMouse()->active);
}

TEST(Mouse, TheButtonsHideItUntilItMoves) {
    bool none[R36_BUTTON_COUNT] = {}, a[R36_BUTTON_COUNT] = {};
    a[R36_A] = true;
    R36InternalMouseUpdate({200, 200}, false, 0, true, none);
    R36InternalMouseUpdate({210, 200}, false, 0, true, none);
    EXPECT_TRUE(R36InternalMouse()->active);
    R36InternalMouseUpdate({210, 200}, false, 0, true, a);
    R36InternalMouseUpdate({210, 200}, false, 0, true, none);
    EXPECT_FALSE(R36InternalMouse()->active);
    R36InternalMouseUpdate({220, 200}, false, 0, true, none);
    EXPECT_TRUE(R36InternalMouse()->active);
    R36InternalMouseUpdate({-20, 200}, false, 0, true, none);   // off the screen
    EXPECT_FALSE(R36InternalMouse()->active);
}

TEST(Mouse, DressesACharacterInTheEditor) {
    R36Character c = R36NewCharacter();
    Hand hand;
    R36CharacterEditorOpen(&c, 0);
    float menu = 424 + (6 * 96 - 8 - 14 * 41) / 2.0f;   // the 14 categories: body, skin, eyes, hair...
    hand.Click(menu + 41 * 3 + 19, 154);   // hair
    hand.Click(424 + 58 * 4 + 10, 200);    // its fifth colour
    hand.Click(424 + 96 * 2 + 40, 280);    // the third cell: the second hair
    hand.Click(menu + 41 * 10 + 19, 154);  // weapons
    hand.Frame(600, 400, false, -1);       // the wheel: a row down
    hand.Click(424 + 40, 280);             // so the first cell in view is the seventh: the sixth weapon
    bool start[R36_BUTTON_COUNT] = {}, none[R36_BUTTON_COUNT] = {};
    start[R36_START] = true;
    R36InternalCharacterEditorUpdate(start, none, {0, 0}, 1 / 60.0f);
    R36InternalCharacterEditorUpdate(none, start, {0, 0}, 1 / 60.0f);
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_DONE);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAIR), R36PartName(R36_SLOT_HAIR, 1));
    EXPECT_EQ(memcmp(&c.hair, &R36_CHAR_HAIRS[4], sizeof(Color)), 0);
    EXPECT_STREQ(R36Equipped(&c, R36_SLOT_HAND), R36PartName(R36_SLOT_HAND, 5));
}

TEST(Mouse, ClicksAndRealKeysTypeOnTheKeyboard) {
    char text[16] = "";
    Hand hand;
    R36KeyboardOpen(text, sizeof text, 100, 100, 0);
    float top = 100 + 10 + 36 + 8;
    hand.Click(100 + 10 + 36 * 2 + 16, top + 36 + 16);   // "e"
    R36InternalKeyboardTyped('D');
    R36InternalKeyboardTyped('x');
    R36InternalKeyboardTyped('\b');
    R36InternalKeyboardTyped(0x1F600);                   // not in the font: nothing
    hand.Click(100 + 10 + 36 * 8 + 16, top + 36 * 4 + 16);   // OK
    EXPECT_EQ(R36KeyboardResult(), R36_KEYBOARD_DONE);
    EXPECT_STREQ(text, "eD");
}

TEST(Mouse, MixesAColourKeepsItAndForgetsIt) {
    const char *file = "/tmp/r36_test_colors.txt";
    remove(file);
    setenv("R36_COLORS", file, 1);
    auto kept = [&] {
        std::string all;
        char line[32];
        FILE *f = fopen(file, "r");
        while (f && fgets(line, sizeof line, f)) all += line;
        if (f) fclose(f);
        return all;
    };
    auto button = [](R36Button b) {
        bool on[R36_BUTTON_COUNT] = {}, none[R36_BUTTON_COUNT] = {};
        on[b] = true;
        R36InternalCharacterEditorUpdate(on, none, {0, 0}, 1 / 60.0f);
        R36InternalCharacterEditorUpdate(none, on, {0, 0}, 1 / 60.0f);
    };
    R36Character c = R36NewCharacter();
    Hand hand;
    R36CharacterEditorOpen(&c, 0);
    float menu = 424 + (6 * 96 - 8 - 14 * 41) / 2.0f, hair = menu + 41 * 3 + 19, plus = 424 + 52 * 10 + 20;
    hand.Click(hair, 154);
    hand.Click(plus, 210);
    for (int i = 0; i < 3; i++) {   // drag each slider to its end, past it: hue 359.9, all the strength, all the light
        hand.Frame(700, 434 + i * 52, false);
        hand.Frame(700, 434 + i * 52, true);
        hand.Frame(1015, 300, true);
        hand.Frame(1015, 300, false);
    }
    button(R36_Y);   // keeps it
    EXPECT_EQ(kept(), "#ff0000\n");
    button(R36_Y);   // once
    EXPECT_EQ(kept(), "#ff0000\n");
    hand.Click(600, 434 + 104);   // no light: black
    button(R36_Y);
    EXPECT_EQ(kept(), "#000000\n#ff0000\n");
    button(R36_B);   // back: the hair is as it was
    hand.Click(plus, 210);
    hand.Click(424 + 4 + 56 + 15, 310);   // the second kept one: used at once
    hand.Click(plus, 210);
    hand.Click(424 + 4 + 38, 284);        // the first one's cross
    EXPECT_EQ(kept(), "#ff0000\n");
    button(R36_X);   // on the one that is left
    EXPECT_EQ(kept(), "");
    for (const char *code : {"C8642c", "12"}) {   // its code; one that is not a colour changes nothing
        button(R36_X);
        for (const char *k = code; *k; k++) R36InternalKeyboardTyped(*k);
        bool on[R36_BUTTON_COUNT] = {}, none[R36_BUTTON_COUNT] = {};
        on[R36_START] = true;
        R36InternalKeyboardUpdate(on, none, {0, 0}, {0, 0}, 1 / 60.0f);
        R36InternalKeyboardUpdate(none, on, {0, 0}, {0, 0}, 1 / 60.0f);
        hand.Frame(0, 0, false);
    }
    button(R36_A);
    button(R36_START);
    EXPECT_EQ(R36CharacterEditorResult(), R36_EDITOR_DONE);
    EXPECT_EQ(c.hair.r, 0xc8);
    EXPECT_EQ(c.hair.g, 0x64);
    EXPECT_EQ(c.hair.b, 0x2c);
    unsetenv("R36_COLORS");
    remove(file);
}
