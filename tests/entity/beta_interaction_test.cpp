#include "world/level/BetaPortal.hpp"
#include "client/systems/player/component/bedrock/interaction/UseClock.hpp"
#include "client/systems/player/system/shared/BetaInteraction.hpp"
#include "client/systems/hand/Swing.hpp"
#include <gtest/gtest.h>

namespace perlin::interaction {
    TEST(BetaInteraction, MiningRepeatsEveryFiveTicksUntilRelease) {
        entt::registry actors;
        entt::handle self{actors, actors.create()};
        hand::Swing arm;
        for (int tick = 0; tick < 25; ++tick) {
            const bool repeat = betaAttackDue(self, true, tick == 0);
            EXPECT_EQ(repeat, tick > 0 && tick % 5 == 0);
            if (tick == 0 || repeat)
                arm.StartBeta();
            arm.Tick(8);
            EXPECT_EQ(arm.anim, (tick % 5) / 8.0f);
        }
        EXPECT_FALSE(betaAttackDue(self, false, false));
        EXPECT_EQ(self.get<BetaAttack>().elapsed, 0);
    }

    TEST(BetaInteraction, AirResetsOnSurfaceAndDepletionCyclesEverySecond) {
        entt::registry actors;
        entt::handle self{actors, actors.create()};
        auto& breath = self.emplace<BetaBreath>();
        breath.submerged = true;
        for (int tick = 1; tick <= 340; ++tick) {
            ecs::system<breatheBeta>(actors);
            EXPECT_EQ(breath.air, tick <= 300 ? 300 - tick : -((tick - 300) % 20));
        }
        breath.submerged = false;
        ecs::system<breatheBeta>(actors);
        EXPECT_EQ(breath.air, 300);
    }
}

TEST(BetaPortal, ChargeDecayAndArrival) {
    perlin::BetaPortal portal;
    for (int i = 0; i < 80; ++i)
        EXPECT_FALSE(portal.Tick(true));
    EXPECT_TRUE(portal.Tick(true));
    portal.Arrive();
    for (int i = 0; i < 100; ++i)
        EXPECT_FALSE(portal.Tick(true));
    EXPECT_EQ(portal.charge, 0);
    for (int i = 0; i < 9; ++i)
        portal.Tick(false);
    EXPECT_FALSE(portal.Tick(true));
    EXPECT_EQ(portal.charge, 0);
    for (int i = 0; i < 10; ++i)
        portal.Tick(false);
    for (int i = 0; i < 20; ++i)
        portal.Tick(true);
    EXPECT_NEAR(portal.charge, 0.25, 0.00001);
    portal.Tick(false);
    EXPECT_NEAR(portal.charge, 0.2, 0.00001);
    EXPECT_EQ(portal.Opacity(0), 0);
    EXPECT_FLOAT_EQ(portal.Opacity(0.5f), 0.25f);
    EXPECT_EQ(portal.Opacity(1), 1);
}

TEST(BetaInteraction, RepeatUsesTicksWhileModernUsesTime) {
    perlin::interaction::UseClock clock;
    clock.sinceUse = 1;
    EXPECT_TRUE(clock.repeatDue());
    clock.beta = true;
    clock.lastUseTick = 10;
    clock.tick = 14;
    EXPECT_FALSE(clock.repeatDue());
    clock.sinceUse = 0;
    ++clock.tick;
    EXPECT_TRUE(clock.repeatDue());
    clock.beta = false;
    EXPECT_FALSE(clock.repeatDue());
}
