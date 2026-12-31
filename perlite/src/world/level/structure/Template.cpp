#include "world/level/structure/kinds/BastionLayout.hpp"
#include "world/level/structure/kinds/Kinds.hpp"
#include "world/level/levelgen/StructureFile.hpp"
#include "world/level/levelgen/GeneratorBiomes.hpp"
#include <algorithm>
#include <array>

namespace perlin::server::structure {
    void Blueprint::Loot(int x, int y, int z, std::string_view table) {
        if (!Contains(x, y, z) || table.empty())
            return;
        for (auto& c : chests)
            if (c.x == x && c.y == y && c.z == z) {
                c.text = table;
                return;
            }
        chests.push_back({x, y, z, std::string(table)});
    }

    namespace {
        std::string Local(std::string name) {
            if (name.starts_with("minecraft:"))
                name.erase(0, 10);
            return name;
        }

        std::string State(const nbt::Value& entry) {
            auto name = Local(entry.String("Name"));
            const auto* p = entry.Find("Properties");
            const auto prop = [&](const char* key, const char* fallback = "") {
                return p ? p->String(key, fallback) : std::string(fallback);
            };
            const auto face = prop("facing");
            const int dir = face == "east" ? 1 : face == "south" ? 2 : face == "west" ? 3 : 0;
            if (name == "structure_block" || name == "structure_void" || name == "jigsaw")
                return {};
            if (name == "snow") return "snow_layer";
            if (name == "snow_block") return "snow";
            if (name == "grass") return "short_grass";
            if (name == "farmland")
                return "farmland[moisturized_amount=" + prop("moisture", "0") + "]";
            if (name == "beetroots")
                return "beetroot[growth=" + std::string(prop("age") == "3" ? "7" : prop("age", "0")) + "]";
            if (name == "wheat" || name == "potatoes" || name == "carrots" ||
                name == "pumpkin_stem" || name == "melon_stem")
                return name + "[growth=" + prop("age", "0") + "]";
            if (name == "composter")
                return "composter[composter_fill_level=" + prop("level", "0") + "]";
            if (name == "dirt_path") return "grass_path";
            if (name == "stonebrick") return prop("variant", "stonebrick") == "stonebrick" ? "stone_bricks" : prop("variant");
            if (name == "planks") return prop("variant", "oak") + "_planks";
            if (name == "fence") return "oak_fence";
            if (name == "wall_torch" || name == "soul_wall_torch" || name == "redstone_wall_torch") {
                constexpr const char* behind[] = {"south", "west", "north", "east"};
                name.erase(name.find("wall_"), 5);
                return name + "[torch_facing_direction=" + behind[dir] + "]";
            }
            if (name == "torch" || name == "soul_torch" || name == "redstone_torch")
                return name + "[torch_facing_direction=top]";
            if (name == "oak_door") name = "wooden_door";
            if (name == "oak_trapdoor") name = "trapdoor";
            if (name == "wooden_slab" || name == "double_wooden_slab")
                name = prop("variant", "oak") + (name == "wooden_slab" ? "_slab" : "_double_slab");
            if (name.ends_with("_log") || name.ends_with("_wood") || name == "bone_block")
                return name + "[pillar_axis=" + prop("axis", "y") + "]";
            if (name.ends_with("_stairs")) {
                constexpr int stairs[] = {3, 0, 2, 1};
                return name + "[weirdo_direction=" + std::to_string(stairs[dir]) +
                    ",upside_down_bit=" + (prop("half") == "top" ? "true]" : "false]");
            }
            if (name.ends_with("_slab"))
                return name + "[minecraft:vertical_half=" + (prop("half") == "top" ? "top]" : "bottom]");
            if (name == "ladder" || name == "barrel" || name == "wall_sign") {
                constexpr int f[] = {2, 5, 3, 4};
                return name + "[facing_direction=" + std::to_string(face == "up" ? 1 : face == "down" ? 0 : f[dir]) + "]";
            }
            if (name.ends_with("_bed") && name != "straw_bed")
                return "bed[direction=" + std::to_string((dir + 2) % 4) +
                    ",head_piece_bit=" + (prop("part") == "head" ? "true]" : "false]");
            if (name.ends_with("_door"))
                return name + "[minecraft:cardinal_direction=" + face +
                    ",upper_block_bit=" + (prop("half") == "upper" ? "true" : "false") +
                    ",door_hinge_bit=" + (prop("hinge") == "right" ? "true]" : "false]");
            if (!face.empty())
                return name + "[minecraft:cardinal_direction=" + face + "]";
            return name;
        }
    }

    std::shared_ptr<Blueprint> ReadPiece(const WorldProbe& world, const std::string& path, bool carve) {
        return ConnectedModel(world, path, carve, nullptr);
    }

    std::shared_ptr<Blueprint> ConnectedModel(const WorldProbe& world, const std::string& path,
                                               bool carve, std::vector<Joint>* joints, std::vector<Brick>* bricks) {
        nbt::Value root;
        if (!world.bedrockProfile || !LoadStructure(world.dataDir, path + ".nbt", root))
            return {};
        const auto size = root.Find("size"), rows = root.Find("blocks");
        auto palette = root.Find("palette");
        if (!palette)
            if (auto choices = root.Find("palettes"); choices && !choices->list.empty())
                palette = &choices->list.front();
        if (!size || size->list.size() != 3 || !rows || !palette || palette->list.empty() ||
            palette->list.size() > 255)
            return {};
        for (const auto& dim : size->list)
            if (dim.integer < 1 || dim.integer > 128)
                return {};
        auto b = std::make_shared<Blueprint>(path, int(size->list[0].integer),
            int(size->list[1].integer), int(size->list[2].integer));
        std::vector<std::string> states;
        for (const auto& block : palette->list)
            states.push_back(State(block));
        for (const auto& row : rows->list) {
            const auto pos = row.Find("pos"), tag = row.Find("nbt");
            const auto index = size_t(row.Int("state", -1));
            if (!pos || pos->list.size() != 3 || index >= states.size())
                return {};
            const int x = int(pos->list[0].integer), y = int(pos->list[1].integer), z = int(pos->list[2].integer);
            if (joints && tag && (tag->Find("pool") || tag->Find("target_pool"))) {
                const auto* props = palette->list[index].Find("Properties");
                if (props) {
                    const auto axis = props->Find("orientation") ? props->String("orientation") : props->String("facing");
                    const auto face = axis.substr(0, axis.find('_'));
                    const int dir = face == "north" ? 0 : face == "east" ? 1 : face == "south" ? 2 :
                                    face == "west" ? 3 : face == "up" ? 4 : 5;
                    joints->push_back({x, y, z, dir, Local(tag->String(tag->Find("name") ? "name" : "attachement_type")),
                                       Local(tag->String("target")), Local(tag->String(tag->Find("pool") ? "pool" : "target_pool"))});
                }
            }
            auto state = states[index];
            if (state.starts_with("bed[")) {
                constexpr std::string_view colors[] = {
                    "white_bed", "orange_bed", "magenta_bed", "light_blue_bed", "yellow_bed", "lime_bed",
                    "pink_bed", "gray_bed", "light_gray_bed", "cyan_bed", "purple_bed", "blue_bed",
                    "brown_bed", "green_bed", "red_bed", "black_bed"};
                const auto id = Local(palette->list[index].String("Name"));
                const auto color = std::ranges::find(colors, id);
                if (color != std::end(colors))
                    b->MarkBed(x, y, z, static_cast<uint8_t>(color - colors));
            }
            if (bricks && (state == "polished_blackstone_bricks" || state == "chiseled_polished_blackstone"))
                bricks->push_back({x, y, z, state == "chiseled_polished_blackstone"});
            if (tag && state.empty()) {
                state = Local(tag->String("final_state"));
                if (auto bracket = state.find("_stairs["); bracket != std::string::npos) {
                    const int facing = state.find("facing=east") != std::string::npos ? 0 :
                                       state.find("facing=west") != std::string::npos ? 1 :
                                       state.find("facing=south") != std::string::npos ? 2 : 3;
                    const bool top = state.find("half=top") != std::string::npos;
                    state.resize(bracket + 7);
                    state += "[weirdo_direction=" + std::to_string(facing) +
                             ",upside_down_bit=" + (top ? "true]" : "false]");
                }
            }
            if (!state.empty() && state != "structure_void" && (carve || state != "air"))
                b->Set(x, y, z, state);
            if (!tag)
                continue;
            auto loot = Local(tag->String("LootTable"));
            if (!loot.empty())
                b->Loot(x, y, z, loot);
            const auto marker = tag->String("metadata");
            if (marker == "Villager" || marker.starts_with("minecraft:villager_v2"))
                b->Mob(x, y, z, "minecraft:villager_v2");
            if (path.starts_with("village/")) {
                for (std::string_view id : {"minecraft:iron_golem", "minecraft:cat", "minecraft:cow",
                                            "minecraft:horse", "minecraft:pig", "minecraft:sheep"})
                    if (marker == id || (marker.starts_with(id) && marker[id.size()] == ':'))
                        b->Mob(x, y, z, id);
            }
            if (marker == "Zombie Villager") b->Mob(x, y, z, "minecraft:zombie_villager_v2");
            if (marker == "cage") b->Mob(x, y, z, "minecraft:iron_golem");
            if (marker == "Group of Allays") b->Mob(x, y, z, "minecraft:allay");
            if (marker == "topChest") b->Loot(x, y - 1, z, "chests/pillager_outpost");
            if (marker == "pillager" || marker == "captain") b->Mob(x, y, z, "minecraft:pillager");
            if (marker == "supplyChest") b->Loot(x, y - 1, z, "chests/shipwrecksupply");
            if (marker == "mapChest") b->Loot(x, y - 1, z, "chests/shipwreck");
            if (marker == "treasureChest") b->Loot(x, y - 1, z, "chests/shipwrecktreasure");
            if (marker == "chest" && path.starts_with("igloo/")) b->Loot(x, y - 1, z, "chests/igloo_chest");
        }
        return b;
    }

    bool PlaceModel(Start& start, const std::string& path, int x, int y, int z, int turn,
                    bool mirror, bool carve) {
        auto b = ReadPiece(start.world, path, carve);
        if (!b || y < start.world.minY || y + b->sizeY - 1 > start.world.maxY)
            return false;
        const auto [dx, dz] = Turned(turn, b->sizeX / 2, (mirror ? -1 : 1) * (b->sizeZ / 2));
        start.Add(std::move(b), turn, x - dx, y, z - dz, mirror);
        return true;
    }

    void BuildCamp(Start& s) {
        const int x = s.CenterX(), z = s.CenterZ(), y = s.world.ground(x, z);
        const auto index = size_t(s.world.biome(x, y, z));
        if (index >= kGeneratorBiomes.size())
            return;
        const std::string biome(kGeneratorBiomes[index].name);
        constexpr std::string_view allowed[] = {"bamboo_jungle", "birch_forest", "cherry_grove",
            "dappled_forest", "flower_forest", "forest", "meadow", "old_growth_birch_forest",
            "old_growth_pine_taiga", "old_growth_spruce_taiga", "pale_garden", "savanna",
            "snowy_taiga", "sparse_jungle", "swamp", "taiga", "windswept_forest", "wooded_badlands"};
        if (std::ranges::find(allowed, biome) == std::end(allowed))
            return;
        const int turn = s.random.NextInt(4);
        if (!PlaceModel(s, "abandoned_camp/tent/" + biome + "/tent_" + biome + "_" +
            std::to_string(1 + s.random.NextInt(10)), x, y - 1, z, turn))
            return;
        const auto [dx, dz] = Turned(turn, 0, 9);
        const int floor = s.world.ground(x + dx, z + dz);
        if (std::abs(floor - y) <= 3)
            PlaceModel(s, "abandoned_camp/camp/" + biome + "/campsite_" + biome + "_" +
                std::to_string(1 + s.random.NextInt(4)), x + dx, floor - 1, z + dz, turn);
    }
}
