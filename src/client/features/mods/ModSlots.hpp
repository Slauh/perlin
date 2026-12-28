#pragma once
#include "client/systems/multiplayer/session/Views.hpp"
#include <algorithm>
namespace perlin::mods {
    inline int ChestSize(const session::InventoryView& view) {
        if (!view.chestOpen)
            return 0;
        return std::clamp(view.chestSlots, 0,
                          std::min(inventory::kMaxContainerSlots, static_cast<int>(view.chest.size())));
    }
    inline int HorseSize(const session::InventoryView& view) {
        return view.horseOpen ? inventory::kHorseEquipmentCount +
                                    std::clamp(view.horseChestSlots, 0,
                                               inventory::kHorseCount - inventory::kHorseEquipmentCount)
                              : 0;
    }
    inline bool ValidSlot(const session::InventoryView& view, int slot) {
        if (slot < 0)
            return false;
        if (slot < inventory::kPlayerSlots)
            return true;
        if (slot < inventory::kChest0)
            return slot - inventory::kHorse0 < HorseSize(view);
        return slot - inventory::kChest0 < ChestSize(view);
    }
}
