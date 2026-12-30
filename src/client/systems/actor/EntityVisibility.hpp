#pragma once
#include <cmath>
#include <cstdint>
#include <optional>

namespace perlin::entity {
    inline bool HiddenByMetadata(uint64_t flags, float scale) {
        constexpr uint64_t invisible = 1ull << 5;
        return (flags & invisible) != 0 || !std::isfinite(scale) || scale <= 0.0f;
    }
    inline bool PlayerModelHidden(uint64_t flags, float scale, bool isPlayer, bool spectatorView) {
        return HiddenByMetadata(flags, scale) &&
               !(spectatorView && isPlayer && std::isfinite(scale) && scale > 0);
    }
    inline bool RenderHiddenEquipment(uint64_t flags, float scale, bool hasEquipment, bool spectator) {
        constexpr uint64_t invisible = 1ull << 5;
        return (flags & invisible) != 0 && std::isfinite(scale) && scale > 0.0f && hasEquipment && !spectator;
    }
    // The dedicated always-show byte uses 0xff as an unchanged sentinel.
    inline std::optional<bool> DecodeAlwaysShowName(int64_t value) {
        if (value < -128 || value > 255 || value == -1 || value == 255)
            return std::nullopt;
        return value != 0;
    }
    // The server decides which names always show. Every other name only shows on the actor in the crosshair.
    inline bool ShowsName(uint64_t flags, float scale, bool alwaysShow, bool pointed) {
        constexpr uint64_t invisible = 1ull << 5;
        return (flags & invisible) == 0 && std::isfinite(scale) && scale >= 0.0f && (alwaysShow || pointed);
    }
}
