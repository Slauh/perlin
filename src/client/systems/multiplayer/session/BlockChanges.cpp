#include "client/systems/multiplayer/session/BlockChanges.hpp"
#include "util/SimClock.hpp"
#include "world/level/Level.hpp"

#include <algorithm>
#include <utility>

namespace perlin::session {
    namespace {
        constexpr std::chrono::milliseconds kLateReport{750};
    }

    bool BlockChanges::TakeNamesLearned() {
        return std::exchange(namesLearned, false);
    }

    void BlockChanges::ClearCrack(int x, int y, int z) {
        std::erase_if(crackStates, [&](const CrackState& c) {
            return c.x == x && c.y == y && c.z == z;
        });
        const auto now = SimClock::Now();
        const glm::ivec3 cell{x, y, z};
        std::erase_if(clearedCracks, [&](const ClearedCrack& c) {
            return c.cell == cell || now - c.at >= kLateReport;
        });
        clearedCracks.push_back({cell, now});
    }

    bool BlockChanges::LeftCrack(glm::ivec3 cell) const {
        const auto left = std::ranges::find(clearedCracks, cell, &ClearedCrack::cell);
        return left != clearedCracks.end() && SimClock::Now() - left->at < kLateReport;
    }

    std::vector<BlockCrack> BlockChanges::Cracks(const Level& level) {
        constexpr double kJavaTimeoutSeconds = 20.0;
        constexpr double kBedrockTimeoutSeconds = 15.0;
        constexpr double kExpiredProgress = 1.25;
        constexpr int kCrackStages = 10;
        const auto now = SimClock::Now();
        std::vector<BlockCrack> out;
        for (auto it = crackStates.begin(); it != crackStates.end();) {
            const double ageSeconds = std::chrono::duration<double>(now - it->since).count();
            if (ageSeconds > (it->javaBreaker ? kJavaTimeoutSeconds : kBedrockTimeoutSeconds)) {
                it = crackStates.erase(it);
                continue;
            }
            if (it->javaBreaker) {
                out.push_back({it->x, it->y, it->z, it->javaStage});
                ++it;
                continue;
            }
            bool loaded = false;
            const auto current = level.GetBlock(it->x, it->y, it->z, loaded);
            if (!loaded || current != it->targetBlock) {
                it = crackStates.erase(it);
                continue;
            }
            const double raw = it->progress + it->perSecond * ageSeconds;
            if (raw > kExpiredProgress) {
                it = crackStates.erase(it);
                continue;
            }
            const double progress = std::clamp(raw, 0.0, 1.0);
            out.push_back(
                {it->x, it->y, it->z, std::min(kCrackStages - 1, static_cast<int>(progress * kCrackStages))});
            ++it;
        }
        return out;
    }
}
