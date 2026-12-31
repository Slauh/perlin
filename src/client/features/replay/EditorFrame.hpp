#pragma once
#include "client/features/replay/Studio.hpp"
#include "client/ui/ReplayControls.hpp"

namespace perlin::replay {
    struct Studio::EditorFrame {
        ui::Hud& hud;
        int fbW, fbH;
        std::chrono::steady_clock::time_point now;
        int scale;
        int guiW, guiH;
        ui::EditorLayout lay;
        double dur;
        double t;
        bool shift;
        ui::EditorModel model;
        ui::EditorBuilt built;
        float left = 0; // of the editor in the window, right of a rounded corner
        float mx = -1.0f, my = -1.0f;
        bool captured = false, down = false;
        bool inDock = false, inPanel = false;
    };

}
