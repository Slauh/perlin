#include "client/systems/multiplayer/bedrock/GameSession.hpp"
#include "client/systems/multiplayer/ItemDamage.hpp"
#include "client/systems/multiplayer/bedrock/inventory/Actions.hpp"
#include "world/item/ArmorTrim.hpp"

#include <algorithm>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

namespace perlin {
    using namespace proto;

    namespace {
        // The server's own list first, then the items of the game.
        std::string GivenBy(const std::map<std::string, std::string, std::less<>>& sent,
                            const std::string& item, std::string_view vanilla) {
            const auto found = sent.find(item);
            return std::string(WithoutMinecraft(found == sent.end() ? vanilla : found->second));
        }
    }

    bool bedrock::InventoryState::FeedsOutput(int address) const {
        return inventory::IsCraftAddr(address) ||
               (game.Carried().inventory.smithingOpen && address >= inventory::kChest0 &&
                address < inventory::kChest0 + inventory::kSmithingSlots);
    }

    bedrock::InventoryState::SlotRange bedrock::InventoryState::CraftInputs() const {
        if (game.Carried().inventory.smithingOpen)
            return {inventory::kChest0, inventory::kSmithingSlots};
        if (game.Carried().window.workbenchOpen)
            return {inventory::kWork0, inventory::kPlayerSlots - inventory::kWork0};
        return {inventory::kCraft0, inventory::kOutput - inventory::kCraft0};
    }

    int bedrock::InventoryState::SmithingSlotFor(const session::ItemStackInfo& item) const {
        if (!game.Carried().inventory.smithingOpen || item.Empty())
            return -1;
        for (int slot = 0; slot < inventory::kSmithingSlots; ++slot)
            if (!Refuses(inventory::kChest0 + slot, item))
                return inventory::kChest0 + slot;
        return -1;
    }

    // The piece keeps its enchantments, damage, name and every other tag.
    std::optional<ItemV4> bedrock::InventoryState::Smith(const SmithingRecipe& recipe) const {
        const auto& slots = game.Carried().inventory.chest;
        for (int slot = 0; slot < inventory::kSmithingSlots; ++slot)
            if (slots[static_cast<size_t>(slot)].Empty() ||
                !recipe.in[static_cast<size_t>(slot)].Matches(slots[static_cast<size_t>(slot)]))
                return std::nullopt;

        ItemV4 made = chestRaw[inventory::kSmithingBase];
        made.stackId.reset();
        made.hasStackId = false;
        if (!recipe.trim) {
            made.networkId = recipe.out.networkId;
            made.metadata = recipe.out.metadata;
            made.blockRuntimeId = recipe.out.blockRuntimeId;
            made.count = std::max<uint16_t>(1, recipe.out.count);
            if (!actions::NbtOf(made))
                made.extra = recipe.out.extra;
            return made;
        }
        const auto& pattern = slots[inventory::kSmithingTemplate].name;
        const auto& material = slots[inventory::kSmithingAddition].name;
        const ArmorTrim trim{GivenBy(trimMaterials, material, TrimMaterialOf(material)),
                             GivenBy(trimPatterns, pattern, TrimPatternOf(pattern))};
        made.count = 1;
        // A piece that already has this trim stays as it is.
        if (trim.Empty() || trim == slots[inventory::kSmithingBase].trim || !SetItemTrim(made, trim))
            return std::nullopt;
        return made;
    }

    void bedrock::InventoryState::RecomputeSmithing() {
        for (const auto& recipe : smithingRecipes) {
            auto made = Smith(recipe);
            if (!made)
                continue;
            craftedRecipe = recipe.netId;
            game.Carried().inventory.output = ConvertItemStack(*made);
            extraRaw[inventory::kOutput - inventory::kInventoryCount] = std::move(*made);
            return;
        }
    }
}
