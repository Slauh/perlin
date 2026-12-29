#pragma once

#include <algorithm>

namespace perlin::ui {
    // Include the offhand slot and mobile inventory button in the fit.
    constexpr float HotbarScale(float width, float requested) {
        return std::min(std::clamp(requested, .5f, 2.f), std::max(1.f, width / 236.f));
    }
}
