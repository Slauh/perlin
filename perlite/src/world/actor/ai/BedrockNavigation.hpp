#pragma once
#include "world/actor/ai/GroundNavigation.hpp"
#include <cmath>
#include <span>

namespace perlin::server::navigation {
    enum class Travel { Ground, Air, Water };

    template <class CanStand, class CanMove>
    std::vector<Node> FindBedrock(Node start, Node goal, Travel travel, CanStand stand, CanMove move,
                                  int budget = 140) {
        struct Record {
            float cost;
            Node parent;
            bool closed = false;
        };
        struct Entry {
            float key, cost;
            Node node;
            int order;
        };
        auto later = [](const Entry& a, const Entry& b) {
            return a.key != b.key ? a.key > b.key : a.order > b.order;
        };
        auto distance = [](Node a, Node b) {
            const float dx = float(a.x) - float(b.x), dy = float(a.y) - float(b.y),
                        dz = float(a.z) - float(b.z);
            return std::sqrt(dz * dz + (dx * dx + dy * dy));
        };
        constexpr Node offsets[] = {{0, -1, 0},  {0, 1, 0},   {0, 0, -1}, {0, 0, 1}, {-1, 0, 0},
                                    {1, 0, 0},   {-1, 0, -1}, {-1, 0, 1}, {1, 0, 1}, {1, 0, -1},
                                    {0, 1, -1},  {-1, 1, 0},  {0, 1, 1},  {1, 1, 0}, {0, -1, -1},
                                    {-1, -1, 0}, {0, -1, 1},  {1, -1, 0}};
        constexpr int parts[][2] = {{2, 4}, {4, 3}, {3, 5}, {5, 2}, {1, 2}, {1, 4},
                                    {1, 3}, {1, 5}, {0, 2}, {0, 4}, {0, 3}, {0, 5}};
        constexpr std::array<int, 6> airFaces{1, 0, 2, 3, 4, 5};
        constexpr std::array<int, 4> groundFaces{2, 5, 3, 4};
        const bool walking = travel == Travel::Ground;
        const std::span<const int> faces =
            walking ? std::span<const int>(groundFaces) : std::span<const int>(airFaces);
        std::priority_queue<Entry, std::vector<Entry>, decltype(later)> queue(later);
        std::unordered_map<Node, Record, Hash> records;
        if (budget <= 0)
            return {};
        records.reserve(size_t(budget) * 3);
        records.emplace(start, Record{0, start});
        int order = 0;
        Node best = start;
        float remaining = distance(start, goal);
        queue.push({remaining * 1.5f, 0, start, order++});
        while (!queue.empty() && budget > 0) {
            auto current = queue.top();
            queue.pop();
            auto& record = records.at(current.node);
            if (record.closed || record.cost != current.cost)
                continue;
            --budget;
            record.closed = true;
            const auto from = current.node;
            const float h = distance(from, goal);
            if (h < remaining) {
                remaining = h;
                best = from;
            }
            if (from == goal)
                break;
            auto visit = [&](int index) {
                const auto delta = offsets[index];
                constexpr int vertical[] = {0, 1, -1, -2, -3};
                for (int j = 0; j < (walking ? 5 : 1); ++j) {
                    const Node dest{from.x + delta.x, from.y + delta.y + vertical[j], from.z + delta.z};
                    if (!stand(dest) || !move(from, dest))
                        continue;
                    auto candidate = current.cost + distance(from, dest);
                    auto [it, fresh] = records.try_emplace(dest, Record{candidate, from});
                    if (fresh || (!it->second.closed && candidate < it->second.cost)) {
                        it->second = {candidate, from};
                        queue.push({candidate + 1.5f * distance(goal, dest), candidate, dest, order++});
                    }
                    return !walking || dest.y <= from.y;
                }
                return false;
            };
            std::array<bool, 6> pass{};
            for (int face : faces)
                pass[face] = visit(face);
            for (int k = 0; k < (walking ? 4 : 12); ++k) {
                const auto [a, b] = parts[k];
                if (pass[a] && pass[b])
                    visit(k + 6);
            }
        }
        std::vector<Node> route;
        for (auto n = best; n != start; n = records.at(n).parent)
            route.push_back(n);
        std::reverse(route.begin(), route.end());
        return route;
    }
}
