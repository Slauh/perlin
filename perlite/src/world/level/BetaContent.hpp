#pragma once
#include <algorithm>
#include <iterator>
#include <string_view>

namespace perlin::beta_content {
    constexpr std::string_view Vanilla(std::string_view name) {
        if (name.starts_with("minecraft:"))
            name.remove_prefix(10);
        return name;
    }

    constexpr bool Entity(std::string_view name) {
        constexpr std::string_view names[]{
            "chicken", "cow", "pig", "sheep", "squid", "wolf", "creeper", "ghast", "skeleton",
            "slime", "spider", "zombie", "zombie_pigman", "giant", "tnt", "arrow", "snowball",
            "egg", "fireball", "boat", "minecart", "chest_minecart", "furnace_minecart",
            "painting", "fishing_hook", "lightning_bolt", "falling_block", "item"};
        return std::ranges::find(names, Vanilla(name)) != std::end(names);
    }

    // Use names on the Bedrock transport. Its runtime IDs depend on the registry.
    constexpr bool Item(std::string_view name, int meta = 0) {
        name = Vanilla(name);
        if (name == "bed")
            return meta == 14;
        if (name == "piston" || name == "sticky_piston")
            return meta == 0 || meta == 1;
        if (name == "wool" || name == "dye")
            return meta >= 0 && meta < 16;
        if (name == "log" || name == "leaves" || name == "sapling")
            return meta >= 0 && meta <= 2;
        if (name == "coal")
            return meta == 0 || meta == 1;
        if (meta != 0)
            return false;
        constexpr std::string_view names[]{
            "stone", "grass_block", "grass", "dirt", "cobblestone", "oak_planks", "planks",
            "oak_sapling", "spruce_sapling", "birch_sapling", "bedrock", "sand", "gravel",
            "gold_ore", "iron_ore", "coal_ore", "oak_log", "spruce_log", "birch_log",
            "oak_leaves", "spruce_leaves", "birch_leaves", "sponge", "glass", "lapis_ore",
            "lapis_block", "dispenser", "sandstone", "noteblock", "note_block", "red_bed",
            "golden_rail", "powered_rail", "detector_rail", "web", "cobweb", "short_grass",
            "fern", "deadbush", "dead_bush", "dandelion", "poppy", "rose", "brown_mushroom",
            "red_mushroom", "gold_block", "iron_block", "smooth_stone_slab", "sandstone_slab",
            "oak_slab", "cobblestone_slab", "brick_block", "bricks", "tnt", "bookshelf",
            "mossy_cobblestone", "obsidian", "torch", "mob_spawner", "spawner", "oak_stairs",
            "chest", "diamond_ore", "diamond_block", "crafting_table", "furnace", "ladder",
            "rail", "stone_stairs", "cobblestone_stairs", "lever", "stone_pressure_plate",
            "wooden_pressure_plate", "oak_pressure_plate", "redstone_ore", "redstone_torch",
            "stone_button", "snow_layer", "ice", "snow", "snow_block", "cactus", "clay",
            "jukebox", "oak_fence", "fence", "pumpkin", "netherrack", "soul_sand", "glowstone",
            "lit_pumpkin", "jack_o_lantern", "trapdoor", "oak_trapdoor", "flint_and_steel",
            "apple", "bow", "arrow", "charcoal", "diamond", "iron_ingot", "gold_ingot", "stick",
            "bowl", "mushroom_stew", "string", "feather", "gunpowder", "wheat_seeds", "wheat",
            "bread", "flint", "porkchop", "cooked_porkchop", "painting", "golden_apple", "sign",
            "oak_sign", "wooden_door", "oak_door", "bucket", "water_bucket", "lava_bucket",
            "minecart", "saddle", "iron_door", "redstone", "snowball", "oak_boat", "boat",
            "leather", "milk_bucket", "brick", "clay_ball", "sugar_cane", "reeds", "paper",
            "book", "slime_ball", "chest_minecart", "furnace_minecart", "egg", "compass",
            "fishing_rod", "clock", "glowstone_dust", "cod", "cooked_cod", "fish", "cooked_fish",
            "bone", "sugar", "cake", "repeater", "cookie", "empty_map", "filled_map", "shears",
            "music_disc_13", "music_disc_cat", "ink_sac", "lapis_lazuli", "cocoa_beans", "bone_meal"};
        if (std::ranges::find(names, name) != std::end(names))
            return true;
        const auto split = name.rfind('_');
        if (split == name.npos)
            return false;
        const auto material = name.substr(0, split), kind = name.substr(split + 1);
        const bool metal = material == "iron" || material == "golden" || material == "diamond";
        if (kind == "sword" || kind == "axe" || kind == "pickaxe" || kind == "shovel" || kind == "hoe")
            return metal || material == "wooden" || material == "stone";
        if (kind == "helmet" || kind == "chestplate" || kind == "leggings" || kind == "boots")
            return metal || material == "leather" || material == "chainmail";
        constexpr std::string_view colors[]{"white", "orange", "magenta", "light_blue", "yellow", "lime",
                                            "pink", "gray", "light_gray", "cyan", "purple", "blue",
                                            "brown", "green", "red", "black"};
        if (kind == "dye" && (material == "white" || material == "black" ||
                              material == "blue" || material == "brown"))
            return false;
        return (kind == "wool" || kind == "dye") && std::ranges::find(colors, material) != std::end(colors);
    }

    constexpr bool Block(std::string_view name) {
        name = Vanilla(name);
        constexpr std::string_view states[]{
            "air", "water", "flowing_water", "lava", "flowing_lava", "fire", "portal", "farmland",
            "lit_furnace", "redstone_wire", "unlit_redstone_torch", "lit_redstone_ore", "standing_sign",
            "wall_sign", "unpowered_repeater", "powered_repeater", "bed", "double_stone_block_slab"};
        return Item(name) || std::ranges::find(states, name) != std::end(states);
    }
}
