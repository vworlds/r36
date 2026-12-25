// The title menu's rules (src/rules/menu.hpp).
#include <gtest/gtest.h>
#include "rules/menu.hpp"

using namespace snails::menu;
using enum snails::menu::Item;

TEST(Menu, AFreshGameHasNothingToContinueOrReset) {
    EXPECT_EQ(Items(1, 1, true), (std::vector{NewGame, ChooseLevel, Exit}));
    EXPECT_EQ(Items(1, 1, false), (std::vector{NewGame, ChooseLevel}));   // a browser: nothing to exit to
}

TEST(Menu, ProgressCanBeContinuedAndReset) {
    EXPECT_EQ(Items(4, 4, true), (std::vector{Continue, NewGame, ChooseLevel, ResetProgress, Exit}));
    EXPECT_EQ(Items(1, 10, true), (std::vector{NewGame, ChooseLevel, ResetProgress, Exit}));   // every level beaten
}

TEST(Menu, MovingWrapsRound) {
    EXPECT_EQ(Step(0, 5, -1), 4);
    EXPECT_EQ(Step(4, 5, 1), 0);
    EXPECT_EQ(Step(2, 5, 1), 3);
}

TEST(Menu, TheGridStopsAtItsEdges) {
    EXPECT_EQ(GridMove(1, -1, 0, 10), 1);
    EXPECT_EQ(GridMove(1, 0, -1, 10), 1);
    EXPECT_EQ(GridMove(5, 1, 0, 10), 5);
    EXPECT_EQ(GridMove(3, 0, 1, 10), 8);
    EXPECT_EQ(GridMove(8, 0, 1, 10), 8);
    EXPECT_EQ(GridMove(10, 1, 1, 10), 10);
    EXPECT_EQ(GridMove(4, 0, 1, 7), 7);   // a short last row
    EXPECT_EQ(GridMove(7, 1, 0, 7), 7);
    for (int l = 1; l <= 10; l++)
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++) {
                const int to = GridMove(l, dx, dy, 10);
                EXPECT_TRUE(to >= 1 && to <= 10) << l << " " << dx << " " << dy;
            }
}

TEST(Menu, WinningUnlocksTheNextLevelAndNeverLocksOne) {
    EXPECT_TRUE(Unlocked(1, 0));
    EXPECT_FALSE(Unlocked(2, 1));
    EXPECT_EQ(Reached(1, 1, 10), 2);
    EXPECT_EQ(Reached(7, 2, 10), 7);     // an old level played again
    EXPECT_EQ(Reached(10, 10, 10), 10);
    EXPECT_EQ(NextLevel(9, 10), 10);
    EXPECT_EQ(NextLevel(10, 10), 1);
}
