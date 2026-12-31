#include "util/Env.hpp"
#include "world/item/ArmorTrim.hpp"
#include "world/item/FireworkCraft.hpp"
#include "world/item/Items.hpp"
#include "client/systems/multiplayer/bedrock/GameSession.hpp"
#include "client/systems/multiplayer/ItemNbtInfo.hpp"
#include "world/movement/StatusEffect.hpp"
#include "client/systems/resources/ServerBlocks.hpp"

#include <algorithm>
#include <iterator>
#include <array>
#include <iostream>
#include <string_view>
#include "util/Log.hpp"
#include "client/systems/multiplayer/bedrock/inventory/Actions.hpp"

namespace perlin {
    using namespace proto;
    using namespace bedrock::actions;
    using inventory::SameRaw;
    using inventory::SameStack;
    namespace {
        bool TagMatches(std::string_view tag, std::string_view full) {
            const std::string_view t = tag.starts_with("minecraft:") ? tag.substr(10) : tag;
            const std::string_view n = full.starts_with("minecraft:") ? full.substr(10) : full;
            if (t == "trim_templates")
                return !TrimPatternOf(full).empty();
            if (t == "trim_materials")
                return !TrimMaterialOf(full).empty();
            if (t == "trimmable_armors")
                return items::find(full).armorPoints > 0;
            if (t == "dyes")
                return n.ends_with("_dye");
            if (t == "mob_heads")
                return n == "skeleton_skull" || n == "wither_skeleton_skull" || n == "zombie_head" ||
                       n == "creeper_head" || n == "player_head" || n == "dragon_head" ||
                       n == "piglin_head" || n == "skull";
            if (t == "planks")
                return n.ends_with("_planks");
            if (t == "logs" || t == "logs_that_burn" || t.contains("_logs"))
                return n.contains("_log") || n.ends_with("_stem") || n.ends_with("_wood") ||
                       n.ends_with("_hyphae");
            if (t == "coals")
                return n == "coal" || n == "charcoal";
            if (t == "stone_crafting_materials" || t == "stone_tool_materials")
                return n == "cobblestone" || n == "blackstone" || n == "cobbled_deepslate";
            if (t == "soul_fire_base_blocks")
                return n == "soul_sand" || n == "soul_soil";
            if (t == "wool")
                return n.ends_with("_wool");
            if (t == "wooden_slabs")
                return n.ends_with("_slab") && !n.contains("planks") && !n.contains("stone") &&
                       !n.contains("brick");
            const std::string_view base = t.ends_with('s') ? t.substr(0, t.size() - 1) : t;
            return !base.empty() && n.contains(base);
        }

    }

    bool bedrock::InventoryState::RecipeIngredientInfo::Matches(const session::ItemStackInfo& item) const {
        if (empty)
            return item.Empty();
        if (item.Empty())
            return false;
        if (name.empty() && !tag.empty())
            return TagMatches(tag, item.name) || ServerBlocks::Instance().ItemHasTag(item.name, tag);
        if (name != item.name)
            return false;
        return meta == 0x7fff || meta < 0 || meta == item.aux;
    }

    void bedrock::InventoryState::RecomputeOutput() {
        craftedRecipe.reset();
        game.Carried().inventory.output = session::ItemStackInfo{};
        extraRaw[inventory::kOutput - inventory::kInventoryCount] = ItemV4{};
        if (game.Carried().inventory.smithingOpen) {
            RecomputeSmithing();
            return;
        }
        const int side = game.Carried().window.workbenchOpen ? 3 : 2;
        const int cells = side * side;
        const auto cell = [&](int i) -> const session::ItemStackInfo& {
            return game.Carried().window.workbenchOpen ? game.Carried().inventory.work[i]
                                                       : game.Carried().inventory.craft[i];
        };
        int filled = 0;
        int left = side, top = side, right = -1, bottom = -1;
        for (int i = 0; i < cells; ++i) {
            if (cell(i).Empty())
                continue;
            ++filled;
            left = std::min(left, i % side);
            right = std::max(right, i % side);
            top = std::min(top, i / side);
            bottom = std::max(bottom, i / side);
        }
        if (filled == 0)
            return;

        const auto matchesShape = [&](const RecipeInfo& recipe, bool mirrored) {
            for (int y = 0; y < recipe.h; ++y) {
                for (int x = 0; x < recipe.w; ++x) {
                    const int column = mirrored ? recipe.w - 1 - x : x;
                    const size_t index = static_cast<size_t>(y * recipe.w + column);
                    if (index >= recipe.in.size())
                        return false;
                    if (!recipe.in[index].Matches(cell((top + y) * side + (left + x))))
                        return false;
                }
            }
            return true;
        };

        // Reassign overlapping tag matches without enumerating permutations of identical dyes.
        const auto matchesShapeless = [&](const RecipeInfo& recipe) {
            std::array<const RecipeIngredientInfo*, 9> needs{};
            int count = 0;
            for (const auto& ingredient : recipe.in) {
                if (ingredient.empty)
                    continue;
                if (count >= filled)
                    return false;
                needs[count++] = &ingredient;
            }
            if (count != filled)
                return false;
            std::array<int, 9> owner;
            owner.fill(-1);
            const auto assign = [&](auto&& self, int index, unsigned& seen) -> bool {
                for (int i = 0; i < cells; ++i) {
                    if ((seen & (1u << i)) || !needs[index]->Matches(cell(i)))
                        continue;
                    seen |= 1u << i;
                    if (owner[i] < 0 || self(self, owner[i], seen)) {
                        owner[i] = index;
                        return true;
                    }
                }
                return false;
            };
            for (int i = 0; i < count; ++i) {
                unsigned seen = 0;
                if (!assign(assign, i, seen))
                    return false;
            }
            return true;
        };

        for (const RecipeInfo& r : recipes) {
            if (r.shaped) {
                if (r.w > side || r.h > side || right - left + 1 != r.w || bottom - top + 1 != r.h)
                    continue;
                if (!matchesShape(r, false) && !matchesShape(r, true))
                    continue;
            } else if (!matchesShapeless(r)) {
                continue;
            }
            auto output = r.out;
            const bool star =
                r.outInfo.name == "minecraft:firework_star" && r.id.starts_with("minecraft:firework_star_");
            const bool rocket = r.outInfo.name == "minecraft:firework_rocket" &&
                                r.id.starts_with("minecraft:firework_rocket_") && r.id.contains("_stars_");
            if (star || rocket) {
                fireworkcraft::StarIngredients inputs;
                std::vector<uint8_t> bytes;
                if (const auto* original = NbtOf(output))
                    bytes = *original;
                bool valid = true;
                for (int i = 0; i < cells && valid; ++i) {
                    if (cell(i).Empty())
                        continue;
                    const auto* data = NbtOf(Raw(CraftInputs().first + i));
                    const auto extra = data ? std::span<const uint8_t>(*data) : std::span<const uint8_t>{};
                    if (star)
                        valid = inputs.Add(cell(i).name, 1, extra);
                    else if (cell(i).name == "minecraft:firework_star")
                        fireworkcraft::AddStar(bytes, extra);
                }
                if (star) {
                    uint16_t meta = 0;
                    if (!valid || !inputs.Finish(meta, bytes))
                        continue;
                    output.metadata = meta;
                }
                if (!bytes.empty()) {
                    auto& extra = output.extra.emplace<ItemExtraDataWithoutBlockingTick>();
                    extra.hasNbt = decltype(extra.hasNbt)::True;
                    auto& tag = extra.nbt.emplace();
                    tag.version = 1;
                    tag.nbt.bytes = std::move(bytes);
                }
            }
            craftedRecipe = r.netId;
            game.Carried().inventory.output = star || rocket ? ConvertItemStack(output) : r.outInfo;
            extraRaw[inventory::kOutput - inventory::kInventoryCount] = std::move(output);
            return;
        }
    }

    bool bedrock::InventoryState::RecipeBookUsesUnlocks() const {
        const session::WorldSettings& settings = game.World().Settings();
        const int rawMode = game.Player().gameType;
        const auto mode = static_cast<GameMode>(
            rawMode == static_cast<int>(GameMode::Fallback) ? settings.worldGameMode : rawMode);
        const auto rule = settings.rules.find("recipesunlock");
        return mode != GameMode::Creative && mode != GameMode::Spectator &&
               (rule == settings.rules.end() || rule->second != 0);
    }

    bool bedrock::InventoryState::RecipeOutputUnlocked(const RecipeInfo& recipe) const {
        return std::ranges::any_of(recipes, [&](const RecipeInfo& candidate) {
            return candidate.outInfo.name == recipe.outInfo.name &&
                   candidate.outInfo.aux == recipe.outInfo.aux &&
                   candidate.outInfo.blockRuntimeId == recipe.outInfo.blockRuntimeId &&
                   candidate.outInfo.count == recipe.outInfo.count &&
                   recipeUnlocks.Allows(candidate.id, candidate.alwaysUnlocked);
        });
    }

    void bedrock::InventoryState::FillRecipe(int index) {
        const bool filterLocked = RecipeBookUsesUnlocks();
        bool big;
        RecipeInfo recipe;
        if (index < 0 || index >= static_cast<int>(recipes.size()))
            return;
        recipe = recipes[static_cast<size_t>(index)];
        if (filterLocked && !RecipeOutputUnlocked(recipe))
            return;
        big = game.Carried().window.workbenchOpen;
        const int side = big ? 3 : 2;
        for (int c = 0; c < side * side; c++) {
            const int addr = big ? inventory::kWork0 + c : inventory::kCraft0 + c;
            Enqueue([this, addr](ItemStackRequest& r) {
                InventoryMover mover{*this, r};
                if (Info(addr).Empty())
                    return false;
                const bool ok = mover.QuickMove(addr, {{0, 8}, {9, 35}});
                RecomputeOutput();
                return ok;
            });
        }
        const int width = recipe.shaped ? recipe.w : side;
        for (size_t k = 0; k < recipe.in.size(); k++) {
            const auto& src = recipe.in[k];
            if (src.empty)
                continue;
            const int cx = static_cast<int>(k) % width;
            const int cy = static_cast<int>(k) / width;
            const int addr = big ? inventory::kWork0 + cy * side + cx : inventory::kCraft0 + cy * side + cx;
            Enqueue([this, src, addr](ItemStackRequest& r) {
                InventoryMover mover{*this, r};
                for (int i = 0; i < inventory::kInventoryCount; i++) {
                    const session::ItemStackInfo& it = Info(i);
                    if (it.Empty() || !src.Matches(it))
                        continue;
                    mover.Move(i, addr, 1);
                    RecomputeOutput();
                    return true;
                }
                return false;
            });
        }
    }
}
