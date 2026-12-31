#include "client/systems/player/system/bedrock/interaction/UseEndActionSystem.hpp"

namespace perlin::interaction {
    void applyUseEnd(Query<Read<EndUseRequest>, Maybe<UsingItem>> ending, Change<EndUseRequest> requests,
                     Change<UsingItem> users, Change<UseNeedsRelease> needsRelease,
                     Change<RepeatingUse> repeating) {
        for (const auto [actor, reason] : ending.each()) {
            const auto* use = ending.find<UsingItem>(actor);
            if (use && use->oncePerPress && reason == EndUseRequest::ServerStop) {
                needsRelease.put(actor, {use->item});
            }
            if (reason == EndUseRequest::Release) {
                repeating.remove(actor);
            }
            users.remove(actor);
        }
        requests.clear();
    }
}
