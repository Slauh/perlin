#include "world/level/block/BlockCatalog.hpp"
#include "world/level/levelgen/GeneratorBiomes.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include "world/level/structure/Structures.hpp"
#include "world/level/structure/kinds/Kinds.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <tuple>

using namespace perlin::server;
using namespace perlin::server::structure;
using perlin::BlockRegistry;

namespace {
    WorldProbe FlatWorld(const char* biome) {
        WorldProbe probe;
        probe.seed = 12345;
        probe.surface = probe.ground = [](int, int) {
            return 70;
        };
        probe.biome = [index = GeneratorBiomeIndex(biome)](int, int, int) {
            return index;
        };
        return probe;
    }

    ChunkColumn FlatChunk() {
        const uint16_t dirt = BlockCatalog::Instance().DefaultBlock("dirt");
        ChunkColumn column;
        for (int x = 0; x < 16; ++x) {
            for (int z = 0; z < 16; ++z) {
                for (int y = -64; y < 70; ++y) {
                    column.Set(x, y, z, dirt);
                }
            }
        }
        return column;
    }

    bool SameBlocks(const ChunkColumn& a, const ChunkColumn& b) {
        for (int x = 0; x < 16; ++x) {
            for (int z = 0; z < 16; ++z) {
                for (int y = -64; y < 320; ++y) {
                    if (a.Get(x, y, z) != b.Get(x, y, z)) {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    int Fail(const char* what) {
        std::fprintf(stderr, "%s\n", what);
        return 1;
    }
}

int main(int argc, char** argv) {
    if (argc != 2) {
        return 2;
    }
    std::string error;
    if (!BlockCatalog::Instance().Load(argv[1], error)) {
        return Fail(error.c_str());
    }

    Blueprint chest("chest", 1, 1, 1);
    chest.Chest(0, 0, 0, "north", "chests/simple_dungeon");
    const auto facing = [](const char* direction) {
        return BlockCatalog::Instance().Resolve(
            "chest[minecraft:cardinal_direction=" + std::string(direction) + "]");
    };
    if (chest.Blocks(1, false).front() != facing("east") ||
        chest.Blocks(0, true).front() != facing("south") || chest.Blocks(1, true).front() != facing("west")) {
        return Fail("a turned blueprint must turn its blocks");
    }

    const StructureGenerator plains(FlatWorld("plains")), again(FlatWorld("plains"));
    int x = 0, z = 0;
    if (!plains.Locate("village", 0, 0, 100, x, z)) {
        return Fail("no village on a flat plain");
    }
    const int cx = x >> 4, cz = z >> 4;
    std::shared_ptr<const Start> village;
    for (const auto& start : plains.StartsNear(cx, cz)) {
        if (start->type == "village_plains") {
            village = start;
        }
    }
    if (!village || village->pieces.size() < 5) {
        return Fail("a village has a well and at least four houses");
    }
    std::map<std::pair<int, int>, ChunkColumn> placed;
    std::map<std::tuple<int, int, int, std::string>, int> emitted, expected;
    std::map<std::tuple<int, int, int>, uint8_t> beds, colors;
    for (const Piece& piece : village->pieces) {
        for (const auto& bed : piece.blueprint->Beds()) {
            auto [bx, bz] = piece.WorldXZ(bed.x, bed.z);
            beds[{bx, piece.y + bed.y, bz}] = bed.color;
        }
        for (const auto& mob : piece.blueprint->Mobs()) {
            auto [mx, mz] = piece.WorldXZ(mob.x, mob.z);
            ++expected[{mx, piece.y + mob.y, mz, mob.text}];
        }
    }
    const int minX = (village->box.x0 >> 4) - cx, maxX = (village->box.x1 >> 4) - cx;
    const int minZ = (village->box.z0 >> 4) - cz, maxZ = (village->box.z1 >> 4) - cz;
    for (int dx = minX; dx <= maxX; ++dx) {
        for (int dz = minZ; dz <= maxZ; ++dz) {
            ChunkColumn column = FlatChunk();
            plains.Place(cx + dx, cz + dz, column);
            for (const auto& extra : column.generated)
                if (extra.kind == GeneratedExtra::Entity)
                    ++emitted[{extra.x, extra.y, extra.z, extra.text}];
            for (const auto& extra : column.generated)
                if (extra.kind == GeneratedExtra::BedColor)
                    colors[{extra.x, extra.y, extra.z}] = extra.color;
            placed.emplace(std::pair(dx, dz), std::move(column));
        }
    }
    if (beds.empty() || beds != colors)
        return Fail("village beds must retain the template colors across chunk boundaries");
    if (expected.empty() || emitted != expected) {
        return Fail("each village mob must appear in exactly one chunk");
    }
    for (int dx = maxX; dx >= minX; --dx) {
        for (int dz = maxZ; dz >= minZ; --dz) {
            ChunkColumn column = FlatChunk();
            again.Place(cx + dx, cz + dz, column);
            if (!SameBlocks(column, placed.at({dx, dz}))) {
                return Fail("the order chunks are made in must not change them");
            }
        }
    }

    const StructureGenerator desert(FlatWorld("desert"));
    if (!desert.Locate("desert_pyramid", 0, 0, 100, x, z) || desert.Locate("swamp_hut", 0, 0, 100, x, z)) {
        return Fail("the biome decides which temple is built");
    }
    // BDS 1.26.71.1 reports this temple start for seed 12345. Control the biome
    // separately to test placement and coordinates without depending on terrain noise.
    if (!desert.Locate("temple", 552, 648, 0, x, z) || x != 552 || z != 648)
        return Fail("temple locate should return the start chunk center");
    struct Observation {
        int seed, x, z;
    };
    for (auto probe : {Observation{42, 712, 1160}, {-67890, 632, -1496}, {928314, -312, -808}}) {
        auto world = FlatWorld("desert");
        world.seed = probe.seed;
        const StructureGenerator temples(world);
        if (!temples.Locate("temple", probe.x, probe.z, 0, x, z) || x != probe.x || z != probe.z)
            return Fail("temple start differs from BDS 1.26.71.1");
    }
    auto dunes = FlatWorld("desert");
    dunes.surface = [](int u, int v) {
        return u == 7 && v == 9 ? 64 : 70;
    };
    Start pyramid(dunes, 0, 0);
    BuildDesertPyramid(pyramid);
    if (pyramid.pieces.size() != 1)
        return Fail("missing pyramid");
    const auto& piece = pyramid.pieces.front();
    if (piece.turns != 0 || piece.y + 14 != 64 - pyramid.PopulationRandom().NextInt(3) ||
        piece.blueprint->Chests().size() != 4)
        return Fail("pyramid height, orientation or chest count");
    const auto blockAt = [&](int u, int h, int v) {
        const auto cell = piece.blueprint->At(u, h, v);
        return cell ? piece.blocks[cell - 1] : uint16_t(0);
    };
    const auto id = [](const char* name) {
        return BlockCatalog::Instance().DefaultBlock(name);
    };
    if (blockAt(10, 3, 10) != id("stone_pressure_plate") || blockAt(10, 2, 10) != id("cut_sandstone") ||
        blockAt(10, 14, 10) != id("blue_terracotta"))
        return Fail("pyramid trap or floor");
    for (int u = 9; u <= 11; ++u)
        for (int v = 9; v <= 11; ++v)
            if (blockAt(u, 1, v) != id("tnt"))
                return Fail("pyramid TNT layer");
    int brushable = 0;
    for (int u = 13; u <= 19; ++u)
        for (int v = 10; v <= 16; ++v)
            for (int h = 11; h <= 14; ++h)
                brushable += blockAt(u, h, v) == id("suspicious_sand");
    if (brushable < 6 || brushable > 8)
        return Fail("pyramid archaeology room");
    auto swamp = FlatWorld("swamp");
    Start hut(swamp, -1, 2);
    BuildSwampHut(hut);
    if (hut.pieces.size() != 1 || hut.pieces[0].y != 71 || hut.pieces[0].turns != 0 ||
        hut.pieces[0].blueprint->Supports().size() != 4 || hut.pieces[0].blueprint->Mobs().size() != 2)
        return Fail("swamp hut height, orientation, supports or inhabitants");

    if (!plains.Locate("mineshaft", 0, 0, 100, x, z))
        return Fail("no mineshaft in a flat world");
    std::shared_ptr<const Start> shaft;
    for (const auto& start : plains.StartsNear(x >> 4, z >> 4))
        if (start->type == "mineshaft")
            shaft = start;
    if (!shaft)
        return Fail("the located mineshaft must start there");
    const auto kindOf = [](const ChunkColumn& column, int u, int h, int v) {
        return BlockRegistry::Instance().Name(column.Get(u, h, v));
    };
    const auto count = [&](const ChunkColumn& column, std::string_view name) {
        int found = 0;
        for (int u = 0; u < 16; ++u)
            for (int v = 0; v < 16; ++v)
                for (int h = 0; h < 64; ++h)
                    found += kindOf(column, u, h, v) == name;
        return found;
    };
    int rails = 0, bridges = 0;
    for (int u = shaft->box.x0 >> 4; u <= shaft->box.x1 >> 4; ++u) {
        for (int v = shaft->box.z0 >> 4; v <= shaft->box.z1 >> 4; ++v) {
            ChunkColumn ground = FlatChunk(), sea, cave;
            for (int section = 0; section < 8; ++section)
                sea.FillSection(section, id("water"));
            plains.Place(u, v, ground);
            plains.Place(u, v, sea);
            plains.Place(u, v, cave);
            rails += count(ground, "minecraft:rail");
            bridges += count(cave, "minecraft:oak_planks") - count(ground, "minecraft:oak_planks");
            if (count(sea, "minecraft:rail") != 0 || count(sea, "minecraft:oak_planks") != 0)
                return Fail("a mineshaft must not open into the sea");
            for (int a = 0; a < 16; ++a)
                for (int b = 0; b < 16; ++b)
                    for (int h = 0; h < 64; ++h)
                        if (kindOf(ground, a, h, b) == "minecraft:torch" &&
                            *bedrock::Blocks::Get().Text(ground.Get(a, h, b), "torch_facing_direction") ==
                                "top")
                            return Fail("torches of a mineshaft hang at the beams");
        }
    }
    if (rails == 0 || bridges <= 0)
        return Fail("a mineshaft has rails, and planks under them in caves");
    std::printf("Turned blueprints, whole villages in any chunk order and temples by biome passed\n");
    return 0;
}
