#include "world/level/structure/kinds/Kinds.hpp"
#include "world/level/levelgen/GeneratorBiomes.hpp"
#include "world/level/levelgen/StructureFile.hpp"
#include <cstdio>
#include <set>
using namespace perlin::server;
using namespace perlin::server::structure;

int main() {
    WorldProbe w;
    w.seed = 42;
    w.ground = w.surface = [](int, int){ return 72; };
    w.biome = [](int, int, int) { return GeneratorBiomeIndex("stony_shore"); };
    Start treasure(w, -2, 3);
    BuildBuriedTreasure(treasure);
    if (treasure.pieces.size() != 1)
        return 12;
    const auto& chest = treasure.pieces.front();
    if (chest.x != -24 || chest.z != 56 || chest.y < 67 || chest.y > 68 ||
        chest.blueprint->sizeX != 1 || chest.blueprint->sizeY != 1 || chest.blueprint->sizeZ != 1 ||
        chest.blueprint->Chests().size() != 1 ||
        chest.blueprint->Chests().front().text != "chests/buriedtreasure")
        return 13;
    int checked = 0;
    auto check = [&](const char* biome, void (*build)(Start&), std::string_view prefix) {
        w.biome = [id = GeneratorBiomeIndex(biome)](int,int,int){ return id; };
        for (int i = -8; i < 8; ++i) {
            Start start(w, i, 3 - i);
            build(start);
            if (start.pieces.empty() || !start.pieces.front().blueprint->name.starts_with(prefix)) {
                std::fprintf(stderr, "No template for %s at %d\n", biome, i);
                return false;
            }
            for (const auto& p : start.pieces) {
                const auto& b = *p.blueprint;
                if (p.box.y0 < w.minY || p.box.y1 > w.maxY ||
                    (p.blocks.empty() && (!p.attachment || b.Mobs().empty()))) {
                    std::fprintf(stderr, "Invalid template %s at y=%d\n", b.name.c_str(), p.box.y0);
                    return false;
                }
                for (int x = 0; x < b.sizeX; ++x)
                    for (int z = 0; z < b.sizeZ; ++z) {
                        auto [u,v] = p.WorldXZ(x,z);
                        if (u < p.box.x0 || u > p.box.x1 || v < p.box.z0 || v > p.box.z1)
                            return false;
                        for (int y = 0; y < b.sizeY; ++y)
                            if (b.At(x,y,z) > p.blocks.size())
                                return false;
                    }
                ++checked;
            }
        }
        return true;
    };
    if (!check("forest", BuildCamp, "abandoned_camp/") ||
        !check("snowy_plains", BuildIgloo, "igloo/") ||
        !check("ocean", BuildShipwreck, "shipwreck/") ||
        !check("warm_ocean", BuildOceanRuin, "ruin/") ||
        !check("plains", BuildPillagerOutpost, "pillageroutpost/") ||
        !check("taiga", BuildTrailRuins, "trail_ruins/") ||
        !check("deep_dark", BuildAncientCity, "ancient_city/") ||
        !check("plains", [](Start& s){ BuildVillage(s, VillageStyle::Plains); }, "village/") ||
        !check("forest", BuildRuinedPortal, "ruined_portal/"))
        return 1;
    w.biome = [](int, int, int) { return GeneratorBiomeIndex("plains"); };
    w.villageFloor = [](int x, int z) { return 104 + ((x + z) & 3); };
    Start ridge(w, -1, 0);
    BuildVillage(ridge, VillageStyle::Plains);
    if (ridge.pieces.size() < 2)
        return 2;
    for (const auto& piece : ridge.pieces) {
        if (piece.attachment || piece.blueprint->name.contains("/streets/") || piece.blueprint->name.contains("/terminators/"))
            continue; // These are projected onto each individual surface column.
        for (int x = piece.box.x0; x <= piece.box.x1; ++x)
            for (int z = piece.box.z0; z <= piece.box.z1; ++z)
                if (piece.box.y0 < w.villageFloor(x, z) || piece.box.y0 - w.villageFloor(x, z) > 4)
                    return 3;
    }
    for (const auto style : {VillageStyle::Plains, VillageStyle::Desert, VillageStyle::Savanna,
                             VillageStyle::Snowy, VillageStyle::Taiga}) {
        constexpr const char* biomes[] = {"plains", "desert", "savanna", "snowy_plains", "taiga"};
        w.biome = [id = GeneratorBiomeIndex(biomes[static_cast<int>(style)])](int,int,int){ return id; };
        w.villageFloor = [](int, int) { return 80; };
        Start flat(w, 0, 0);
        BuildVillage(flat, style);
        bool path = false, house = false;
        std::set<std::pair<int,int>> occupied;
        for (const auto& p : flat.pieces) {
            path |= p.blueprint->name.contains("/streets/");
            house |= p.blueprint->name.find("/houses/") != std::string::npos;
            if (p.attachment)
                continue; // Vertical connections share an X/Z column with the parent.
            // A street's reservation contains its houses. Actual paving cannot
            // intersect another piece's foundation.
            const auto& b = *p.blueprint;
            for (int u = 0; u < b.sizeX; ++u)
                for (int v = 0; v < b.sizeZ; ++v)
                    if (b.At(u,0,v) && !occupied.insert(p.WorldXZ(u,v)).second) {
                        std::fprintf(stderr,"Intersecting floor in %s\n", b.name.c_str());
                        return 7;
                    }
        }
        if (!path || !house) {
            std::fprintf(stderr, "Missing street or house for style %d\n", int(style));
            return 8;
        }
    }
    w.biome = [](int, int, int) { return GeneratorBiomeIndex("plains"); };
    w.seed = 48;
    Start abandoned(w, 0, 0);
    BuildVillage(abandoned, VillageStyle::Plains);
    bool zombie = false;
    for (const auto& piece : abandoned.pieces)
        for (const auto& mob : piece.blueprint->Mobs()) {
            if (mob.text == "minecraft:villager_v2" || mob.text == "minecraft:iron_golem")
                return 9;
            zombie |= mob.text == "minecraft:zombie_villager_v2";
        }
    if (!zombie)
        return 10;
    w.seed = 42;
    w.biome = [](int x, int, int z) {
        return GeneratorBiomeIndex(x == 6 && z == 10 ? "forest" : "plains");
    };
    Start boundary(w, 0, 0);
    BuildVillage(boundary, VillageStyle::Plains);
    if (!boundary.pieces.empty())
        return 11;
    w.biome = [](int, int, int) { return GeneratorBiomeIndex("plains"); };
    w.villageFloor = [](int x, int) { return x & 1 ? 91 : 70; };
    Start cliff(w, 0, 0);
    BuildVillage(cliff, VillageStyle::Plains);
    if (!cliff.pieces.empty())
        return 4;
    w.villageFloor = [&](int, int) { return w.minY; };
    Start lake(w, 0, 0);
    BuildVillage(lake, VillageStyle::Plains);
    if (!lake.pieces.empty())
        return 5;
    w.dimension = kNether;
    w.minY = 0;
    w.maxY = 127;
    if (!check("nether_wastes", BuildBastion, "bastion/"))
        return 6;
    if (!check("nether_wastes", BuildRuinedPortal, "ruined_portal/"))
        return 1;
    perlin::nbt::Value root;
    if (!LoadStructure({}, "endcity/ship.nbt", root) || !root.Find("blocks") ||
        !LoadStructure({}, "nether_fossils/fossil_1.nbt", root) || !root.Find("blocks"))
        return 1;
    std::printf("%d template pieces checked\n", checked);
}
