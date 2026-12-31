#include "client/systems/player/system/bedrock/interaction/UseStartActionSystem.hpp"

namespace perlin::interaction {
    void applyUseStart(Query<Read<StartUseRequest>> starting, Change<StartUseRequest> requests,
                       Change<UsingItem> users, Change<UseNeedsRelease> needsRelease,
                       Change<RepeatingUse> repeating) {
        for (const auto [actor, request] : starting.each()) {
            users.put(actor, request.use);
            needsRelease.remove(actor);
            repeating.set(actor, !request.use.brushedBlock);
        }
        requests.clear();
    }
}
