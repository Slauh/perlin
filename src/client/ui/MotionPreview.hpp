#pragma once
#include "client/systems/config/UiMotion.hpp"

namespace perlin::ui {
    class SceneBuilder;
    void DrawMotionPreview(SceneBuilder& builder, const motion::Chat& chat, int x, int y, int width,
                           int section, int milliseconds);
}
