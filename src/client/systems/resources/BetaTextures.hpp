#pragma once
#include "client/systems/resources/JavaPack.hpp"
#include <algorithm>
#include <span>
#include <string_view>
#include <unordered_map>

namespace perlin::betaart {
    struct Sheet {
        std::string_view name;
        std::span<const unsigned char> bytes;
    };
    #include "BetaSheets.inc"

    // The magenta cells in the original atlas were filled by texture effects.
    // Leave those paths to the animated texture provider.
    inline int Tile(std::string_view key, bool item) {
        if (!item && (key.starts_with("wool_colored_") || key.ends_with("_wool"))) {
            auto color = key.starts_with("wool_colored_") ? key.substr(13) : key.substr(0, key.size() - 5);
            if (color == "silver")
                color = "light_gray";
            constexpr std::string_view colors[]{"white", "orange", "magenta", "light_blue", "yellow",
                                                "lime", "pink", "gray", "light_gray", "cyan", "purple",
                                                "blue", "brown", "green", "red", "black"};
            for (int i = 0; i < 16; ++i)
                if (colors[i] == color)
                    return i == 0 ? 64 : 113 + ((15 - i) >> 3) + ((15 - i) & 7) * 16;
        }
        if (!item && key.starts_with("wheat_stage")) {
            key.remove_prefix(11);
            if (key.starts_with('_'))
                key.remove_prefix(1);
            if (key.size() == 1 && key.front() >= '0' && key.front() <= '7')
                return 88 + key.front() - '0';
            return -1;
        }
        static const std::unordered_map<std::string_view, int> blocks{
            {"grass_top",0},{"grass_block_top",0},{"stone",1},{"dirt",2},{"grass_side",3},
            {"grass_side_carried",3},{"grass_block_side",3},{"planks_oak",4},{"oak_planks",4},
            {"stone_slab_side",5},{"stone_slab_top",6},{"brick",7},{"tnt_side",8},{"tnt_top",9},
            {"tnt_bottom",10},{"web",11},{"flower_rose",12},{"flower_poppy",12},{"poppy",12},
            {"flower_dandelion",13},{"dandelion",13},{"sapling_oak",15},{"cobblestone",16},
            {"bedrock",17},{"sand",18},{"gravel",19},{"log_oak",20},{"oak_log",20},
            {"log_oak_top",21},{"log_spruce_top",21},{"log_birch_top",21},{"iron_block",22},
            {"gold_block",23},{"diamond_block",24},{"chest_top",25},{"chest_side",26},
            {"chest_front",27},{"mushroom_red",28},{"mushroom_brown",29},{"gold_ore",32},
            {"iron_ore",33},{"coal_ore",34},{"bookshelf",35},{"cobblestone_mossy",36},
            {"mossy_cobblestone",36},{"obsidian",37},{"grass_side_overlay",38},
            {"grass_block_side_overlay",38},{"tallgrass",39},{"short_grass",39},{"grass",39},
            {"crafting_table_top",43},{"furnace_front_off",44},{"furnace_side",45},
            {"dispenser_front_horizontal",46},{"sponge",48},{"glass",49},{"diamond_ore",50},
            {"redstone_ore",51},{"leaves_oak",52},{"oak_leaves",52},{"leaves_birch",52},
            {"birch_leaves",52},{"leaves_oak_opaque",53},{"leaves_birch_opaque",53},
            {"deadbush",55},{"fern",56},{"crafting_table_side",59},{"crafting_table_front",60},
            {"furnace_front_on",61},{"furnace_top",62},{"sapling_spruce",63},{"wool_colored_white",64},
            {"mob_spawner",65},{"snow",66},{"ice",67},{"grass_side_snowed",68},{"cactus_top",69},
            {"cactus_side",70},{"cactus_bottom",71},{"clay",72},{"reeds",73},{"jukebox_side",74},
            {"noteblock",74},{"jukebox_top",75},{"sapling_birch",79},{"torch_on",80},{"torch",80},
            {"door_wood_upper",81},{"door_iron_upper",82},{"ladder",83},{"trapdoor",84},
            {"farmland_wet",86},{"farmland_dry",87},{"lever",96},{"door_wood_lower",97},
            {"door_iron_lower",98},{"redstone_torch_on",99},{"log_spruce",116},{"spruce_log",116},
            {"log_birch",117},{"birch_log",117},{"pumpkin_top",102},{"netherrack",103},
            {"soul_sand",104},{"glowstone",105},{"piston_top_sticky",106},{"piston_top_normal",107},
            {"piston_side",108},{"piston_bottom",109},{"rail_normal",128},{"redstone_torch_off",115},
            {"pumpkin_side",118},{"pumpkin_face_off",119},{"pumpkin_face_on",120},
            {"lapis_block",144},{"leaves_spruce",132},{"spruce_leaves",132},{"leaves_spruce_opaque",133},
            {"lapis_ore",160},{"sandstone_top",176},{"sandstone_normal",192},{"sandstone_bottom",208},
            {"rail_golden",163},{"rail_golden_powered",179},{"rail_detector",195}
        };
        static const std::unordered_map<std::string_view, int> items{
            {"flint_and_steel",5},{"flint",6},{"coal",7},{"string",8},{"seeds_wheat",9},
            {"apple",10},{"apple_golden",11},{"egg",12},{"sugar",13},{"snowball",14},{"slimeball",30},
            {"bow",21},{"bow_standby",21},{"brick",22},{"iron_ingot",23},{"feather",24},{"wheat",25},
            {"painting",26},{"reeds",27},{"bone",28},{"cake",29},{"arrow",37},{"quiver",38},
            {"gold_ingot",39},{"stick",53},{"bread",41},{"sign",42},{"door_wood",43},{"door_iron",44},
            {"bed",45},{"fishing_rod_uncast",69},{"fishing_rod_cast",85},{"diamond",55},
            {"bowl",71},{"mushroom_stew",72},{"bucket_empty",74},{"bucket_water",75},{"bucket_lava",76},
            {"bucket_milk",77},{"clay_ball",57},{"paper",58},{"book_normal",59},{"book",59},
            {"glowstone_dust",73},{"saddle",104},{"repeater",86},{"porkchop_raw",87},{"porkchop_cooked",88},{"fish_raw",89},
            {"fish_cooked",90},{"leather",103},{"redstone_dust",56},{"gunpowder",40},
            {"shears",93},{"cookie",92},{"boat_oak",136},{"minecart_normal",135}
        };
        if (item) {
            constexpr std::string_view materials[]{"wood","stone","iron","diamond","gold"};
            constexpr std::string_view tools[]{"sword","shovel","pickaxe","axe","hoe"};
            const auto split = key.find('_');
            for (int x = 0; x < 5; ++x)
                if (key.substr(0, split) == materials[x] || (x == 0 && key.starts_with("wooden_")) ||
                    (x == 4 && key.starts_with("golden_")))
                    for (int y = 0; y < 5; ++y)
                        if (key.substr(split + 1) == tools[y])
                            return (4 + y) * 16 + x;
            constexpr std::string_view armor[]{"leather","chainmail","iron","diamond","gold"};
            constexpr std::string_view parts[]{"helmet","chestplate","leggings","boots"};
            for (int x = 0; x < 5; ++x)
                for (int y = 0; y < 4; ++y)
                    if (key.substr(0, split) == armor[x] && key.substr(split + 1) == parts[y])
                        return y * 16 + x;
        }
        const auto& tiles = item ? items : blocks;
        const auto it = tiles.find(key);
        return it == tiles.end() ? -1 : it->second;
    }

    struct Source {
        const Sheet* sheet = nullptr;
        int tile = -1;
    };

    inline Source Find(std::string_view path) {
        if (!path.starts_with("textures/"))
            return {};
        path.remove_prefix(9);
        if (path.ends_with(".png") || path.ends_with(".tga"))
            path.remove_suffix(4);
        const bool item = path.starts_with("items/") || path.starts_with("item/");
        if (item || path.starts_with("blocks/") || path.starts_with("block/")) {
            const int tile = Tile(path.substr(path.rfind('/') + 1), item);
            return tile < 0 ? Source{} : Source{&sheets[item ? 1 : 0], tile};
        }
        for (const auto& sheet : sheets)
            if (path == sheet.name)
                return {&sheet};
        return {};
    }

    inline bool Load(std::string_view path, Texture& terrain, Texture& items, Texture& out) {
        const auto [sheet, tile] = Find(path);
        if (!sheet)
            return false;
        const auto decode = [&](Texture& target) {
            return LoadTextureMemory(sheet->bytes.data(), sheet->bytes.size(), target);
        };
        if (tile >= 0) {
            Texture& atlas = sheet == &sheets[0] ? terrain : items;
            if (atlas.pixels.empty() && !decode(atlas))
                return false;
            const int x = tile % 16, y = tile / 16;
            return javapack::Crop(atlas, {"", x / 16.f, y / 16.f, (x + 1) / 16.f, (y + 1) / 16.f}, out);
        }
        if (!decode(out))
            return false;
        if (sheet->name == "environment/moon_phases") {
            // The sky shader addresses a 4 x 2 atlas even for a fixed full moon.
            Texture atlas;
            atlas.width = out.width * 4;
            atlas.height = out.height * 2;
            atlas.pixels.resize(out.pixels.size() * 8);
            for (int row = 0; row < atlas.height; ++row)
                for (int col = 0; col < 4; ++col)
                    std::copy_n(out.pixels.begin() + (row % out.height) * out.width * 4, out.width * 4,
                                atlas.pixels.begin() + (row * atlas.width + col * out.width) * 4);
            out = std::move(atlas);
        }
        return true;
    }
}
