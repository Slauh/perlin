#include "server/level/BetaPortalSite.hpp"
#include <cassert>

using perlin::server::FindBetaPortalSite;

int main() {
    const auto empty = [](int, int, int) {
        return true;
    };
    const auto solid = [](int, int, int) {
        return false;
    };
    for (int y : {4, 80, 127}) {
        auto site = FindBetaPortalSite(-1, y, 16, 0, empty, solid);
        assert(site.platform && site.y == std::clamp(y, 70, 118));
    }
    const auto air = [](int, int y, int) {
        return (y >= 34 && y < 50) || y >= 91;
    };
    const auto ground = [](int, int y, int) {
        return y == 33 || y == 90;
    };
    for (int axis = 0; axis < 4; ++axis) {
        auto site = FindBetaPortalSite(-1, 39, 16, axis, air, ground);
        assert(!site.platform && site.y == 34 && site.axis == 1 - (axis & 1));
        assert(site.x == (axis == 3 ? -2 : -1) && site.z == (axis == 2 ? 15 : 16));
    }
    auto ledge = FindBetaPortalSite(0, 60, 0, 1, air, [](int, int y, int z) {
        return z == 0 && y == 90;
    });
    assert(!ledge.platform && ledge.y == 91 && ledge.z == 0);
}
