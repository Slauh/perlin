#include "world/actor/combat/MobLoot.hpp"

#include "network/session/Session.hpp"
#include "world/actor/access/Level.hpp"
#include "world/actor/access/Random.hpp"
#include "world/actor/component/Components.hpp"
#include "world/actor/mob/MobDef.hpp"
#include "world/actor/mob/WoolColors.hpp"
#include "world/actor/spawn/Spawner.hpp"
#include "world/inventory/Inventory.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/loot/BedrockLoot.hpp"
#include "world/loot/Loot.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace perlin::server::actor {
    namespace {
        constexpr int16_t kLooting = 14;
        constexpr int kPickupDelay = 10;

        std::vector<std::string_view> parts(std::string_view text, char separator) {
            std::vector<std::string_view> out;
            while (!text.empty()) {
                const size_t end = text.find(separator);
                out.push_back(text.substr(0, end));
                text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            }
            return out;
        }

        // The drops written in the mob's definition as "item:lowest:highest:chance", separated by ';'.
        std::vector<LootDrop> definedDrops(const MobDef& def, Random& random) {
            static const std::unordered_map<std::string_view, std::string_view> oldNames{
                {"muttonRaw", "mutton"},
                {"dye", "ink_sac"},
                {"skull", "wither_skeleton_skull"},
                {"fish", "cod"},
                {"appleEnchanted", "enchanted_golden_apple"}};
            std::vector<LootDrop> drops;
            for (const auto entry : parts(def.drops, ';')) {
                const auto fields = parts(entry, ':');
                const auto field = [&](size_t i) {
                    return i < fields.size() ? std::string(fields[i]) : std::string();
                };
                const double chance = field(3).empty() ? 1.0 : std::atof(field(3).c_str());
                if (random.between(0, 1) >= chance) {
                    continue;
                }
                const auto old = oldNames.find(fields[0]);
                const auto name = old == oldNames.end() ? fields[0] : old->second;
                const int lowest = std::atoi(field(1).c_str()),
                          highest = std::max(lowest, std::atoi(field(2).c_str()));
                if (const int count = lowest + random.below(highest - lowest + 1); count > 0) {
                    drops.push_back({"minecraft:" + std::string(name), count});
                }
            }
            return drops;
        }

        void drop(const Level& level, Random& random, const ItemStack& stack, const Position& at) {
            const double vx = (random.below(100) - 50) / 500.0;
            const double vz = (random.below(100) - 50) / 500.0;
            level.dropItem(stack, at.x, at.y + 0.5, at.z, vx, 0.2, vz, kPickupDelay);
        }
    }

    void dropLoot(entt::registry& world, entt::entity mob, Session* killer) {
        const auto& level = world.ctx().get<Level>();
        auto& random = world.ctx().get<Random>();
        const MobDef& def = *world.get<Definition>(mob).def;
        const Position at = world.get<Position>(mob);
        const bool baby = world.all_of<Baby>(mob);
        if ((baby && !(def.flags & mobflag::BabyLoot)) || !level.rule("domobloot")) {
            return;
        }
        const bool beta = level.server.config.Beta();
        if (killer && !beta) {
            const bool hostile = (def.flags & mobflag::Hostile) != 0;
            Spawner(world).experience(at.x, at.y + 0.5, at.z,
                                      LootTables::MobXp(def.id, baby, hostile, random.engine));
        }
        const auto* size = world.try_get<SizeClass>(mob);
        const auto* variant = world.try_get<Variant>(mob);
        const auto* color = world.try_get<Color>(mob);
        const bool sheared = world.all_of<Sheared>(mob), burning = world.all_of<Burning>(mob);
        const std::string id = def.id, java = LootTables::JavaEntityName(id);

        // Tables from plugins come first, also under the names of old mobs.
        if (!def.wireId && id.starts_with("minecraft:") && !bedrockloot::LegacyOverride("entities/" + java) &&
            !bedrockloot::LegacyOverride("entities/" + id.substr(10))) {
            if (beta) {
                const auto give = [&](const std::string& name, int count) {
                    const auto* item = BlockCatalog::Instance().ItemByName(name);
                    if (!item)
                        return;
                    ItemStack stack;
                    stack.networkId = item->networkId;
                    stack.count = 1;
                    for (int i = 0; i < count; ++i)
                        drop(level, random, stack, at);
                };
                if (id == "minecraft:zombie" || id == "minecraft:chicken")
                    give("minecraft:feather", random.below(3));
                else if (id == "minecraft:cow")
                    give("minecraft:leather", random.below(3));
                else if (id == "minecraft:pig")
                    give(burning ? "minecraft:cooked_porkchop" : "minecraft:porkchop", random.below(3));
                else if (id == "minecraft:sheep") {
                    if (!sheared)
                        give(woolOf(color ? color->value : 0), 1);
                } else if (id == "minecraft:spider")
                    give("minecraft:string", random.below(3));
                else if (id == "minecraft:creeper")
                    give("minecraft:gunpowder", random.below(3));
                else if (id == "minecraft:skeleton") {
                    give("minecraft:arrow", random.below(3));
                    give("minecraft:bone", random.below(3));
                } else if (id == "minecraft:squid")
                    give("minecraft:ink_sac", 1 + random.below(3));
                else if (id != "minecraft:wolf")
                    for (const auto& item : definedDrops(def, random))
                        give(item.item, item.count);
                return;
            }
            bedrockloot::Context context;
            context.entity = id;
            context.killedByPlayer = killer != nullptr;
            context.killer = killer ? "minecraft:player" : "";
            context.burning = burning;
            context.baby = baby;
            context.color = color ? color->value : -1;
            context.variant = variant ? variant->value : -1;
            context.difficulty = level.difficulty();
            if (killer) {
                context.looting = killer->LastAttackItem().Enchant(kLooting);
            }
            const auto table =
                bedrockloot::EntityTable(id, sheared, size ? size->index : -1, context.variant);
            if (const auto stacks = bedrockloot::Roll(table, context, random.engine)) {
                for (const auto& stack : *stacks) {
                    drop(level, random, stack, at);
                }
                return;
            }
        }

        std::vector<LootDrop> drops;
        const auto& catalog = BlockCatalog::Instance();
        if (const auto& tables = LootTables::Instance(); tables.Has("entities/" + java)) {
            LootContext context;
            context.rng = &random.engine;
            context.killedByPlayer = killer != nullptr;
            context.onFire = burning;
            context.baby = baby;
            context.cubeSize = size && variant && variant->value > 0 ? variant->value : 1;
            context.attackerType = killer ? "minecraft:player" : "";
            if (killer) {
                const ItemStack& held = killer->LastAttackItem();
                if (const auto* item = held.Empty() ? nullptr : catalog.ItemById(held.networkId)) {
                    context.tool = item->name;
                }
                context.looting = held.Enchant(kLooting);
            }
            drops = tables.Roll("entities/" + java, context);
        } else {
            drops = definedDrops(def, random);
        }
        if (world.all_of<Woolly>(mob)) {
            std::erase_if(drops, [](const LootDrop& drop) {
                return drop.item.ends_with("wool");
            });
            if (!sheared) {
                drops.push_back({woolOf(color ? color->value : 0), 1});
            }
        }
        for (const auto& found : drops) {
            const auto* item = catalog.ItemByName(found.item);
            if (!item) {
                continue;
            }
            const int most = std::max(1, MaxStack(item->networkId));
            for (int left = found.count; left > 0;) {
                ItemStack stack;
                stack.networkId = item->networkId;
                stack.count = static_cast<uint16_t>(std::min(left, most));
                left -= stack.count;
                drop(level, random, stack, at);
            }
        }
    }
}
