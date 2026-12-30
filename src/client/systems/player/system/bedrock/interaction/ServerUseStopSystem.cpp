#include "client/systems/player/system/bedrock/interaction/ServerUseStopSystem.hpp"
#include "world/item/Items.hpp"

namespace perlin::interaction {
    namespace {
        // Only the player lets go of these. A late stop of the server belongs to the use before.
        bool heldUntilReleased(const UsingItem& use) {
            using enum items::UseKind;
            const auto kind = items::find(use.item.name).useKind;
            return kind == Bow || kind == Crossbow || kind == Trident || kind == Spear || kind == Shield ||
                   kind == Spyglass;
        }
    }

    void requestServerUseStop(Query<Read<UsingItem>, Has<ServerStoppedUse>, Without<EndUseRequest>> stopped,
                              Change<ServerStoppedUse> reports, Change<EndUseRequest> requests) {
        for (const auto [actor, use] : stopped.each()) {
            if (!heldUntilReleased(use))
                requests.put(actor, EndUseRequest::ServerStop);
        }
        reports.clear();
    }
}
