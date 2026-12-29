#pragma once
#include <cstdint>
namespace perlin::server {
    struct GeneratedFluidTick {
        uint16_t block;
        int16_t y;
        uint8_t x, z;
        bool operator==(const GeneratedFluidTick&) const = default;
    };
}
