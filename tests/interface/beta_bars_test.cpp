#include "client/systems/hud/BetaBars.hpp"
#include <gtest/gtest.h>

TEST(BetaBars, AirSharesLeftEdgeWithHeartsAndClearsArmor) {
    const perlin::ui::BetaBars bars(321, 180);
    EXPECT_EQ(bars.Heart(0), 69);
    EXPECT_EQ(bars.Heart(9), 141);
    EXPECT_EQ(bars.baseline, 148);
    EXPECT_EQ(bars.SelectionX(0), 68);
    EXPECT_EQ(bars.SelectionX(8), 228);
    EXPECT_EQ(bars.SelectionY(), 157);
    EXPECT_EQ(bars.BubbleY(), 139);
    EXPECT_EQ(bars.Armor(0), 242);
    EXPECT_EQ(bars.Armor(9), 170);
}
