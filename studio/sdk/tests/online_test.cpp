// Online: which addresses a game may go to, and what is refused before anything leaves the computer.
#include <gtest/gtest.h>

#include "r36.h"
#include "../src/r36_internal.h"

static const char *const LIST[] = {"https://levels.example.com/david/", "http://localhost:8000/", nullptr};

TEST(Online, AnAddressMustStartLikeOneInTheList) {
    EXPECT_TRUE(R36InternalOnlineAllowed("https://levels.example.com/david/next?seed=3", LIST, false));
    EXPECT_TRUE(R36InternalOnlineAllowed("https://levels.example.com/david/", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/other/next", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com.evil.net/david/", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://evil.net/https://levels.example.com/david/", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("http://levels.example.com/david/", LIST, true));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://LEVELS.example.com/david/", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed(nullptr, LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/", nullptr, false));
}

TEST(Online, AnAddressCannotLeaveItsFolderOrHideAnotherHost) {
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/../admin", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/%2e%2e/admin", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/%2E%2E/admin", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/a b", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/a\nb", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/a#b", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://levels.example.com/david/a\\b", LIST, false));
    EXPECT_TRUE(R36InternalOnlineAllowed("https://levels.example.com/david/a?next=..", LIST, false));   // only a value
    static const char *const OPEN[] = {"https://user@evil.net/", "https://nopath.example.com", nullptr};
    EXPECT_FALSE(R36InternalOnlineAllowed("https://user@evil.net/x", OPEN, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("https://nopath.example.com.evil.net/x", OPEN, false));
}

TEST(Online, PlainHttpIsOnlyForThisComputerAndNeverOnTheConsole) {
    EXPECT_TRUE(R36InternalOnlineAllowed("http://localhost:8000/level", LIST, true));
    EXPECT_FALSE(R36InternalOnlineAllowed("http://localhost:8000/level", LIST, false));
    EXPECT_FALSE(R36InternalOnlineAllowed("http://localhost:8000.evil.net/level", LIST, true));
}

// This test program's game.toml lists no address, so nothing may leave.
TEST(Online, AGameWithoutAListGoesNowhere) {
    R36OnlineCancel();
    EXPECT_EQ(R36Online(), R36_ONLINE_IDLE);
    EXPECT_STREQ(R36OnlineError(), "");
    EXPECT_FALSE(R36Download("https://example.com/file", "file.bin"));
    EXPECT_EQ(R36Online(), R36_ONLINE_FAILED);
    EXPECT_STREQ(R36OnlineError(), "not allowed");
    EXPECT_FALSE(R36Upload("https://example.com/next", "{}", 2, "answer.json"));
    EXPECT_STREQ(R36OnlineError(), "not allowed");
    R36OnlineCancel();
    EXPECT_EQ(R36Online(), R36_ONLINE_IDLE);
}
