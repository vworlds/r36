// Where a new simulator window opens among the ones already running (simwindow.c).
#include <gtest/gtest.h>

#include <vector>

#include "raylib.h"

extern "C" Rectangle R36InternalPlaceWindow(Rectangle want, const Rectangle *monitors, int monitorCount, const Rectangle *others, int count);

namespace {
const std::vector<Rectangle> kMonitors = {{1920, 1440, 2048, 1280}, {1141, 0, 3440, 1440}};   // a laptop, a wide screen above
Rectangle Place(Rectangle want, const std::vector<Rectangle> &others) {
    return R36InternalPlaceWindow(want, kMonitors.data(), (int)kMonitors.size(), others.data(), (int)others.size());
}
bool Overlap(Rectangle a, Rectangle b) { return CheckCollisionRecs(a, b); }
}  // namespace

TEST(SimWindow, InItsPlaceWhenFree) {
    Rectangle r = Place({2000, 200, 680, 1000}, {{3000, 200, 680, 1000}});
    EXPECT_EQ(r.x, 2000);
    EXPECT_EQ(r.y, 200);
}

TEST(SimWindow, BesideTheOldOneThenOnTheLeft) {
    const Rectangle old = {3000, 200, 680, 1000};
    Rectangle second = Place(old, {old});
    EXPECT_EQ(second.x, 3000 + 680 + 16);
    EXPECT_EQ(second.y, 200);
    Rectangle third = Place(old, {old, second});   // no room left on the right
    EXPECT_EQ(third.x, 3000 - 680 - 16);
}

TEST(SimWindow, ManyNeverStackAndFillTheSameMonitorFirst) {
    const Rectangle want = {2500, 300, 680, 1000};
    std::vector<Rectangle> open;
    for (int i = 0; i < 6; i++) {
        Rectangle r = Place(want, open);
        for (const auto &o : open) EXPECT_FALSE(Overlap(r, o)) << i;
        if (i < 4) EXPECT_LT(r.y, 1440) << i;   // four fit on the wide screen from there
        open.push_back(r);
    }
}

TEST(SimWindow, WithNoRoomAnywhereNotExactlyOnTop) {
    const Rectangle want = {2000, 100, 680, 1000};
    std::vector<Rectangle> open = {{0, 0, 9000, 9000}, want};
    Rectangle r = Place(want, open);
    EXPECT_EQ(r.x, 2040);
    EXPECT_EQ(r.y, 140);
}

TEST(SimWindow, AMonitorThatIsGone) {
    Rectangle r = Place({9000, 9000, 680, 1000}, {});
    EXPECT_GE(r.x, 1920);
    EXPECT_GE(r.y, 1440);
}
