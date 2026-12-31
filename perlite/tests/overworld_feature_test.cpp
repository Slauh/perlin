// The Overworld's ores, trees and plants, each placed in small terrain made for it.
#include "test_util.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/block/Waterlog.hpp"
#include "world/level/levelgen/Generator.hpp"
#include "world/level/levelgen/feature/OverworldFeatures.hpp"
#include "world/level/levelgen/feature/Trees.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>

using namespace perlin::server;
using perlin::kMinY;
using perlin::kSections;
using perlin::kCells;
using namespace perlin::server::bedrock;

namespace {
    BlockId Block(std::string_view name) {
        return Blocks::Get().Id(name);
    }

    // Flat stone up to y 63 in every chunk, and the chunk that features write to.
    class Ground {
    public:
        Ground() {
            for (size_t i = 0; i < raw.size(); ++i) {
                region[i] = &raw[i];
                for (int section = 0; section < 8; ++section) {
                    raw[i].FillSection(section, Block("stone"));
                }
            }
        }
        ChunkColumn& Center() {
            return raw[static_cast<size_t>(DecorationSlot(0, 0))];
        }
        void Fill(int x0, int x1, int y0, int y1, int z0, int z1, BlockId block) {
            for (int x = x0; x <= x1; ++x) {
                for (int y = y0; y <= y1; ++y) {
                    for (int z = z0; z <= z1; ++z) {
                        Center().Set(x, y, z, block);
                    }
                }
            }
        }
        template <class Feature> void Place(const Feature& feature, const IVec3& p, uint32_t seed = 7) {
            out = Center().Clone();
            RawSurface surface({0, 0}, region.data());
            RegionView view({0, 0}, {0, 0}, region.data(), surface);
            MersenneTwister random(seed);
            feature.Place(view, p, random);
            view.TakeBlocks().PlaceIn(*out, 0, 0);
        }
        int Count(std::string_view name) const {
            int count = 0;
            for (int x = 0; x < 16; ++x) {
                for (int z = 0; z < 16; ++z) {
                    for (int y = kMinY; y < 128; ++y) {
                        count += Is(x, y, z, name);
                    }
                }
            }
            return count;
        }
        bool Is(int x, int y, int z, std::string_view name) const {
            return Blocks::Get().SameKind(out->Get(x, y, z), Block(name));
        }

        std::array<ChunkColumn, kDecorationArea> raw;
        std::array<const ChunkColumn*, kDecorationArea> region{};
        std::optional<ChunkColumn> out;
    };

    void TestExposureDraws() {
        MersenneTwister actual(12345), expected(12345);
        CHECK(!OreRequiresExposureCheck(actual, 0.0) && OreRequiresExposureCheck(actual, 1.0));
        for (int i = 0; i < 128; ++i) {
            const double chance = i % 2 ? 0.25 : 0.5;
            CHECK(OreRequiresExposureCheck(actual, chance) == (expected.NextFloat() < chance));
        }
        CHECK(actual.NextU32() == expected.NextU32());
    }

    void TestOre() {
        Ground ground;
        ground.Fill(0, 15, 0, 31, 0, 15, Block("deepslate"));
        ground.Fill(0, 15, 20, 20, 0, 15, Block("air"));
        ground.Place(Ore("coal_ore", 17), {0, 24, 0});
        CHECK(ground.Count("deepslate_coal_ore") > 5 && ground.Count("coal_ore") == 0);
        ground.Place(Ore("diamond_ore", 7, 1.0f), {0, 20, 0});
        for (int x = 0; x < 16; ++x) {
            for (int z = 0; z < 16; ++z) {
                CHECK(!ground.Is(x, 19, z, "deepslate_diamond_ore"));
                CHECK(!ground.Is(x, 21, z, "deepslate_diamond_ore"));
            }
        }
    }

    struct GrownTree {
        TreeKind kind;
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
            GrowTree(kind, view, p, random);
        }
    };

    void TestTree() {
        Ground ground;
        ground.Fill(8, 8, 63, 63, 8, 8, Block("grass_block"));
        ground.Place(GrownTree{TreeKind::Oak}, {8, 64, 8});
        const int height = ground.Count("oak_log");
        CHECK(height >= 4 && height <= 6);
        for (int y = 64; y < 64 + height; ++y) {
            CHECK(ground.Is(8, y, 8, "oak_log"));
        }
        CHECK(ground.Is(8, 63, 8, "dirt") && ground.Is(8, 64 + height, 8, "oak_leaves"));
        ground.Place(GrownTree{TreeKind::Oak}, {4, 64, 4});
        CHECK(ground.Count("oak_log") == 0);
        ground.Fill(9, 9, 66, 66, 8, 8, Block("stone"));
        ground.Place(GrownTree{TreeKind::Oak}, {8, 64, 8});
        CHECK(ground.Count("oak_log") == 0 && ground.Count("oak_leaves") == 0);
        CHECK(ground.Is(8, 63, 8, "grass_block"));
    }

    void TestTreesOfNeighbours() {
        Ground ground;
        ground.Fill(15, 15, 63, 63, 8, 8, Block("grass_block"));
        RawSurface surface({0, 0}, ground.region.data());
        RegionView view({0, 0}, {0, 0}, ground.region.data(), surface);
        MersenneTwister random(5);
        CHECK(GrowTree(TreeKind::Oak, view, {15, 64, 8}, random).has_value());
        const auto writes = view.TakeBlocks();
        auto& east = ground.raw[DecorationSlot(1, 0)];
        east.Set(0, 66, 8, Block("birch_log"));
        writes.PlaceIn(east, 1, 0);
        CHECK(Blocks::Get().SameKind(east.Get(0, 66, 8), Block("birch_log")));
        CHECK(Blocks::Get().SameKind(east.Get(0, 67, 8), Block("oak_leaves")));
        // Leaves of another tree do not cut the trunk.
        auto home = ground.Center().Clone();
        home.Set(15, 65, 8, Block("birch_leaves"));
        writes.PlaceIn(home, 0, 0, true);
        CHECK(Blocks::Get().SameKind(home.Get(15, 65, 8), Block("oak_log")));
    }

    void TestTreeTops() {
        Ground ground;
        ground.Fill(0, 15, 63, 63, 0, 15, Block("grass_block"));
        for (const TreeKind kind : {TreeKind::Oak, TreeKind::Birch, TreeKind::TallBirch, TreeKind::Spruce,
                                    TreeKind::Pine, TreeKind::GiantSpruce, TreeKind::GiantPine,
                                    TreeKind::Jungle, TreeKind::DarkOak, TreeKind::PaleOak}) {
            for (uint32_t seed = 1; seed <= 20; ++seed) {
                ground.Place(GrownTree{kind}, {7, 64, 7}, seed);
                IVec3 top{0, 0, 0};
                for (int x = 0; x < 16; ++x) {
                    for (int z = 0; z < 16; ++z) {
                        for (int y = 64; y < 127; ++y) {
                            if (y > top.y && Blocks::Get().Is(ground.out->Get(x, y, z), Tag::Logs)) {
                                top = {x, y, z};
                            }
                        }
                    }
                }
                CHECK(top.y >= 67);
                CHECK(Blocks::Get().Is(ground.out->Get(top.x, top.y + 1, top.z), Tag::Leaves));
            }
        }
    }

    void TestEveryTreeGrows() {
        Ground ground;
        ground.Fill(0, 15, 63, 63, 0, 15, Block("grass_block"));
        for (int kind = 0; kind <= static_cast<int>(TreeKind::FallenPoplar); ++kind) {
            bool grown = false;
            for (uint32_t seed = 1; seed <= 20; ++seed) {
                ground.Place(GrownTree{static_cast<TreeKind>(kind)}, {7, 64, 7}, seed);
                bool wood = false;
                for (int y = 64; y < 100; ++y) {
                    wood = wood || Blocks::Get().Is(ground.out->Get(7, y, 7), Tag::Logs);
                }
                grown = grown || wood;
            }
            CHECK(grown);
        }
    }

    void TestJungle() {
        Ground ground;
        ground.Fill(0, 15, 63, 63, 0, 15, Block("grass_block"));
        int leaves = 0, cocoa = 0, vines = 0, bushes = 0;
        for (uint32_t seed = 1; seed <= 20; ++seed) {
            ground.Place(Grove{Grove::Mix::Jungle, 50.0f}, {0, 64, 0}, seed);
            leaves += ground.Count("jungle_leaves");
            cocoa += ground.Count("cocoa");
            vines += ground.Count("vine");
            bushes += ground.Count("oak_leaves");
        }
        CHECK(leaves > 2000 && cocoa > 0 && vines > 100 && bushes > 100);
        ground.Place(Bamboo{true}, {8, 64, 8});
        CHECK(ground.Count("bamboo") >= 6 && ground.Is(8, 64, 8, "bamboo"));
    }

    void TestPaleGarden() {
        Ground ground;
        ground.Fill(0, 15, 63, 63, 0, 15, Block("grass_block"));
        int hanging = 0, moss = 0, hearts = 0;
        for (uint32_t seed = 1; seed <= 60; ++seed) {
            ground.Place(ForestTree{ForestTree::Kind::PaleGarden}, {7, 64, 7}, seed);
            CHECK(ground.Count("pale_oak_log") > 20);
            hanging += ground.Count("pale_hanging_moss");
            moss += ground.Count("pale_moss_block");
            hearts += ground.Count("creaking_heart");
        }
        CHECK(hanging > 60 && moss > 600 && hearts > 0 && hearts < 20);
    }

    void TestPumpkins() {
        Ground ground;
        ground.Fill(0, 15, 63, 63, 0, 7, Block("grass_block"));
        ground.Place(PumpkinPatch{}, {8, 64, 7});
        CHECK(ground.Count("pumpkin") > 0);
        for (int x = 0; x < 16; ++x) {
            for (int z = 8; z < 16; ++z) {
                CHECK(!ground.Is(x, 64, z, "pumpkin"));
            }
        }
        for (const bool java : {false, true}) {
            const OverworldFeatures features(42, java);
            const auto patches = std::ranges::count_if(features.Rules(), [](const auto& rule) {
                return std::holds_alternative<PumpkinPatch>(rule.feature) && rule.denominator == 300;
            });
            CHECK(patches == 1);
        }
    }

    void TestSediment() {
        Ground ground;
        ground.Fill(2, 14, 63, 63, 2, 14, Block("dirt"));
        ground.Fill(2, 14, 64, 70, 2, 14, Block("water"));
        ground.Place(SedimentDisk("gravel", 6, 2), {8, 64, 8});
        CHECK(ground.Is(8, 63, 8, "gravel") && ground.Is(8, 62, 8, "stone") && ground.Is(8, 64, 8, "water"));
        ground.Place(SedimentDisk("gravel", 6, 2), {0, 64, 0});
        CHECK(ground.Count("gravel") == 0);
    }

    void TestWaterPlants() {
        Ground ground;
        ground.Fill(8, 8, 64, 72, 8, 8, Block("water"));
        ground.Place(Kelp(), {8, 100, 8});
        CHECK(ground.Is(8, 64, 8, "kelp") && ground.Is(8, 66, 8, "kelp") && ground.Is(8, 72, 8, "water"));
        CHECK(waterlog::IsWater(ground.out->GetLiquid(8, 64, 8)));
        ground.Place(Seagrass(), {8, 100, 8});
        CHECK(ground.Is(8, 64, 8, "seagrass") && waterlog::IsWater(ground.out->GetLiquid(8, 64, 8)));
        ground.Place(Kelp(), {4, 100, 4});
        CHECK(ground.Count("kelp") == 0);
        ground.Fill(5, 5, 64, 66, 5, 5, Block("water"));
        RawSurface surface({0, 0}, ground.region.data());
        RegionView view({0, 0}, {0, 0}, ground.region.data(), surface);
        MersenneTwister rng(7);
        Kelp().Place(view, {5, 67, 5}, rng, true);
        for (int y = 64; y <= 66; ++y)
            CHECK(Blocks::Get().SameKind(view.Get({5, y, 5}), Block("kelp")));
        CHECK(view.Air({5, 67, 5}));
    }

    void TestCoral() {
        Ground ground;
        const auto coral = [&] {
            int count = 0;
            for (const char* color : {"tube", "brain", "bubble", "fire", "horn"}) {
                count += ground.Count(std::string(color) + "_coral_block");
            }
            return count;
        };
        for (uint32_t seed = 1; seed <= 12; ++seed) {
            ground.Place(CoralReef(), {8, 64, 8}, seed);
            CHECK(coral() == 0);
        }
        ground.Fill(0, 15, 64, 90, 0, 15, Block("water"));
        int plants = 0;
        for (uint32_t seed = 1; seed <= 12; ++seed) {
            ground.Place(CoralReef(), {8, 64, 8}, seed);
            CHECK(coral() > 0);
            for (int x = 0; x < 16; ++x) {
                for (int z = 0; z < 16; ++z) {
                    for (int y = 64; y <= 90; ++y) {
                        if (Blocks::Get().Is(ground.out->Get(x, y, z), Tag::Corals)) {
                            ++plants;
                            CHECK(waterlog::IsWater(ground.out->GetLiquid(x, y, z)));
                        }
                    }
                }
            }
        }
        CHECK(plants > 0);
    }

    void TestGeode() {
        Ground ground;
        int buds = 0;
        for (uint32_t seed = 1; seed <= 8; ++seed) {
            ground.Place(Geode(false), {0, 20, 0}, seed);
            CHECK(ground.Count("amethyst_block") > 20 && ground.Count("calcite") > 20);
            CHECK(ground.Count("smooth_basalt") > 20 && ground.Is(0, 0, 0, "stone"));
            for (const char* bud :
                 {"small_amethyst_bud", "medium_amethyst_bud", "large_amethyst_bud", "amethyst_cluster"}) {
                buds += ground.Count(bud);
            }
        }
        CHECK(buds > 0);

        // No ore of a chunk decorated before stays in its walls.
        const int calcite = ground.Count("calcite");
        ChunkColumn mined = ground.Center().Clone();
        for (int section = 0; section < 8; ++section) {
            mined.FillSection(section, Block("tuff"));
        }
        RawSurface surface({0, 0}, ground.region.data());
        RegionView view({0, 0}, {0, 0}, ground.region.data(), surface);
        MersenneTwister random(8);
        Geode(false).Place(view, {0, 20, 0}, random);
        view.TakeBlocks().PlaceIn(mined, 0, 0, true);
        ground.out = std::move(mined);
        CHECK(ground.Count("calcite") == calcite);

        // Not in a cave.
        ground.Fill(0, 15, 0, 63, 0, 15, Block("air"));
        ground.Place(Geode(false), {0, 20, 0}, 3);
        CHECK(ground.Count("calcite") == 0);
    }

    void TestDripstone() {
        Ground ground;
        ground.Fill(8, 8, 70, 70, 8, 8, Block("stone"));
        ground.Place(PointedDripstone(), {8, 69, 8});
        CHECK(ground.Is(8, 70, 8, "dripstone_block") && ground.Is(8, 69, 8, "pointed_dripstone"));
        CHECK(Blocks::Get().Flag(ground.out->Get(8, 69, 8), "hanging"));
    }

    void TestNaturalFeatures() {
        Ground ground;
        ground.Place(WinterIce{false}, {8, 64, 8});
        CHECK(ground.Count("packed_ice") == 0);
        ground.Fill(4, 12, 63, 63, 4, 12, Block("snow"));
        ground.Place(WinterIce{false}, {8, 64, 8});
        CHECK(ground.Is(8, 69, 8, "packed_ice"));
        ground.Place(WinterIce{true}, {8, 64, 8});
        CHECK(ground.Count("packed_ice") == 13 || ground.Count("packed_ice") == 29);
        ground.Place(ForestRock{}, {8, 64, 8});
        CHECK(ground.Count("mossy_cobblestone") > 0);
        ground.Place(Spring{false}, {8, 30, 8});
        CHECK(ground.Is(8, 30, 8, "stone"));
        ground.Fill(7, 7, 30, 30, 8, 8, kAirId);
        ground.Place(Spring{false}, {8, 30, 8});
        CHECK(ground.Is(8, 30, 8, "water"));
        CHECK(ground.out->fluidTicks.size() == 1);
        CHECK(!ground.out->fluidTicks.empty() &&
              (ground.out->fluidTicks.front() == GeneratedFluidTick{Block("water"), 30, 8, 8}));
        ground.Place(Spring{true}, {8, 30, 8});
        CHECK(ground.Is(8, 30, 8, "lava"));
        ground.Fill(9, 9, 30, 30, 8, 8, kAirId);
        ground.Place(Spring{true}, {8, 30, 8});
        CHECK(ground.Is(8, 30, 8, "stone"));
    }

    void TestRules() {
        const OverworldFeatures features(42);
        CHECK(features.Rules().size() == 117);
        CHECK(OverworldFeatures(42, true).Rules().size() == 75);
        Ground ground;
        for (ChunkColumn& column : ground.raw) {
            for (int x = 0; x < 16; ++x) {
                for (int z = 0; z < 16; ++z) {
                    column.Set(x, 63, z, Block("grass_block"));
                    column.SetBiome(x, z, 0, 1);
                }
            }
        }
        // The second chunk takes over what its neighbour already worked out.
        const OverworldFeatures shared(42);
        auto first = ground.Center().Clone(), second = ground.Center().Clone(),
             neighbour = ground.Center().Clone();
        features.Decorate({0, 0}, ground.region.data(), first);
        shared.Decorate({1, 0}, ground.region.data(), neighbour);
        shared.Decorate({0, 0}, ground.region.data(), second);
        bool same = true;
        for (int section = 0; section < kSections; ++section) {
            for (int i = 0; i < kCells; ++i) {
                const int x = i >> 8, z = (i >> 4) & 15, y = kMinY + section * 16 + (i & 15);
                same = same && first.Get(x, y, z) == second.Get(x, y, z);
            }
        }
        CHECK(same);
        ground.out = std::move(first);
        CHECK(ground.Count("coal_ore") > 0 && ground.Count("short_grass") > 5 && ground.Count("cactus") == 0);
    }
}

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    const std::filesystem::path data(argv[1]);
    std::string error;
    if (!BlockCatalog::Instance().Load(data.string(), error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    TestExposureDraws();
    TestOre();
    TestTree();
    TestTreesOfNeighbours();
    TestTreeTops();
    TestEveryTreeGrows();
    TestJungle();
    TestPaleGarden();
    TestPumpkins();
    TestSediment();
    TestWaterPlants();
    TestCoral();
    TestGeode();
    TestDripstone();
    TestNaturalFeatures();
    TestRules();
    std::printf("overworld_feature_test: %d failed\n", g_failed);
    return g_failed ? 1 : 0;
}
