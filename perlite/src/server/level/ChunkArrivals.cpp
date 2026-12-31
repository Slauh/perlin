#include "server/level/ChunkArrivals.hpp"

#include "util/Log.hpp"
#include "plugin/ContentRegistry.hpp"
#include "plugin/PluginEvents.hpp"
#include "server/Config.hpp"
#include "server/blocks/Connections.hpp"
#include "server/blocks/LevelBlocks.hpp"
#include "server/blocks/Redstone.hpp"
#include "server/level/ActorWorlds.hpp"
#include "server/level/Dimensions.hpp"
#include "server/level/WorldSaver.hpp"
#include "server/level/WorldSpawn.hpp"
#include "world/container/Containers.hpp"
#include "world/actor/spawn/NaturalSpawner.hpp"
#include "world/level/storage/WorldStorage.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/block/Blocks.hpp"
#include "world/level/end/DragonFight.hpp"
#include "world/loot/BedrockLoot.hpp"
#include "world/loot/Loot.hpp"

#include <algorithm>
#include <numeric>

namespace perlin::server {
    void ChunkArrivals::Tick() {
        for (int d = 0; d < kDimensionCount; d++)
            if (ChunkManager* world = parts.dimensions.Loaded(d))
                for (const ChunkPos& pos : world->TakeReady())
                    Arrive(d, pos);
    }

    void ChunkArrivals::Arrive(int dimension, ChunkPos pos) {
        const auto entry = parts.dimensions.World(dimension).Peek(pos);
        if (!entry)
            return;
        const bool generated = std::exchange(entry->column.generatedNow, false);
        if (WorldStorage* storage = parts.saver.Storage())
            parts.containers.Load(*storage, dimension, pos,
                                  parts.config.Beta() ? &entry->column.generated : nullptr);
        if (generated) {
            parts.content.OnNewChunk(dimension, pos, entry->column);
            parts.events.ChunkGenerated(dimension, pos);
        }
        FinishGenerated(dimension, pos);
        parts.connections.JoinChunk(dimension, pos);
        for (const BlockPos& machine : parts.redstone.WakeChunk(dimension, pos, entry->column))
            parts.containers.At(machine);
        // Animals come with new land only.
        if (generated)
            parts.actors.In(dimension).OnChunkReady(pos.x, pos.z);
        if (dimension == kEnd)
            parts.fight.OnChunkReady(pos.x, pos.z);
    }

    // What a structure leaves in a chunk: chests to fill and mobs.
    void ChunkArrivals::FinishGenerated(int dimension, ChunkPos pos) {
        const auto entry = parts.dimensions.World(dimension).Peek(pos);
        auto extras = std::exchange(entry->column.generated, {});
        auto ticks = std::exchange(entry->column.fluidTicks, {});
        for (const auto& tick : ticks) {
            if (entry->column.Get(tick.x, tick.y, tick.z) == tick.block)
                parts.blocks.Schedule(BlockTick::Flow,
                                      {dimension, pos.x * 16 + tick.x, tick.y, pos.z * 16 + tick.z}, 1);
        }
        if (dimension == kOverworld && pos == parts.spawn.Chunk()) {
            if (std::exchange(parts.spawn.unsettled, false) && parts.spawn.Settle())
                parts.saver.SaveLevel();
            if (std::exchange(bonusChest, false))
                PlaceBonusChest(pos, extras);
        }
        for (const GeneratedExtra& e : extras) {
            const BlockPos at{dimension, e.x, e.y, e.z};
            if (e.kind == GeneratedExtra::BedColor) {
                const auto block = parts.blocks.Read(at);
                if (block && BlockRegistry::Instance().Name(*block) == "minecraft:bed")
                    parts.containers.SetBedColor(at, e.color);
                continue;
            }
            if (e.kind == GeneratedExtra::FallingBlock) {
                parts.blocks.Schedule(BlockTick::Fall, at, 3);
                continue;
            }
            if (e.kind == GeneratedExtra::Spring) {
                const auto block = parts.blocks.Read(at);
                if (block && BlockLiquid(*block))
                    parts.blocks.Schedule(BlockTick::Flow, at,
                                          BlockRegistry::Instance().Name(*block).ends_with("lava") ? 30 : 5);
                continue;
            }
            if (e.kind == GeneratedExtra::ChestSlot) {
                auto* chest = parts.containers.At(at);
                if (!chest || chest->kind != container::Chest || e.slot >= chest->slots.size())
                    continue;
                if (const auto* item = BlockCatalog::Instance().ItemByName(e.text)) {
                    auto& slot = chest->slots[e.slot];
                    if (slot.Empty()) {
                        slot.networkId = item->networkId;
                        slot.count = e.count;
                    }
                }
                continue;
            }
            if (e.kind == GeneratedExtra::DungeonSpawner || e.kind == GeneratedExtra::RestoredSpawner) {
                if (parts.blocks.Read(at) != BlockCatalog::Instance().DefaultBlock("mob_spawner"))
                    continue;
                auto& registry = parts.actors.In(dimension).World();
                registry.ctx().get<actor::SpawnClock>().dungeons.try_emplace(at, e.text);
                if (auto* storage = parts.saver.Storage();
                    storage && e.kind == GeneratedExtra::DungeonSpawner) {
                    auto saved = storage->LoadBlockEntities(dimension, pos);
                    auto tag = nbt::Value::Make(nbt::Compound);
                    tag.SetString("id", "MobSpawner");
                    tag.SetString("EntityIdentifier", e.text);
                    tag.SetInt("x", e.x);
                    tag.SetInt("y", e.y);
                    tag.SetInt("z", e.z);
                    saved.push_back(std::move(tag));
                    storage->SaveBlockEntities(dimension, pos, saved);
                }
                continue;
            }
            if (e.kind == GeneratedExtra::Loot) {
                FillChest(dimension, e);
                continue;
            }
            const bool villager = e.text == "minecraft:villager" || e.text == "minecraft:zombie_villager";
            parts.actors.In(dimension).Spawn().mob(villager ? e.text + "_v2" : e.text, e.x + 0.5, e.y,
                                                   e.z + 0.5, true);
        }
    }

    void ChunkArrivals::FillChest(int dimension, const GeneratedExtra& chest) {
        const BlockPos at{dimension, chest.x, chest.y, chest.z};
        BlockContainer* c = parts.containers.At(at);
        if (!c || (c->kind != container::Chest && c->kind != container::Barrel) ||
            !std::ranges::all_of(c->slots, &ItemStack::Empty))
            return;
        std::vector<size_t> free(c->slots.size());
        std::iota(free.begin(), free.end(), size_t{0});
        std::optional<std::mt19937> seeded;
        if (chest.lootSeed >= 0)
            seeded.emplace(static_cast<uint32_t>(chest.lootSeed));
        auto& random = seeded ? *seeded : rng;
        std::shuffle(free.begin(), free.end(), random);
        const auto put = [&](const ItemStack& stack) {
            if (free.empty())
                return;
            c->slots[free.back()] = stack;
            free.pop_back();
        };
        bedrockloot::Context context;
        context.difficulty = parts.config.difficulty;
        if (const auto stacks = bedrockloot::Roll(chest.text, context, random)) {
            std::ranges::for_each(*stacks, put);
            return;
        }
        if (!LootTables::Instance().Has(chest.text)) {
            if (chest.text == "chests/end_city_treasure") {
                struct Drop {
                    const char* name;
                    int weight, low = 1, high = 1;
                };
                static constexpr Drop pool[] = {{"diamond", 5, 2, 7},
                                                {"iron_ingot", 10, 4, 8},
                                                {"gold_ingot", 15, 2, 7},
                                                {"emerald", 2, 2, 6},
                                                {"beetroot_seeds", 5, 1, 10},
                                                {"saddle", 3},
                                                {"iron_horse_armor", 1},
                                                {"copper_horse_armor", 1},
                                                {"golden_horse_armor", 1},
                                                {"diamond_horse_armor", 1},
                                                {"diamond_sword", 3},
                                                {"diamond_spear", 3},
                                                {"diamond_boots", 3},
                                                {"diamond_chestplate", 3},
                                                {"diamond_leggings", 3},
                                                {"diamond_helmet", 3},
                                                {"diamond_pickaxe", 3},
                                                {"diamond_shovel", 3},
                                                {"iron_sword", 3},
                                                {"iron_boots", 3},
                                                {"iron_chestplate", 3},
                                                {"iron_leggings", 3},
                                                {"iron_helmet", 3},
                                                {"iron_pickaxe", 3},
                                                {"iron_shovel", 3}};
                auto give = [&](const Drop& d) {
                    if (auto* item =
                            BlockCatalog::Instance().ItemByName(std::string("minecraft:") + d.name)) {
                        ItemStack stack;
                        stack.networkId = item->networkId;
                        stack.count = static_cast<uint16_t>(
                            d.low + (d.low == d.high ? 0 : random() % (d.high - d.low + 1)));
                        put(stack);
                    }
                };
                int total = 0;
                for (const auto& d : pool)
                    total += d.weight;
                for (int rolls = 2 + random() % 5; rolls > 0; --rolls) {
                    int draw = random() % total;
                    for (const auto& d : pool)
                        if ((draw -= d.weight) < 0) {
                            give(d);
                            break;
                        }
                }
                if (random() % 15 == 14)
                    give({"spire_armor_trim_smithing_template", 1});
                return;
            }
            LogWarn("perlite", "No supported loot table for generated container: {}", chest.text);
            return;
        }
        LootContext legacy;
        legacy.rng = &random;
        for (const LootDrop& drop : LootTables::Instance().Roll(chest.text, legacy)) {
            const CatalogItem* item = BlockCatalog::Instance().ItemByName(drop.item);
            const int limit = item ? std::max(1, MaxStack(item->networkId)) : 0;
            for (int left = item ? drop.count : 0; left > 0; left -= limit) {
                ItemStack stack;
                stack.networkId = item->networkId;
                stack.count = static_cast<uint16_t>(std::min(left, limit));
                put(stack);
            }
        }
    }

    // A chest of starting items on the ground somewhere in the spawn chunk, with a torch on each
    // open side.
    void ChunkArrivals::PlaceBonusChest(ChunkPos pos, std::vector<GeneratedExtra>& extras) {
        const auto& catalog = BlockCatalog::Instance();
        const auto& registry = BlockRegistry::Instance();
        const DimensionRange range = RangeOf(kOverworld);
        const auto groundOf = [&](int x, int z) -> std::optional<BlockPos> {
            for (BlockPos at{kOverworld, x, range.MaxY(), z}; at.y >= range.minY; at.y--) {
                const uint16_t block = parts.blocks.Read(at).value_or(BlockRegistry::kAir);
                if (block == BlockRegistry::kAir || registry.Name(block).contains("leaves"))
                    continue;
                if (BlockLiquid(block))
                    return std::nullopt;
                if (BlockSolid(block))
                    return at;
            }
            return std::nullopt;
        };
        std::vector<int> columns(256);
        std::iota(columns.begin(), columns.end(), 0);
        std::shuffle(columns.begin(), columns.end(), rng);
        for (const int c : columns) {
            const auto ground = groundOf(pos.x * 16 + (c & 15), pos.z * 16 + (c >> 4));
            if (!ground || parts.blocks.Read(ground->Up()) != BlockRegistry::kAir)
                continue;
            const BlockPos at = ground->Up();
            parts.blocks.Write(at, catalog.DefaultBlock("minecraft:chest"));
            for (int face = 2; face < 6; face++) {
                const BlockPos side = at.Beside(face);
                if (parts.blocks.Read(side) == BlockRegistry::kAir &&
                    BlockSolid(parts.blocks.Read(side.Down()).value_or(BlockRegistry::kAir)))
                    parts.blocks.Write(side, catalog.DefaultBlock("minecraft:torch"));
            }
            extras.push_back({GeneratedExtra::Loot, at.x, at.y, at.z, "chests/spawn_bonus_chest"});
            Log("perlite", "Bonus chest at {}, {}, {}", at.x, at.y, at.z);
            return;
        }
    }
}
