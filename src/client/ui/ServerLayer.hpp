#pragma once
#include "client/systems/hud/HudStyle.hpp"
#include "client/ui/Scene.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace perlin::ui {
    struct ServerLayerData {
        struct Bar {
            std::string title;
            float progress = 1.0f;
            int color = 0;
            int overlay = 0;
            bool local = false; // of a plugin
        };
        std::vector<Bar> bars;
        bool scoreboard = false;
        std::string scoreboardTitle;
        std::vector<std::pair<std::string, int>> rows;
        std::string toastTitle, toastMessage;
        bool toast = false;
        HudStyle style = HudStyle::Bedrock;
        uint64_t changes = 0; // of plugins to the look of the layer
        bool Empty() const {
            return bars.empty() && !scoreboard && !toast;
        }
    };

    SceneDoc BuildServerLayer(const ServerLayerData& data, int guiW, int guiH);
    std::string ServerLayerSignature(const ServerLayerData& data, int guiW, int guiH);
}
