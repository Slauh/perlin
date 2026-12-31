#include "world/level/levelgen/feature/TreeSite.hpp"

#include "world/level/levelgen/feature/RegionView.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace perlin::server::bedrock {
    namespace {
        struct SiteBlocks {
            BlockKinds soil{"dirt",
                            "grass_block",
                            "podzol",
                            "dirt_with_roots",
                            "moss_block",
                            "mycelium",
                            "mud",
                            "muddy_mangrove_roots",
                            "coarse_dirt",
                            "farmland",
                            "pale_moss_block"};
            BlockKinds ground{"snow_layer", "wildflowers", "leaf_litter"};
            BlockKinds water{"snow_layer", "wildflowers", "leaf_litter", "water", "flowing_water"};
            BlockKinds paleGarden{"snow_layer",        "wildflowers",     "leaf_litter",
                                  "closed_eyeblossom", "open_eyeblossom", "pale_moss_carpet"};
            BlockKinds mangrove{"snow_layer",    "wildflowers", "leaf_litter", "water",
                                "flowing_water", "vine",        "moss_carpet", "mangrove_propagule"};
            BlockKinds poplar{"snow_layer",     "wildflowers", "leaf_litter",
                              "brown_mushroom", "red_shrub",   "shelf_mushroom"};
            BlockKinds dirt{"dirt", "coarse_dirt"};
            BlockKinds snow{"snow_layer"};
            BlockId dirtBlock = Blocks::Get().Id("dirt");
            std::array<BlockId, 6> vines{};

            SiteBlocks() {
                const Blocks& all = Blocks::Get();
                for (const Direction side : kVineSides) {
                    vines[static_cast<size_t>(side)] = all.With(
                        all.Id("vine"), "vine_direction_bits", static_cast<int32_t>(VineBit(Opposite(side))));
                }
            }
            static const SiteBlocks& Get() {
                static const SiteBlocks blocks;
                return blocks;
            }
        };

        const BlockKinds* CoversOf(Cover cover) {
            const SiteBlocks& blocks = SiteBlocks::Get();
            switch (cover) {
            case Cover::Nothing:
                return nullptr;
            case Cover::Ground:
                return &blocks.ground;
            case Cover::Water:
                return &blocks.water;
            case Cover::PaleGarden:
                return &blocks.paleGarden;
            case Cover::Mangrove:
                return &blocks.mangrove;
            case Cover::Poplar:
                return &blocks.poplar;
            }
            return nullptr;
        }

        BlockId Lying(std::string_view log, const char* axis) {
            return Blocks::Get().IdWith(log, {{"pillar_axis", std::string(axis)}});
        }
    }

    Wood::Wood(std::string_view log, std::string_view leafBlock)
        : upright(Lying(log, "y")), alongX(Lying(log, "x")), alongZ(Lying(log, "z")),
          leaves(Blocks::Get().Id(leafBlock)) {}

    TreeSite::TreeSite(BlockEditor& editor, MersenneTwister& words, const Wood& treeWood, Cover cover,
                       BlockId extraSoil)
        : world(editor), random(words), wood(treeWood), covers(CoversOf(cover)), soil(extraSoil) {}

    bool TreeSite::Air(const IVec3& p) const {
        return Blocks::Get().IsAir(world.Get(p));
    }

    bool TreeSite::Water(const IVec3& p) const {
        const BlockEntry& entry = Blocks::Get().Entry(world.Get(p));
        return entry.liquid && entry.fluid == Fluid::Water;
    }

    bool TreeSite::Solid(const IVec3& p) const {
        return Blocks::Get().Entry(world.Get(p)).solid;
    }

    bool TreeSite::Open(const IVec3& p) const {
        return Blocks::Get().Entry(world.Get(p)).replaceable;
    }

    bool TreeSite::HasLeaves(const IVec3& p) const {
        return Blocks::Get().SameKind(world.Get(p), wood.leaves);
    }

    bool TreeSite::CarriesTree(const IVec3& ground) const {
        const BlockId block = world.Get(ground);
        return SiteBlocks::Get().soil.Contains(block) ||
               (soil != kAirId && Blocks::Get().SameKind(block, soil));
    }

    bool TreeSite::Takes(const IVec3& p) const {
        const BlockId block = world.Get(p);
        return Blocks::Get().IsAir(block) || Blocks::Get().Is(block, Tag::Leaves) ||
               (covers && covers->Contains(block));
    }

    bool TreeSite::PassesThrough(const IVec3& p) const {
        return Takes(p) || (covers != &SiteBlocks::Get().water && CarriesTree(p));
    }

    bool TreeSite::HasRoom(const IVec3& p, int height) const {
        if (!world.Reaches(p.y - 1) || !world.Reaches(p.y + height + 1) || !CarriesTree(p.Down())) {
            return false;
        }
        for (int y = 0; y <= height + 1; ++y) {
            const int reach = y >= height - 1 ? 2 : y == 0 ? 0 : 1;
            for (int x = -reach; x <= reach; ++x) {
                for (int z = -reach; z <= reach; ++z) {
                    if (!PassesThrough(p + IVec3{x, y, z})) {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    bool TreeSite::PutLog(const IVec3& p, BlockId log) const {
        if (!Takes(p) && (!Open(p) || SiteBlocks::Get().snow.Contains(world.Get(p)))) {
            return false;
        }
        world.Set(p, log);
        return true;
    }

    bool TreeSite::PutLeaves(const IVec3& p) const {
        if (!Takes(p)) {
            return false;
        }
        world.Set(p, wood.leaves);
        return true;
    }

    bool TreeSite::PushLeaves(const IVec3& p) const {
        const BlockId block = world.Get(p);
        const BlockEntry& entry = Blocks::Get().Entry(block);
        const bool plant =
            entry.replaceable && entry.fluid == Fluid::None && !SiteBlocks::Get().snow.Contains(block);
        if (!plant && !Blocks::Get().IsAir(block) && !Blocks::Get().Is(block, Tag::Leaves)) {
            return false;
        }
        world.Set(p, wood.leaves);
        return true;
    }

    void TreeSite::PutDirt(const IVec3& ground) const {
        if (!SiteBlocks::Get().dirt.Contains(world.Get(ground))) {
            world.Set(ground, SiteBlocks::Get().dirtBlock);
        }
    }

    void TreeSite::HangVine(const IVec3& from, Direction side, int length) const {
        const BlockId vine = SiteBlocks::Get().vines[static_cast<size_t>(side)];
        for (IVec3 p = from + Offset(side); length > 0 && Air(p); --length, p = p.Down()) {
            world.Set(p, vine);
        }
    }

    void TreeSite::HangVines(const IVec3& log, float chance) const {
        for (const Direction side : kVineSides) {
            if (Percent(chance)) {
                HangVine(log, side, 1);
            }
        }
    }

    float Sine(float angle) {
        const int step = static_cast<int>(angle) & 0xFFFF;
        return static_cast<float>(std::sin(step * (6.28318530717958647692 / 65536.0)));
    }

    bool PutRoundLayer(const TreeSite& site, const IVec3& p, int radius, int width) {
        bool placed = false;
        for (int x = -radius; x < width + radius; ++x) {
            const int dx = std::min(std::abs(x), std::abs(x - width + 1));
            for (int z = -radius; z < width + radius; ++z) {
                const int dz = std::min(std::abs(z), std::abs(z - width + 1));
                if (dx * dx + dz * dz <= radius * radius) {
                    placed = site.PutLeaves(p + IVec3{x, 0, z}) || placed;
                }
            }
        }
        return placed;
    }
}
