#pragma once
#include "client/screen/ScreenManager.hpp"

#include <functional>
#include <string>
#include <vector>

namespace perlin {
    class Input;
    class InputManager;
    struct Options;
    class TexturePack;
    class ServerPacks;
    namespace ui {
        class ChatLog;
        class UiAssets;
        class McFont;
        struct HudState;
    }
}

namespace perlin::screen {
    struct Host {
        Manager& screens;
        Input& input;
        InputManager& inputManager;
        const Options& options;
        std::function<void(bool)> captureCursor;
        std::function<std::vector<std::string>()> serverPackDirectories;
        const ui::ChatLog& chat;
        const ui::HudState& hudState;
        std::function<bool(int slot, bool right, bool shift)> dispatchSlotClick;
        bool& advancedTooltips;
        std::function<void(const std::string&)> openUrl{};
        ui::UiAssets* bookAssets = nullptr;
        ui::McFont* bookFont = nullptr;
        TexturePack* bookPack = nullptr;
        ServerPacks* bookServerPacks = nullptr;
        // Before a form of the server opens. True answers it as closed.
        std::function<bool(uint64_t token, uint32_t id, uint32_t kind, const std::string& title)> formShown{};
    };
}
