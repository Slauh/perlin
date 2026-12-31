#include "client/systems/player/system/bedrock/interaction/ChargedCrossbowSystem.hpp"

namespace perlin::interaction {
    void holdBackChargedCrossbow(Query<Has<CrossbowCharged>> loaded, Change<CrossbowCharged> charged,
                                 Change<RepeatingUse> repeating) {
        for (const auto [actor] : loaded.each()) {
            repeating.remove(actor);
        }
        charged.clear();
    }
}
