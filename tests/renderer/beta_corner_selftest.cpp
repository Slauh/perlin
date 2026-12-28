#include "client/systems/gfx/BetaLight.hpp"
#include <cassert>
#include <cmath>

int main() {
    using namespace perlin::beta_light;
    for (int i = 0; i < 65536; ++i) {
        const int a = i & 15, b = (i >> 4) & 15, c = (i >> 8) & 15, d = i >> 12;
        const float level = Corner(a, b, c, d);
        assert(level >= 0 && level <= 15);
        const int k = static_cast<int>(level);
        const float lit = std::lerp(Curve(k), Curve(std::min(k + 1, 15)), level - k);
        assert(std::abs(lit - (Curve(a) + Curve(b) + Curve(c) + Curve(d)) / 4) < 0.00001f);
    }
}
