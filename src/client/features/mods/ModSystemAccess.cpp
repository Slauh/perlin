#include "client/features/mods/ModSystemState.hpp"

namespace perlin {
    void ModHost::SetupModSystem() {
        systemArea = std::make_shared<ModSystemState>();
        mods::SetupSystemInput(*this);
        mods::SetupSystemDevices(*this);
        mods::SetupSystemPacks(*this);
        mods::SetupSystemPackets(*this);
        mods::SetupSystemOptions(*this);
        mods::SetupSystemSounds(*this);
    }

    void ModHost::PumpModSystem(GameSession*) {
        mods::PumpSystemInput(*this);
        mods::PumpSystemDevices(*this);
        mods::PumpSystemOptions(*this);
        mods::PumpSystemSounds(*this);
    }

    void ModHost::DropModSystem(const std::string& plugin) {
        mods::DropSystemInput(*this, plugin);
        mods::DropSystemDevices(*this, plugin);
        mods::DropSystemSounds(*this, plugin);
        std::lock_guard lock(systemArea->mutex);
        systemArea->overrides.Drop(deps.options, plugin);
    }
}
