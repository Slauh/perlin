#pragma once
#include <optional>

namespace perlin::movement {
    struct SneakSpeed {
        int swiftSneak = 0;
        float scale = 0.3f;
        std::optional<float> chosen; // by a mod
    };
}
