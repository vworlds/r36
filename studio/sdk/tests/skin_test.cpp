// The page for a phone held upright (skin.c): fingers to buttons. The layout is worked out without a window.
#include <gtest/gtest.h>

#include "r36.h"
#include "../src/r36_internal.h"

namespace {

struct Pressed {
    bool b[R36_BUTTON_COUNT] = {};
    Vector2 stick[2] = {};
};

Pressed Touch(std::initializer_list<R36Finger> fingers) {
    Pressed p;
    R36SkinFingers(fingers.begin(), (int)fingers.size(), p.b, p.stick);
    return p;
}

// 780x1688: a common phone at twice its CSS size. The picture is 585 tall, so the controls' centres are at y 1014.
constexpr float kY = 585 + 780 * 0.55f, kStickX = 195, kFaceX = 585, kFace = 780 * 0.125f;

class Phone : public testing::Test {
protected:
    void SetUp() override {
        R36SkinSetPhone(true);
        R36SkinLayout(780, 1688);
        Touch({});
    }
    void TearDown() override {
        Touch({});
        R36SkinSetPhone(false);
    }
};

}  // namespace

TEST_F(Phone, ThePictureIsOnTopAndAsWideAsThePhone) {
    Rectangle s = R36SkinScreenRect();
    EXPECT_FLOAT_EQ(s.y, 0);
    EXPECT_FLOAT_EQ(s.width, 780);
    EXPECT_FLOAT_EQ(s.height, 585);
}

TEST_F(Phone, OneThumbMovesWhileTheOtherPresses) {
    Pressed p = Touch({{1, {kStickX + 140, kY}}, {2, {kFaceX, kY + kFace}}});
    EXPECT_FLOAT_EQ(p.stick[0].x, 1);
    EXPECT_TRUE(p.b[R36_RIGHT]);   // the joystick is the d-pad too
    EXPECT_FALSE(p.b[R36_UP] || p.b[R36_DOWN] || p.b[R36_LEFT]);
    EXPECT_TRUE(p.b[R36_B]);
    EXPECT_FALSE(p.b[R36_A] || p.b[R36_X] || p.b[R36_Y]);
}

TEST_F(Phone, TheJoystickKeepsItsThumbUntilItIsLifted) {
    Touch({{7, {kStickX, kY}}});
    Pressed p = Touch({{7, {kFaceX + kFace, kY}}});   // slid as far as the A button
    EXPECT_FLOAT_EQ(p.stick[0].x, 1);
    EXPECT_FALSE(p.b[R36_A]);
    p = Touch({});
    EXPECT_FLOAT_EQ(p.stick[0].x, 0);
    EXPECT_FALSE(p.b[R36_RIGHT]);
    EXPECT_TRUE(Touch({{8, {kFaceX + kFace, kY}}}).b[R36_A]);
}

TEST_F(Phone, AThumbBetweenTwoButtonsHoldsBoth) {
    Pressed p = Touch({{1, {kFaceX + kFace / 2, kY + kFace / 2}}});
    EXPECT_TRUE(p.b[R36_A] && p.b[R36_B]);
    EXPECT_FALSE(p.b[R36_X] || p.b[R36_Y]);
}

TEST_F(Phone, AShortScreenKeepsRoomForTheThumbs) {
    R36SkinLayout(768, 1024);
    Rectangle s = R36SkinScreenRect();
    EXPECT_LT(s.width, 768);
    EXPECT_GE(1024 - s.height, 768 * 0.6f);
}
