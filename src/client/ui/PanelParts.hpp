#pragma once
#include "client/ui/SceneKit.hpp"

#include <string>

// The controls of the settings, for every screen that should look like them.
namespace perlin::ui::panel_parts {
    // The knob of switches and sliders.
    inline void Cap(SceneBuilder& b, float x, float y, float size, bool hover, bool pressed,
                    const std::string& z = "auto") {
        if (hover)
            kit::Rect(b, x - 1, y - 1, size + 2, size + 2, "#ffffff", z);
        kit::Rect(b, x, y, size, size, "#08090b", z);
        kit::Rect(b, x + 1, y + 1, size - 2, size - 2, "#646871", z);
        kit::Rect(b, x + 1, y + 1, size - 2, size - (pressed ? 2 : 4), "#e9ebef", z);
        kit::Rect(b, x + 2, y + 2, size - 4, size - (pressed ? 4 : 6),
                  pressed ? "#9ca1aa"
                  : hover ? "#ffffff"
                          : "#c7cbd2",
                  z);
    }

    inline constexpr float kSwitchWidth = 34, kSwitchHeight = 16;
    inline void Switch(SceneBuilder& b, float x, float y, bool on, bool hover, bool down,
                       const std::string& z = "auto") {
        kit::Rect(b, x, y + 1, 34, 14, "#08090b", z);
        kit::Rect(b, x + 1, y + 2, 32, 12, on ? "#edf1f7" : "#494c54", z);
        kit::Rect(b, x + 2, y + 3, 30, 10, on ? "#c3c9d2" : "#24272d", z);
        if (on)
            kit::Rect(b, x + 8, y + 5, 2, 6, "#14161b", z);
        else {
            kit::Rect(b, x + 22, y + 5, 6, 6, "#aeb3bf", z);
            kit::Rect(b, x + 23, y + 6, 4, 4, "#24272d", z);
        }
        Cap(b, x + (on ? 18.0f : 0.0f), y, 16, hover, hover && down, z);
    }

    // The bar of a slider, six high. The knob stands on it at `filled`.
    inline void Track(SceneBuilder& b, float x, float y, float w, float filled, bool locked = false,
                      const std::string& z = "auto") {
        kit::Rect(b, x, y, w, 6, "#08090b", z);
        kit::Rect(b, x + 1, y + 1, w - 2, 4, "#51555e", z);
        kit::Rect(b, x + 2, y + 2, w - 4, 2, "#343841", z);
        kit::Rect(b, x + 1, y + 1, filled + 5, 4, locked ? "#747881" : "#ebeef2", z);
        kit::Rect(b, x + 2, y + 2, filled + 4, 2, locked ? "#585b62" : "#aeb5bf", z);
    }
}
