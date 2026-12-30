#include "world/level/levelgen/StructureFile.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"
#include "world/level/levelgen/end/EndCity.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include "world/level/block/Blocks.hpp"
#include "util/Nbt.hpp"
#include <filesystem>

namespace perlin::server::theend {
    namespace {
        enum class Marker { None, Chest, Sentry, Frame };
        struct Cell {
            CityPoint pos;
            uint16_t id;
            Marker marker = Marker::None;
        };
        constexpr int reach = 12;
        int RegionOf(int v) {
            return v / 20 - (v % 20 < 0);
        }
        int Face(std::string_view name, int turn) {
            constexpr std::string_view dirs[] = {"north", "east", "south", "west"};
            for (int i = 0; i < 4; ++i)
                if (dirs[i] == name)
                    return (i + turn) & 3;
            return 0;
        }
        uint16_t State(const nbt::Value& state, int turn) {
            const auto& blocks = bedrock::Blocks::Get();
            auto name = state.String("Name");
            if (name.starts_with("minecraft:"))
                name.erase(0, 10);
            const auto props = state.Find("Properties");
            if (name == "air" || name == "structure_block" || name == "structure_void")
                return 0;
            if (!props)
                return blocks.Id(name);
            const int face = Face(props->String("facing"), turn);
            constexpr int dir[] = {2, 5, 3, 4};
            constexpr int stairs[] = {3, 0, 2, 1};
            constexpr const char* cardinal[] = {"north", "east", "south", "west"};
            if (name == "chest")
                return blocks.IdWith(name, {{"minecraft:cardinal_direction", std::string(cardinal[face])}});
            if (name == "purpur_stairs")
                return blocks.IdWith(name, {{"weirdo_direction", int32_t(stairs[face])},
                                            {"upside_down_bit", props->String("half") == "top"}});
            if (name == "purpur_pillar") {
                auto axis = props->String("axis", "y");
                if ((turn & 1) && axis != "y")
                    axis = axis == "x" ? "z" : "x";
                return blocks.IdWith(name, {{"pillar_axis", axis}});
            }
            if (name == "stained_glass")
                return blocks.Id(props->String("color") + "_stained_glass");
            if (name == "purpur_slab" || name == "purpur_double_slab")
                return blocks.IdWith(name, {{"minecraft:vertical_half", props->String("half", "bottom")}});
            if (name == "skull")
                name = "dragon_head";
            if (name == "ladder" || name == "dragon_head" || name == "end_rod" || name == "wall_banner") {
                const auto f = props->String("facing");
                return blocks.IdWith(
                    name, {{"facing_direction",
                            int32_t(f == "up"     ? 1
                                    : f == "down" ? 0
                                                  : dir[name == "end_rod" ? (face + 2) % 4 : face])}});
            }
            return blocks.Id(name);
        }
    }
    struct CityTemplate {
        std::vector<Cell> cells;
        void Load(const std::string& dir, const CityPiece& p) {
            nbt::Value root;
            auto fileName = std::string(p.name) + ".nbt";
            if (!LoadStructure(dir, std::filesystem::path("endcity") / fileName, root))
                return;
            const auto palette = root.Find("palette"), blocks = root.Find("blocks");
            if (!palette || !blocks)
                return;
            std::vector<uint16_t> ids;
            for (const auto& s : palette->list)
                ids.push_back(State(s, p.rotation));
            for (const auto& row : blocks->list) {
                const auto pos = row.Find("pos"), tag = row.Find("nbt");
                auto i = static_cast<size_t>(row.Int("state", -1));
                if (i >= ids.size() || !pos || pos->list.size() != 3)
                    continue;
                CityPoint v{int(pos->list[0].integer), int(pos->list[1].integer), int(pos->list[2].integer)};
                if (v.x < 0 || v.y < 0 || v.z < 0 || v.x >= p.size.x || v.y >= p.size.y || v.z >= p.size.z)
                    continue;
                const auto name = palette->list[i].String("Name");
                if (name == "minecraft:structure_void" || name == "minecraft:jigsaw")
                    continue;
                if (name == "minecraft:structure_block") {
                    const auto m = tag ? tag->String("metadata") : "";
                    if (m == "Sentry")
                        cells.push_back({v, 0, Marker::Sentry});
                    if (m == "Chest") {
                        --v.y;
                        cells.push_back({v, 0, Marker::Chest});
                    }
                    if (m == "Elytra")
                        cells.push_back({v, 0, Marker::Frame});
                    continue;
                }
                if (ids[i] || name == "minecraft:air")
                    cells.push_back({v, ids[i]});
            }
        }
    };
    void EndCities::Place(ChunkPos pos, ChunkColumn& column) const {
        const auto& blocks = bedrock::Blocks::Get();
        const uint32_t levelSeed = static_cast<uint32_t>(seed);
        bedrock::MersenneTwister loot(
            bedrock::DecorationSeed(levelSeed, bedrock::LargeFeatureMultipliers(levelSeed), pos.x, pos.z));
        const auto chest = blocks.Id("chest");
        const auto chorus = blocks.Id("chorus_plant"), flower = blocks.Id("chorus_flower");
        std::vector<CityPoint> stairs;
        const auto stair = blocks.Id("purpur_stairs");
        for (int rx = RegionOf(pos.x - reach); rx <= RegionOf(pos.x + reach); ++rx) {
            for (int rz = RegionOf(pos.z - reach); rz <= RegionOf(pos.z + reach); ++rz) {
                auto start = CityCandidate(seed, rx, rz);
                if (std::abs(start.x - pos.x) > reach || std::abs(start.z - pos.z) > reach)
                    continue;
                const auto city = At(start);
                for (const auto& p : *city) {
                    if ((p.low.x >> 4) > pos.x || (p.high.x >> 4) < pos.x || (p.low.z >> 4) > pos.z ||
                        (p.high.z >> 4) < pos.z)
                        continue;
                    const int key = int(std::hash<std::string_view>{}(p.name) & 0x7fffffff);
                    auto model = templates.Get(key, p.rotation, [&] {
                        CityTemplate t;
                        t.Load(dataDir, p);
                        return t;
                    });
                    // Container placement draws first. The markers assign the final loot seeds.
                    const size_t firstExtra = column.generated.size();
                    for (const auto& c : model->cells) {
                        const auto v = p.pos + c.pos.Rotate(p.rotation);
                        if ((v.x >> 4) != pos.x || (v.z >> 4) != pos.z || v.y < 0 || v.y >= 256)
                            continue;
                        if (c.id && blocks.SameKind(c.id, stair))
                            stairs.push_back(v);
                        // Template voids preserve terrain. Chorus cannot grow through a floor
                        // into the room above, even on pieces that preserve other blocks.
                        const auto previous = column.Get(v.x & 15, v.y, v.z & 15);
                        const bool plant =
                            blocks.SameKind(previous, chorus) || blocks.SameKind(previous, flower);
                        if (c.id || ((plant || p.overwrite) && c.marker == Marker::None))
                            column.Set(v.x & 15, v.y, v.z & 15, c.id);
                        if (c.id && (c.id == chest || blocks.Entry(c.id).name == "minecraft:chest"))
                            loot.NextInt();
                        if (c.marker == Marker::Sentry)
                            column.generated.push_back(
                                {GeneratedExtra::Entity, v.x, v.y, v.z, "minecraft:shulker"});
                        if (c.marker == Marker::Chest)
                            column.generated.push_back(
                                {GeneratedExtra::Loot, v.x, v.y, v.z, "chests/end_city_treasure"});
                        if (c.marker == Marker::Frame) {
                            constexpr int facing[] = {3, 4, 2, 5};
                            column.Set(
                                v.x & 15, v.y, v.z & 15,
                                blocks.IdWith("frame", {{"facing_direction", int32_t(facing[p.rotation])}}));
                        }
                    }
                    for (size_t n = firstExtra; n < column.generated.size(); ++n)
                        if (column.generated[n].kind == GeneratedExtra::Loot)
                            column.generated[n].lootSeed = loot.NextInt();
                }
            }
        }
        // Stair corners depend on the blocks left after overlapping pieces have been placed.
        const auto& registry = BlockRegistry::Instance();
        constexpr int dx[] = {1, -1, 0, 0}, dz[] = {0, 0, 1, -1};
        auto direction = [&](uint16_t id) {
            const auto* state = registry.State(id, "weirdo_direction");
            return state ? StateNumber(*state).value_or(-1) : -1;
        };
        for (const auto& pos : stairs) {
            const int x = pos.x & 15, z = pos.z & 15, y = pos.y;
            const auto id = column.Get(x, y, z);
            if (!blocks.SameKind(id, stair))
                continue;
            const auto* half = registry.State(id, "upside_down_bit");
            const int first = direction(id);
            if (!half || first < 0 || first >= 4)
                continue;
            auto facing = [&](int u, int v) {
                if (u < 0 || u > 15 || v < 0 || v > 15)
                    return -1;
                const auto next = column.Get(u, y, v);
                const auto* other = registry.State(next, "upside_down_bit");
                return other && *other == *half ? direction(next) : -1;
            };
            for (int sign : {1, -1}) {
                const int second = facing(x + sign * dx[first], z + sign * dz[first]);
                if (second < 0 || second >= 4 || second / 2 == first / 2)
                    continue;
                if (facing(x - sign * dx[second], z - sign * dz[second]) == first)
                    continue;
                const bool right = dx[first] * dz[second] - dz[first] * dx[second] > 0;
                const std::string corner =
                    std::string(sign == 1 ? "outer_" : "inner_") + (right ? "right" : "left");
                column.Set(x, y, z, blocks.With(id, "minecraft:corner", corner));
                break;
            }
        }
    }
}
