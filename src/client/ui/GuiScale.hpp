#pragma once

#include "client/systems/hud/HotbarScale.hpp"
#include <algorithm>

namespace perlin::ui {
    constexpr int ScaledGuiExtent(int pixels, int scale) {
        const int divisor = std::max(1, scale);
        return pixels > 0 ? pixels / divisor + (pixels % divisor != 0) : 0;
    }

    struct PaperDollPlacement {
        float centerX, feetY, pixelsPerBlock;
    };

    // Anchor the feet in framebuffer space. Changing pose or arm span must
    // never reposition the HUD preview. Inventory models use their own layout.
    inline PaperDollPlacement PlacePaperDoll(int guiW, int guiH, int guiScale, float option, float x = 0.f,
                                             float y = 0.f) {
        const float scale = static_cast<float>(std::max(guiScale, 1));
        const float width = std::max(0, guiW) * scale;
        const float height = std::max(0, guiH) * scale;
        const float pad = std::min({3.f * scale, width * .1f, height * .1f});
        const float block = std::min({14.85f * std::clamp(option, .5f, 2.5f) * scale,
                                      (width - 2 * pad) / 1.2f, (height - 2 * pad) / 2.05f});
        const float side = pad + .6f * block;
        const float top = pad + 2.05f * block;
        return {side + std::max(0.f, width - 2 * side) * std::clamp(x, 0.f, 1.f),
                top + std::max(0.f, height - pad - top) * std::clamp(y, 0.f, 1.f), block};
    }

    // Whether the doll stands where a chat of this size in the top left corner is drawn.
    inline bool PaperDollMeetsTopChat(int guiW, int guiH, float option, float x, float y, float chatW,
                                      float chatH) {
        const auto doll = PlacePaperDoll(guiW, guiH, 1, option, x, y);
        return doll.centerX - .6f * doll.pixelsPerBlock < chatW &&
               doll.feetY - 2.05f * doll.pixelsPerBlock < chatH;
    }

    inline int JavaGuiScale(int framebufferW, int framebufferH, int option) {
        int scale = 1;
        while ((option <= 0 || scale != option) && framebufferW / (scale + 1) >= 320 &&
               framebufferH / (scale + 1) >= 240)
            scale++;
        return std::max(1, scale);
    }
}
