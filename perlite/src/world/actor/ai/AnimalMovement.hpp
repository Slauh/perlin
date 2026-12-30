#pragma once
#include <algorithm>
#include <string_view>

namespace perlin::server::actor {
    struct AnimalMovement {
        std::string_view id;
        double radius = 10, food = 1, parent = 1, mate = 1;
    };

    constexpr AnimalMovement MovementFor(std::string_view id) {
        constexpr AnimalMovement table[] = {
#include "AnimalMovement.inc"
        };
        const auto row = std::ranges::lower_bound(table, id, {}, &AnimalMovement::id);
        return row != std::end(table) && row->id == id ? *row : AnimalMovement{};
    }
}
