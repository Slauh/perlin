#include "client/systems/blocks/BucketUse.hpp"

#include "client/systems/blocks/BlockCollision.hpp"
#include "client/systems/blocks/BlockUse.hpp"
#include "util/Strings.hpp"
#include "world/level/Level.hpp"
#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <array>

namespace perlin::blockuse {
    namespace {
        bool FillsItsCell(uint16_t block) {
            return std::ranges::any_of(LevelCollision::ShapeOf(block).boxes, [](const physics::Box& box) {
                return box.x0 <= 0 && box.y0 <= 0 && box.z0 <= 0 && box.x1 >= 1 && box.y1 >= 1 && box.z1 >= 1;
            });
        }

        std::optional<BucketUse> Fill(const Level& level, glm::ivec3 cell) {
            const uint16_t block = level.GetBlock(cell.x, cell.y, cell.z);
            if (LevelCollision::ShapeOf(block).powderSnow)
                return BucketUse{cell, "minecraft:powder_snow_bucket"};
            for (const uint16_t liquid : {block, level.GetLiquid(cell.x, cell.y, cell.z)}) {
                const auto& shape = LevelCollision::ShapeOf(liquid);
                if (shape.fluid != 0 && shape.fluidDepth == 0)
                    return BucketUse{cell,
                                     shape.fluid == 1 ? "minecraft:water_bucket" : "minecraft:lava_bucket"};
            }
            return std::nullopt;
        }
    }

    bool IsBucket(std::string_view item) {
        const std::string_view name = str::StripNamespace(item);
        return name == "bucket" || (name.ends_with("_bucket") && name != "milk_bucket");
    }

    bool Soaks(const BlockRegistry& registry, uint16_t block) {
        const std::string& full = registry.Name(block);
        const std::string_view name = str::StripNamespace(full);
        if (name == "cauldron" || name == "structure_void")
            return false;
        return !FillsItsCell(block) || name.ends_with("leaves") || name.contains("leaves_flowered") ||
               name.ends_with("copper_grate") || name == "mangrove_roots" || name == "scaffolding";
    }

    std::optional<BucketUse> UseBucket(const BlockRegistry& registry, const Level& level,
                                       std::string_view item, glm::ivec3 clicked, int face) {
        if (!IsBucket(item) || face < 0 || face > 5)
            return std::nullopt;
        const std::string_view bucket = str::StripNamespace(item);
        if (bucket == "bucket")
            return Fill(level, clicked);
        static constexpr std::array<glm::ivec3, 6> kBeside{
            {{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}}};
        const bool holdsWater = bucket != "lava_bucket" && bucket != "powder_snow_bucket";
        // Water goes into a slab or a fence, but washes grass away.
        const auto takesWater = [&](uint16_t block) {
            return holdsWater && !LevelCollision::ShapeOf(block).boxes.empty() && Soaks(registry, block);
        };
        const uint16_t clickedBlock = level.GetBlock(clicked.x, clicked.y, clicked.z);
        const glm::ivec3 cell = takesWater(clickedBlock) ? clicked : clicked + kBeside[face];
        bool loaded = false;
        const uint16_t there = level.GetBlock(cell.x, cell.y, cell.z, loaded);
        if (!loaded)
            return std::nullopt;
        const bool open = LevelCollision::ShapeOf(there).boxes.empty() || IsReplaceable(registry.Name(there));
        if (!open && (!takesWater(there) || level.GetLiquid(cell.x, cell.y, cell.z) != 0))
            return std::nullopt;
        return BucketUse{cell, "minecraft:bucket"};
    }
}
