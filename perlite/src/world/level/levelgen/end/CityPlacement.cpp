#include "world/level/levelgen/bedrock/Random.hpp"
#include "world/level/levelgen/end/EndCity.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include "world/level/block/Blocks.hpp"
#include "util/FileIo.hpp"
#include "util/Nbt.hpp"
#include <miniz.h>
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
                return blocks.IdWith(name, {{"facing_direction", int32_t(f == "up"     ? 1
                                                                         : f == "down" ? 0
                                                                                       : dir[face])}});
            }
            return blocks.Id(name);
        }
        bool ReadTemplate(const std::filesystem::path& path, nbt::Value& root) {
            std::error_code ec;
            if (std::filesystem::file_size(path, ec) > 1048576 || ec)
                return false;
            std::vector<uint8_t> input;
            if (!file::ReadBytes(path, input) || input.size() < 18)
                return false;
            if (input[0] != 31 || input[1] != 139)
                return nbt::Read(input, nbt::Encoding::BigEndian, root);
            if (input[2] != 8 || (input[3] & ~uint8_t(25)))
                return false;
            size_t at = 10;
            for (int flag : {8, 16})
                if (input[3] & flag) {
                    while (at < input.size() && input[at])
                        ++at;
                    ++at;
                }
            if (at >= input.size() - 8)
                return false;
            std::vector<uint8_t> decoded(2097152);
            const auto n = tinfl_decompress_mem_to_mem(decoded.data(), decoded.size(), input.data() + at,
                                                       input.size() - 8 - at, 0);
            if (n > decoded.size())
                return false;
            decoded.resize(n);
            return nbt::Read(decoded, nbt::Encoding::BigEndian, root);
        }
    }
    struct CityTemplate {
        std::vector<Cell> cells;
        void Load(const std::string& dir, const CityPiece& p) {
            nbt::Value root;
            auto fileName = std::string(p.name) + ".nbt";
            auto base = std::filesystem::path(dir);
            if (!ReadTemplate(base / "structures" / "endcity" / fileName, root) &&
                !ReadTemplate(base / "vanilla" / "structures" / "endcity" / fileName, root))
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
        void Build(const CityPiece& p) {
            const auto& b = bedrock::Blocks::Get();
            const auto tile = b.Id("purpur_block"), brick = b.Id("end_bricks"),
                       glass = b.Id("magenta_stained_glass"), rod = b.Id("end_rod");
            const int w = p.size.x, d = p.size.z, h = p.size.y;
            const bool bridge = p.name.starts_with("bridge"), ship = p.name == "ship",
                       roof = p.name.ends_with("roof") || p.name.ends_with("top");
            for (int z = 0; z < d; ++z) {
                const int floor = bridge && p.name.ends_with("stairs") ? (d - z - 1) * 4 / d : 0;
                const int inset = ship ? std::max(0, 5 - std::min(z, d - 1 - z)) : 0;
                for (int x = inset; x < w - inset; ++x) {
                    const bool edge = x == inset || x == w - inset - 1;
                    const bool wall = edge || z == 0 || z == d - 1;
                    if (!bridge && !ship && !roof && !wall && x == w / 2 && z == d / 2)
                        continue;
                    cells.push_back({{x, floor, z}, tile});
                    if (bridge || ship) {
                        if (edge)
                            cells.push_back({{x, floor + 1, z}, tile});
                        if (edge && z % 4 == 0)
                            cells.push_back({{x, floor + 2, z}, rod});
                    } else if (wall) {
                        for (int y = 1; y < h; ++y) {
                            const int u = edge ? z : x;
                            if (std::abs(u - w / 2) <= 1 && y <= 3 && !roof)
                                continue;
                            cells.push_back({{x, y, z},
                                             roof || u == 0 || u == w - 1 ? tile
                                             : y % 4 == 2                 ? glass
                                                                          : brick});
                        }
                    } else if (!roof && x == w / 2 - 1 && z == d / 2) {
                        for (int y = 1; y < h; ++y)
                            cells.push_back(
                                {{x, y, z}, b.IdWith("ladder", {{"facing_direction", int32_t{5}}})});
                    }
                }
            }
            if (ship || p.name == "third_floor_c" || p.name == "fat_tower_top") {
                cells.push_back({{w / 2 + 1, 1, d / 2}, b.Id("chest"), Marker::Chest});
                cells.push_back({{w / 2 - 2, 1, d / 2}, 0, Marker::Sentry});
            }
            if (ship) {
                for (int y = 1; y < h; ++y)
                    cells.push_back({{w / 2, y, d / 2}, tile});
                for (int x = 1; x < w - 1; ++x)
                    cells.push_back({{x, h - 4, d / 2}, tile});
                cells.push_back({{w / 2, 1, 3}, 0, Marker::Frame});
            }
        }
    };
    void EndCities::Place(ChunkPos pos, ChunkColumn& column) const {
        const auto& blocks = bedrock::Blocks::Get();
        const uint32_t levelSeed = static_cast<uint32_t>(seed);
        bedrock::MersenneTwister loot(
            bedrock::DecorationSeed(levelSeed, bedrock::LargeFeatureMultipliers(levelSeed), pos.x, pos.z));
        const auto chest = blocks.Id("chest");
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
                        if (t.cells.empty())
                            t.Build(p);
                        return t;
                    });
                    // Container placement draws first. The markers assign the final loot seeds.
                    const size_t firstExtra = column.generated.size();
                    for (const auto& c : model->cells) {
                        const auto v = p.pos + c.pos.Rotate(p.rotation);
                        if ((v.x >> 4) != pos.x || (v.z >> 4) != pos.z || v.y < 0 || v.y >= 256)
                            continue;
                        if (c.id || (p.overwrite && c.marker == Marker::None))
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
    }
}
