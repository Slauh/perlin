#pragma once

#include <string_view>

namespace perlin::server {
    // Keep the wire IDs available when reading existing worlds, but do not offer
    // Education content in normal play. Add-ons own their own namespaces.
    constexpr bool EducationItem(std::string_view name) {
        if (name.starts_with("minecraft:"))
            name.remove_prefix(10);
        if (name.contains(':'))
            return false;
        if (name.starts_with("element_") || name.starts_with("colored_torch_") ||
            (name.starts_with("hard_") && (name.ends_with("glass") || name.ends_with("glass_pane"))))
            return true;
        constexpr std::string_view names[] = {
            "agent_spawn_egg", "allow", "balloon", "bleach", "board", "border_block", "camera",
            "chalkboard", "chemical_heat", "chemistry_table", "compound", "compound_creator", "deny", "glow_stick",
            "heat_block", "ice_bomb", "item.camera", "lab_table", "material_reducer", "medicine",
            "npc_spawn_egg", "photo_item", "portfolio", "rapid_fertilizer", "sparkler", "super_fertilizer",
            "underwater_tnt", "underwater_torch"};
        for (auto id : names)
            if (name == id)
                return true;
        return false;
    }
}
