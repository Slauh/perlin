#pragma once

#include <array>
#include <cstdint>

namespace perlin::server::beta {
    enum class SupportCell : uint8_t { Empty, Leaf, Wood, Unloaded };
    enum class LeafState { Supported, Unsupported, Deferred };

    // A path of at most four face neighbours must end in wood. The queue only
    // needs to hold the 63 cells within Manhattan distance three of the origin.
    template <class Read> LeafState CheckLeaf(Read read) {
        struct Node {
            int x, y, z, distance;
        };
        constexpr int directions[][3]{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        std::array<bool, 729> visited{};
        std::array<Node, 63> queue;
        queue[0] = {0, 0, 0, 0};
        visited[364] = true;
        bool incomplete = false;
        for (int i = 0, end = 1; i < end; ++i) {
            const auto [x, y, z, distance] = queue[i];
            for (const auto& dir : directions) {
                const int a = x + dir[0], b = y + dir[1], c = z + dir[2];
                auto& seen = visited[364 + 81 * a + 9 * b + c];
                if (seen)
                    continue;
                seen = true;
                const auto cell = read(a, b, c);
                if (cell == SupportCell::Wood)
                    return LeafState::Supported;
                if (cell == SupportCell::Unloaded)
                    incomplete = true;
                if (cell == SupportCell::Leaf && distance < 3)
                    queue[end++] = {a, b, c, distance + 1};
            }
        }
        return incomplete ? LeafState::Deferred : LeafState::Unsupported;
    }
}
