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
