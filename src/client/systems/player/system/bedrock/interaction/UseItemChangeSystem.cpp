#include "client/systems/player/system/bedrock/interaction/UseItemChangeSystem.hpp"

namespace perlin::interaction {
    void cancelChangedUse(Query<Read<HeldItem>, Read<UsingItem>> users,
                          Query<Read<HeldItem>, Read<UseNeedsRelease>> waiting,
                          Change<EndUseRequest> requests, Change<UseNeedsRelease> needsRelease) {
        for (const auto [actor, held, use] : users.each()) {
            if (!held.continues(use.item)) {
                requests.put(actor, EndUseRequest::Cancel);
            }
        }
        for (const auto [actor, held, last] : waiting.each()) {
            if (!held.continues(last.item)) {
                needsRelease.remove(actor);
            }
        }
    }
}
