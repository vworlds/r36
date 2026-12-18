// The stick lights' colours over time (lights.c), driven with R36InternalLightsUpdateAt, no window or hardware.
#include <gtest/gtest.h>

#include "r36.h"
#include "../src/r36_internal.h"

namespace {

const Color kGreen = GREEN;   // (raylib colours are macros with commas: not inside EXPECT_EQ)
bool Same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
const Color *At(double t) {
    R36InternalLightsUpdateAt(t);
    return R36InternalStickLights();
}
struct Lights : ::testing::Test {
    void SetUp() override {
        R36StickLightsOff();
        R36SetStickLightBrightness(1);
        At(0);
    }
};

}  // namespace

TEST_F(Lights, SetOneAndAll) {
    R36SetStickLight(3, RED);
    const Color *c = At(1);
    EXPECT_TRUE(Same(c[3], RED));
    EXPECT_TRUE(Same(c[2], BLACK));
    R36SetAllStickLights(BLUE);
    c = At(2);
    for (int i = 0; i < R36_STICK_LIGHTS; i++) EXPECT_TRUE(Same(c[i], BLUE));
    R36StickLightsOff();
    EXPECT_TRUE(Same(At(3)[0], BLACK));
}

TEST_F(Lights, SpinGoesRoundClockwise) {
    At(10);
    R36StickLightEffect(R36_LIGHTS_SPIN, GREEN, 1);   // one turn a second, from light 0
    EXPECT_EQ(At(10)[0].g, kGreen.g);                  // the head starts at light 0
    EXPECT_EQ(At(10.25)[2].g, kGreen.g);               // a quarter turn later: light 2
    EXPECT_LT(At(10.25)[1].g, kGreen.g);               // with a dimmer tail behind it
    EXPECT_GT(At(10.25)[1].g, At(10.25)[0].g);
    EXPECT_EQ(At(10.25)[3].g, 0);                     // nothing ahead of it
}

TEST_F(Lights, SameEffectEveryFrameDoesNotRestart) {
    At(5);
    R36StickLightEffect(R36_LIGHTS_SPIN, GREEN, 1);
    At(5);   // effects start at the next update
    At(5.25);
    R36StickLightEffect(R36_LIGHTS_SPIN, GREEN, 1);   // games may call it every frame
    EXPECT_EQ(At(5.25)[2].g, kGreen.g);
}

TEST_F(Lights, FlashThenBack) {
    R36SetAllStickLights(BLUE);
    At(1);
    R36FlashStickLights(WHITE, 0.1f, 2);   // on 0.1 s, off 0.1 s, twice
    At(1);                                  // it starts at the next update
    EXPECT_TRUE(Same(At(1.05)[0], WHITE));
    EXPECT_TRUE(Same(At(1.15)[0], BLUE));
    EXPECT_TRUE(Same(At(1.25)[0], WHITE));
    EXPECT_TRUE(Same(At(1.5)[0], BLUE));
    EXPECT_TRUE(Same(At(1.55)[0], BLUE));   // stays over
}

TEST_F(Lights, SettingOneTakesOverFromAnEffect) {
    At(0);
    R36StickLightEffect(R36_LIGHTS_SOLID, GREEN, 1);
    At(0.5);
    R36SetStickLight(0, RED);
    const Color *c = At(10);
    EXPECT_TRUE(Same(c[0], RED));
    EXPECT_TRUE(Same(c[1], GREEN));   // the effect's look stays, frozen
}

TEST_F(Lights, Brightness) {
    R36SetAllStickLights((Color){200, 100, 0, 255});
    R36SetStickLightBrightness(0.5f);
    EXPECT_TRUE(Same(At(1)[0], (Color){100, 50, 0, 255}));
}

TEST_F(Lights, GammaKeepsDimLightsOn) {
    EXPECT_EQ(R36InternalLightGamma(0), 0);
    EXPECT_EQ(R36InternalLightGamma(255), 255);
    EXPECT_GE(R36InternalLightGamma(5), 1);
    EXPECT_LT(R36InternalLightGamma(128), 64);
}

TEST_F(Lights, PointLightsTheFacingSide) {
    R36PointStickLights(Vector2{0, -1}, WHITE);   // up: light 3 (about 12 to 1 o'clock) and its neighbours
    const Color *c = At(1);
    EXPECT_GT(c[3].r, 200);
    EXPECT_EQ(c[7].r, 0);                          // the bottom is off
    R36PointStickLights(Vector2{-1, 0.6f}, WHITE);  // left and a bit down: light 0 or 1
    c = At(2);
    EXPECT_GT(c[0].r + c[1].r, 300);
    EXPECT_EQ(c[5].r, 0);
}

TEST_F(Lights, AlphaIsBrightness) {
    R36SetAllStickLights(Fade(RED, 0.5f));
    const Color *c = At(1);
    const Color red = RED;
    EXPECT_NEAR(c[0].r, red.r / 2, 1);
    EXPECT_EQ(c[0].a, 255);
}
