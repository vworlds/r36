// main() of a game's tests (r36_game TESTS, `r36 test`): GoogleTest's, run from the game's folder so tests load
// assets/ like the game does. No window is opened: the rules run headless. (Games do not need gtest_main.)
#include <gtest/gtest.h>

#include <cstdlib>
#include <unistd.h>

#include "raylib.h"

extern "C" void R36World2DReset(void);

// Every test starts with an empty 2D layer: what the last one loaded (maps, sheets, sprites) is freed after it. Without
// this, maps loaded by tests that start no scene were never freed (a game's whole test run once took 20 GB).
class FreshLayer : public testing::EmptyTestEventListener {
    void OnTestEnd(const testing::TestInfo &) override { R36World2DReset(); }
};

int main(int argc, char **argv) {
    SetTraceLogLevel(LOG_WARNING);
    const char *dir = getenv("R36_GAME_DIR");
    if (!dir) dir = R36_GAME_SOURCE_DIR;
    if (chdir(dir) != 0) return 2;
    testing::InitGoogleTest(&argc, argv);
    testing::UnitTest::GetInstance()->listeners().Append(new FreshLayer);
    return RUN_ALL_TESTS();
}
