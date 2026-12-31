#include "world/actor/BlockShape.hpp"

#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <atomic>
#include <initializer_list>
#include <string>
#include <string_view>

namespace perlin::server {
    namespace {
        enum : uint8_t {
            kKnown = 1,
            kSolid = 2,
            kLiquid = 4,
            kHarmful = 8,
            kSeenThrough = 16,
            kFalls = 32,
            kFallingFree = 64,
            kLeaves = 128
        };

        bool containsAny(const std::string& name, std::initializer_list<const char*> parts) {
            return std::ranges::any_of(parts, [&](const char* part) {
                return name.contains(part);
            });
        }

        // The traits of a block by its name, kept by id. Threads that trace blasts may fill the same id
        // with the same value.
        uint8_t shapeOf(uint16_t id) {
            static std::atomic<uint8_t> cache[0x10000] = {};
            if (const uint8_t known = cache[id].load(std::memory_order_relaxed))
                return known;
            const std::string& n = BlockRegistry::Instance().Name(id);
            uint8_t shape = kKnown;
            if (containsAny(n, {"lava", "fire", "cactus", "magma"}))
                shape |= kHarmful;
            if (containsAny(n, {"glass", "leaves", "fence", "bars", "slab", "stairs"}))
                shape |= kSeenThrough;
            if (n.contains("leaves"))
                shape |= kLeaves;
            if (n == "minecraft:water" || n == "minecraft:flowing_water" ||
                n == "minecraft:lava" || n == "minecraft:flowing_lava") {
                shape |= kLiquid;
            } else if (id != 0 && !n.ends_with(":air")) {
                static const char* const passable[] = {
                    "grass",         "fern",          "flower",      "sapling",       "bush",
                    "vine",          "torch",         "rail",        "button",        "pressure_plate",
                    "lever",         "sign",          "banner",      "carpet",        "snow_layer",
                    "seagrass",      "kelp",          "reeds",       "deadbush",      "mushroom",
                    "petals",        "wildflowers",   "leaf_litter", "tulip",         "poppy",
                    "dandelion",     "orchid",        "allium",      "bluet",         "daisy",
                    "lilac",         "peony",         "rose",        "sunflower",     "lichen",
                    "roots",         "dripleaf",      "wheat",       "carrots",       "potatoes",
                    "beetroot",      "cocoa",         "web",         "portal",        "fire",
                    "light_block",   "redstone_wire", "tripwire",    "lily",          "cornflower",
                    "eyeblossom",    "pitcher",       "torchflower", "spore_blossom", "hanging",
                    "structure_void"};
                static constexpr std::string_view full[] = {"minecraft:grass_path",
                                                            "minecraft:dirt_with_roots",
                                                            "minecraft:mangrove_roots",
                                                            "minecraft:muddy_mangrove_roots",
                                                            "minecraft:azalea_leaves_flowered",
                                                            "minecraft:end_portal_frame",
                                                            "minecraft:chorus_flower"};
                const bool plant =
                    !n.contains("block") && !n.contains("stem") && !std::ranges::contains(full, n);
                bool pass = false;
                for (const char* p : passable)
                    if (plant && n.contains(p)) {
                        pass = true;
                        break;
                    }
                if (!pass)
                    shape |= kSolid;
            }
            static constexpr std::string_view gravity[] = {"minecraft:sand",
                                                           "minecraft:red_sand",
                                                           "minecraft:gravel",
                                                           "minecraft:suspicious_sand",
                                                           "minecraft:suspicious_gravel",
                                                           "minecraft:dragon_egg"};
            static constexpr std::string_view replaceable[] = {
                "minecraft:air",           "minecraft:fire",       "minecraft:soul_fire",
                "minecraft:short_grass",   "minecraft:tall_grass", "minecraft:fern",
                "minecraft:large_fern",    "minecraft:dead_bush",  "minecraft:seagrass",
                "minecraft:tall_seagrass", "minecraft:vine",       "minecraft:structure_void",
                "minecraft:light_block",   "minecraft:bush",       "minecraft:short_dry_grass",
                "minecraft:tall_dry_grass"};
            if (n.ends_with("concrete_powder") || n.ends_with("anvil") || std::ranges::contains(gravity, n))
                shape |= kFalls;
            if ((shape & kLiquid) || n.ends_with("_air") || std::ranges::contains(replaceable, n))
                shape |= kFallingFree;
            cache[id].store(shape, std::memory_order_relaxed);
            return shape;
        }
    }

    bool BlockSolid(uint16_t id) {
        return shapeOf(id) & kSolid;
    }

    bool BlockLiquid(uint16_t id) {
        return shapeOf(id) & kLiquid;
    }

    bool BlockHarmful(uint16_t id) {
        return shapeOf(id) & kHarmful;
    }

    bool BlockSeenThrough(uint16_t id) {
        return shapeOf(id) & kSeenThrough;
    }

    bool BlockLeaves(uint16_t id) {
        return shapeOf(id) & kLeaves;
    }

    bool FallsWithGravity(uint16_t id) {
        return id != 0 && (shapeOf(id) & kFalls);
    }

    bool FallingFree(uint16_t id) {
        return id == 0 || (shapeOf(id) & kFallingFree);
    }
}
