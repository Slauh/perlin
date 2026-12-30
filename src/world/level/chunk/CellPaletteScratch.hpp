#pragma once
#include <cstdint>
#include <vector>

namespace perlin::detail {
    // Section packing and wire encoding are synchronous. Each clears its
    // touched slots before publishing the palette or calling other code.
    inline int16_t* CellPaletteScratch() {
        static thread_local std::vector<int16_t> slots(65536, -1);
        return slots.data();
    }
}
