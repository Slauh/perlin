#include "world/level/BetaLeaves.hpp"
#include <cassert>

using namespace perlin::server::beta;

int main() {
    for (int d = 1; d <= 5; ++d) {
        const auto result = CheckLeaf([&](int x, int y, int z) {
            if (y || z || x < 0)
                return SupportCell::Empty;
            return x == d ? SupportCell::Wood : SupportCell::Leaf;
        });
        assert(result == (d <= 4 ? LeafState::Supported : LeafState::Unsupported));
    }
    assert(CheckLeaf([](int x, int, int) {
        return x == -1 ? SupportCell::Unloaded : SupportCell::Leaf;
    }) == LeafState::Deferred);
    assert(CheckLeaf([](int, int, int) { return SupportCell::Leaf; }) == LeafState::Unsupported);
    assert(CheckLeaf([](int x, int y, int z) {
        return x == 1 && y == 1 && z == 0 ? SupportCell::Wood : SupportCell::Empty;
    }) == LeafState::Unsupported);
}
