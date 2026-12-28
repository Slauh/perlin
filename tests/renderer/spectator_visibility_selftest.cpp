#include "client/systems/actor/EntityVisibility.hpp"
#include "client/systems/renderer/gpu/passes/SpectatorVisibility.hpp"
#include <cassert>
#include <limits>

int main() {
    using namespace perlin::entity;
    constexpr uint64_t invisible = 1ull << 5;
    assert(PlayerModelHidden(invisible, 1, true, false));
    assert(!PlayerModelHidden(invisible, 1, true, true));
    assert(PlayerModelHidden(invisible, 1, false, true));
    assert(PlayerModelHidden(invisible, 0, true, true));
    assert(PlayerModelHidden(invisible, std::numeric_limits<float>::quiet_NaN(), true, true));
    assert(!RenderHiddenEquipment(invisible, 1, true, true));
    assert(RenderHiddenEquipment(invisible, 1, true, false));
    unsigned grace = perlin::NextCullGrace(0, true, true);
    assert(grace == 3);
    for (unsigned i = 0; i < 3; ++i) {
        grace = perlin::NextCullGrace(grace, true, false);
        assert(grace == 2 - i);
    }
    assert(perlin::NextCullGrace(1, true, true) == 3);
    assert(perlin::NextCullGrace(3, false, true) == 0);
}
