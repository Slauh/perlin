#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>

namespace perlin::server::lighting {
    struct Cell {
        int emission;
        bool transparent;
    };

    // Search backwards along the shortest transparent paths. The caller specifies
    // the lowest useful level so that growth checks never visit a full light volume.
    template<int Minimum, class Sample, class Sky>
    int brightest(Sample sample, Sky sky) {
        static_assert(Minimum >= 1 && Minimum <= 15);
        constexpr int r = 15 - Minimum, side = 2 * r + 1;
        constexpr int volume = (4 * r * r * r + 6 * r * r + 8 * r + 3) / 3;
        struct Node { int8_t x, y, z, distance; };
        std::array<Node, volume> queue;
        std::bitset<side * side * side> seen;
        seen.set(seen.size() / 2);
        queue[0] = {};
        int count = 1, best = 0;
        for (int i = 0; i < count; ++i) {
            const auto [x, y, z, distance] = queue[i];
            if (best >= 15 - distance)
                break;
            const auto cell = sample(x, y, z);
            best = std::max(best, cell.emission - distance);
            if (distance && !cell.transparent)
                continue;
            const int needed = std::max(Minimum, best + 1) + distance;
            if (needed <= 15)
                best = std::max(best, sky(x, y, z, needed) - distance);
            if (distance == r || best >= 15 - distance)
                continue;
            auto visit = [&](int a, int b, int c) {
                const auto index = size_t(((a + r) * side + b + r) * side + c + r);
                if (!seen[index]) {
                    seen.set(index);
                    queue[count++] = {int8_t(a), int8_t(b), int8_t(c), int8_t(distance + 1)};
                }
            };
            visit(x + 1, y, z);
            visit(x - 1, y, z);
            visit(x, y + 1, z);
            visit(x, y - 1, z);
            visit(x, y, z + 1);
            visit(x, y, z - 1);
        }
        return best >= Minimum ? best : 0;
    }
}
