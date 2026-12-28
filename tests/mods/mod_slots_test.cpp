#include "client/features/mods/ModSlots.hpp"
#include <gtest/gtest.h>

namespace perlin::mods {
    TEST(ModSlots, RejectsClosedAndOutOfRangeContainers) {
        session::InventoryView view;
        EXPECT_FALSE(ValidSlot(view, -1));
        EXPECT_FALSE(ValidSlot(view, inventory::kHorse0));
        EXPECT_FALSE(ValidSlot(view, inventory::kChest0));
        view.chestOpen = true;
        view.chestSlots = 27;
        EXPECT_TRUE(ValidSlot(view, inventory::kChest0 + 26));
        EXPECT_FALSE(ValidSlot(view, inventory::kChest0 + 27));
        view.chestSlots = 1024;
        view.chest.resize(3);
        EXPECT_FALSE(ValidSlot(view, inventory::kChest0 + 3));
        view.horseOpen = true;
        view.horseChestSlots = 0;
        EXPECT_TRUE(ValidSlot(view, inventory::kHorse0 + 1));
        EXPECT_FALSE(ValidSlot(view, inventory::kHorse0 + 2));
        view.horseChestSlots = 999;
        EXPECT_EQ(HorseSize(view), inventory::kHorseCount);
    }
}
