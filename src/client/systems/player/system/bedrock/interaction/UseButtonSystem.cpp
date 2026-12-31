#include "client/systems/player/system/bedrock/interaction/UseButtonSystem.hpp"

namespace perlin::interaction {
    void forgetReleasedUse(Query<Read<UseInput>> users, Change<UseNeedsRelease> needsRelease,
                           Change<RepeatingUse> repeating) {
        for (const auto [actor, input] : users.each()) {
            if (!input.held) {
                needsRelease.remove(actor);
                repeating.remove(actor);
            }
        }
    }
}
