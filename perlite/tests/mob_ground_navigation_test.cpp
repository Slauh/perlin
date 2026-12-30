#include "world/actor/ai/BedrockNavigation.hpp"
#include "world/actor/ai/GroundNavigation.hpp"
#include <iostream>
using namespace perlin::server::navigation;
int main() {
    // Wall at x=2; the only passable gap is z=3. A hole and lava block a shortcut.
    auto stand = [](Node n) {
        return n.y == 64 && n.x >= 0 && n.x <= 7 && n.z >= 0 && n.z <= 6 && !(n.x == 2 && n.z != 3) &&
               !(n.x == 4 && n.z == 3);
    };
    auto move = [](Node, Node) {
        return true;
    };
    auto path = Find(Node{0, 64, 0}, Node{6, 64, 0}, stand, move);
    if (path.empty() || Distance(path.back(), {6, 64, 0}) > 1)
        return 1;
    Node previous{0, 64, 0};
    bool gap = false;
    for (Node n : path) {
        if (!stand(n) || Distance(previous, n) != 1)
            return 2;
        gap |= n.x == 2 && n.z == 3;
        previous = n;
    }
    if (!gap)
        return 3;
    auto stairs = [](Node n) {
        return n.x >= 0 && n.x <= 5 && n.z == 0 && n.y == 64 + n.x;
    };
    path = Find(Node{0, 64, 0}, Node{5, 69, 0}, stairs, move);
    if (path.empty() || path.back() != Node{5, 69, 0})
        return 4;
    auto isolated = [](Node n) {
        return n == Node{0, 64, 0};
    };
    if (!Find(Node{0, 64, 0}, Node{5, 64, 0}, isolated, move).empty())
        return 5;
    auto flat = [](Node n) {
        return n.y == 64;
    };
    auto blocked = [](Node n) {
        return n == Node{0, 64, 0} || n == Node{1, 64, 1};
    };
    if (!FindBedrock({0, 64, 0}, {1, 64, 1}, Travel::Ground, blocked, move).empty())
        return 6;
    path = FindBedrock({0, 64, 0}, {5, 64, 5}, Travel::Ground, flat, move);
    if (path.size() != 5 || path.back() != Node{5, 64, 5})
        return 7;
    for (auto mode : {Travel::Air, Travel::Water}) {
        path = FindBedrock(
            {0, 64, 0}, {0, 70, 0}, mode,
            [](Node) {
                return true;
            },
            move);
        if (path.size() != 6 || path.back() != Node{0, 70, 0})
            return 8;
    }
    for (auto travel : {Travel::Air, Travel::Water}) {
        const auto open = [](Node) { return true; };
        for (int dy : {-1, 1}) {
            const Node target{1, 64 + dy, 0};
            path = FindBedrock({0, 64, 0}, target, travel, open, move);
            if (path.size() != 1 || path.back() != target)
                return 9;
            path = FindBedrock({0, 64, 0}, target, travel,
                               [dy](Node n) { return n != Node{0, 64 + dy, 0}; }, move);
            if (path.size() != 2 || path.back() != target)
                return 10;
        }
    }
    std::cout << "Ground navigation: wall, gap, stairs, unreachable target passed\n";
    return 0;
}
