// What blocks need under or beside them to stay: plants on soil, sea grass on a sturdy floor, vines on a
// full face.
#include "test_util.hpp"

#include "world/actor/spawn/SpawnGround.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"

#include <cstdio>
#include <map>
#include <string>
#include <tuple>

using namespace perlin::server;
using perlin::StateValue;
using namespace perlin::server::bedrock;

namespace {
    struct MapView : BlockView {
        std::map<std::tuple<int, int, int>, BlockId> blocks;
        BlockId Get(const IVec3& p) const override {
            const auto it = blocks.find({p.x, p.y, p.z});
            return it == blocks.end() ? kAirId : it->second;
        }
        void Put(const IVec3& p, BlockId b) {
            blocks[{p.x, p.y, p.z}] = b;
        }
    };
}

int main(int argc, char** argv) {
    std::string error;
    const std::string dir = argc > 1 ? argv[1] : "data";
    if (!BlockCatalog::Instance().Load(dir, error)) {
        std::printf("block data: %s\n", error.c_str());
        return 1;
    }
    const Blocks& b = Blocks::Get();
    const BlockId grass = b.Id("minecraft:short_grass"), dirt = b.Id("minecraft:dirt"),
                  stone = b.Id("minecraft:stone");
    CHECK(grass != kAirId && dirt != kAirId);
    MapView view;
    const IVec3 at{0, 64, 0};
    view.Put(at, grass);
    view.Put(at.Down(), dirt);
    CHECK(CanSurvive(view, grass, at));
    view.Put(at.Down(), stone);
    CHECK(!CanSurvive(view, grass, at));
    view.Put(at.Down(), kAirId);
    CHECK(!CanSurvive(view, grass, at));
    CHECK(b.Entry(stone).full && b.Entry(stone).solid);
    CHECK(!b.Entry(b.Id("minecraft:air")).solid || b.IsAir(b.Id("minecraft:air")));
    CHECK(b.Is(b.Id("minecraft:oak_leaves"), Tag::Leaves));

    for (const char* full : {"minecraft:grass_path", "minecraft:dirt_with_roots", "minecraft:mangrove_roots",
                             "minecraft:azalea_leaves_flowered", "minecraft:chorus_flower"})
        CHECK(BlockSolid(b.Id(full)));
    for (const char* plant : {"minecraft:short_grass", "minecraft:hanging_roots", "minecraft:poppy"})
        CHECK(!BlockSolid(b.Id(plant)));

    for (const char* ground : {"minecraft:grass_block", "minecraft:sand", "minecraft:oak_log",
                               "minecraft:ice", "minecraft:soul_sand"})
        CHECK(actor::carriesSpawns(b.Id(ground), 0));
    for (const char* other :
         {"minecraft:oak_leaves", "minecraft:cherry_leaves", "minecraft:glass", "minecraft:oak_fence",
          "minecraft:chest", "minecraft:short_grass", "minecraft:bedrock"})
        CHECK(!actor::carriesSpawns(b.Id(other), 0));
    CHECK(!actor::carriesSpawns(b.Id("minecraft:glowstone"), 15));
    CHECK(actor::carriesSpawns(
        b.IdWith("minecraft:oak_slab", {{"minecraft:vertical_half", StateValue(std::string("top"))}}), 0));
    CHECK(!actor::carriesSpawns(
        b.IdWith("minecraft:oak_slab", {{"minecraft:vertical_half", StateValue(std::string("bottom"))}}), 0));

    // A vine hanging on the south face keeps it only while that block is there.
    const BlockId vine = b.IdWith("minecraft:vine", {{"vine_direction_bits", StateValue(int32_t(1))}});
    Shapes shapes;
    view.blocks.clear();
    view.Put(at, vine);
    view.Put(at + IVec3{0, 0, 1}, stone);
    CHECK(shapes.UpdateFromNeighbours(view, at) == vine);
    view.Put(at + IVec3{0, 0, 1}, kAirId);
    CHECK(shapes.UpdateFromNeighbours(view, at) == kAirId);

    if (g_failed)
        return 1;
    std::printf("block_support_test: ok\n");
    return 0;
}
