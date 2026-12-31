#include "client/systems/player/system/bedrock/interaction/UseButtonSystem.hpp"

namespace perlin::interaction {
    void forgetReleasedUse(Query<Read<UseInput>> users, Change<UseNeedsRelease> needsRelease,
                           Change<RepeatingUse> repeating, Change<HeldUseEnded> ended) {
        for (const auto [actor, input] : users.each()) {
            if (!input.held) {
                needsRelease.remove(actor);
                repeating.remove(actor);
            }
            if (!input.held || input.pressed) {
                ended.remove(actor);
            }
        }
    }
}
