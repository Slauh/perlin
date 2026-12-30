#include "client/features/mods/ModHudState.hpp"

namespace perlin {
    void ModHost::SetupModHud() {
        hudArea = std::make_shared<ModHudState>();
        hudArea->SetupChat(*this);
        hudArea->SetupView(*this);
        hudArea->SetupLayers(*this);
    }

    void ModHost::PumpModHud(GameSession* live) {
        if (!hudArea)
            return;
        hudArea->PumpChat(*this, live);
        hudArea->PumpView(*this, live);
        hudArea->PumpLayers(*this);
    }

    void ModHost::DropModHud(const std::string& plugin) {
        hudArea->DropChat(plugin);
        hudArea->DropView(plugin);
        hudArea->DropLayers(plugin);
    }
}
