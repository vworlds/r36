// The on-screen keyboard's editing, driven the way r36.c drives it (buttons and sticks each frame), no window.
#include <gtest/gtest.h>

#include <cstring>

#include "r36.h"
#include "../src/r36_internal.h"

namespace {

struct Pad {
    bool down[R36_BUTTON_COUNT] = {}, prev[R36_BUTTON_COUNT] = {};
    Vector2 right = {0, 0};
    void Frame() {
        R36InternalKeyboardUpdate(down, prev, Vector2{0, 0}, right, 1 / 60.0f);
        memcpy(prev, down, sizeof down);
    }
    void Press(R36Button b) {   // down one frame, up the next
        down[b] = true;
        Frame();
        down[b] = false;
        Frame();
    }
};

}  // namespace

TEST(Keyboard, TypesAndFinishes) {
    char text[16] = "";
    R36KeyboardOpen(text, sizeof text, 0, 0, 0);
    Pad pad;
    pad.Press(R36_A);   // it opens on "q"
    pad.Press(R36_RIGHT);
    pad.Press(R36_A);   // "w"
    pad.Press(R36_Y);   // space
    EXPECT_STREQ(text, "");   // the buffer changes only on OK
    pad.Press(R36_START);
    EXPECT_EQ(R36KeyboardResult(), R36_KEYBOARD_DONE);
    EXPECT_EQ(R36KeyboardResult(), R36_KEYBOARD_CLOSED);   // reported once
    EXPECT_STREQ(text, "qw ");
}

TEST(Keyboard, CursorInsertsAndDeletes) {
    char text[16] = "abcd";
    R36KeyboardOpen(text, sizeof text, 0, 0, 0);
    Pad pad;
    pad.right = {-1, 0};   // the right stick moves the cursor left: one step, then repeats after a pause
    pad.Frame();
    pad.right = {0, 0};
    pad.Frame();
    pad.right = {-1, 0};
    pad.Frame();
    pad.right = {0, 0};
    pad.Frame();           // cursor: ab|cd
    pad.Press(R36_B);      // deletes "b"
    pad.Press(R36_X);      // shift
    pad.Press(R36_A);      // "Q"
    pad.Press(R36_START);
    EXPECT_EQ(R36KeyboardResult(), R36_KEYBOARD_DONE);
    EXPECT_STREQ(text, "aQcd");
}

TEST(Keyboard, CancelKeepsTheText) {
    char text[16] = "keep";
    R36KeyboardOpen(text, sizeof text, 0, 0, R36_KEYBOARD_PASSWORD);
    Pad pad;
    pad.Press(R36_B);
    pad.Press(R36_SELECT);
    EXPECT_EQ(R36KeyboardResult(), R36_KEYBOARD_CANCELLED);
    EXPECT_STREQ(text, "keep");
    EXPECT_FALSE(R36KeyboardIsOpen());
}

TEST(Keyboard, StartAndSelectTogetherIsNotOk) {   // both held goes back to the menu, not OK or cancel
    char text[16] = "";
    R36KeyboardOpen(text, sizeof text, 0, 0, 0);
    Pad pad;
    pad.down[R36_START] = pad.down[R36_SELECT] = true;
    pad.Frame();
    pad.down[R36_START] = pad.down[R36_SELECT] = false;
    pad.Frame();
    EXPECT_TRUE(R36KeyboardIsOpen());
}

// A buffer size of 0 (or less) used to wrap around in strncpy and crash; now nothing can be typed.
TEST(Keyboard, ABufferWithoutRoom) {
    char text[4] = "abc";
    R36KeyboardOpen(text, 0, 0, 0, 0);
    Pad pad;
    pad.Press(R36_A);
    pad.Press(R36_START);
    EXPECT_EQ(R36KeyboardResult(), R36_KEYBOARD_DONE);
    EXPECT_STREQ(text, "abc");
}
