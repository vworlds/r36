// R36SetPower off the console: remembered (it shows in `r36 status`), and wrong values are ignored.
#include <gtest/gtest.h>

#include "r36.h"
#include "../src/r36_internal.h"

TEST(Power, NormalUntilTheGameAsks) {
    EXPECT_STREQ(R36InternalPowerName(), "normal");
    R36SetPower(R36_POWER_HIGH);
    EXPECT_STREQ(R36InternalPowerName(), "high");
    R36SetPower((R36Power)7);
    R36SetPower((R36Power)-1);
    EXPECT_STREQ(R36InternalPowerName(), "high");
    R36SetPower(R36_POWER_LOW);
    EXPECT_STREQ(R36InternalPowerName(), "low");
    R36SetPower(R36_POWER_NORMAL);
    EXPECT_STREQ(R36InternalPowerName(), "normal");
}
