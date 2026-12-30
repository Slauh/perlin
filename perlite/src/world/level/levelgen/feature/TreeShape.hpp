#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <vector>

namespace perlin::server::bedrock {
    struct TreeShape {
        struct Cell {
            int x, y, z;
        };
        std::vector<Cell> logs, leaves;
        int width = 1;
        int top = 0;

        static constexpr bool needsSquare(std::string_view wood) {
            return wood == "dark_oak" || wood == "pale_oak";
        }

        template<class Matches>
        static bool square(Matches matches, int& x, int& z) {
            for (int dx : {0, -1})
                for (int dz : {0, -1})
                    if (matches(dx, dz) && matches(dx + 1, dz) && matches(dx, dz + 1) &&
                        matches(dx + 1, dz + 1)) {
                        x = dx;
                        z = dz;
                        return true;
                    }
            return false;
        }

        template<class Soil, class Clear>
        bool fits(Soil soil, Clear clear) const {
            for (int x = 0; x < width; ++x)
                for (int z = 0; z < width; ++z)
                    if (!soil(x, z))
                        return false;
            for (auto [x, y, z] : logs)
                if (!clear(x, y, z))
                    return false;
            for (int y = 1; y <= top + 1; ++y) {
                const int r = y >= top - 1 ? 2 : 1;
                for (int x = -r; x < width + r; ++x)
                    for (int z = -r; z < width + r; ++z)
                        if (!clear(x, y, z))
                            return false;
            }
            return true;
        }

        template<class Draw>
        static TreeShape make(std::string_view wood, int height, bool mega, Draw draw) {
            TreeShape shape;
            shape.width = mega ? 2 : 1;
            shape.top = height;
            shape.logs.reserve(height * shape.width * shape.width + 12);
            shape.leaves.reserve(mega ? 320 : 112);
            const auto crown = [&](int x, int y, int z, int radius, int width, bool vary) {
                for (int i = -radius; i < radius + width; ++i)
                    for (int j = -radius; j < radius + width; ++j) {
                        const int dx = std::max(-i, i - width + 1), dz = std::max(-j, j - width + 1);
                        if (radius && dx == radius && dz == radius && (!vary || draw(2)))
                            continue;
                        if (dx + dz > 4)
                            continue;
                        shape.leaves.push_back({x + i, y, z + j});
                    }
            };
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < shape.width; ++x)
                    for (int z = 0; z < shape.width; ++z)
                        shape.logs.push_back({x, y, z});
            if (wood == "spruce") {
                const int lower = mega ? height / 3 : 2 + draw(2);
                int radius = 0, limit = 1, reset = 0;
                for (int y = height; y >= lower; --y) {
                    crown(0, y, 0, radius, shape.width, false);
                    if (radius == limit) {
                        radius = reset;
                        reset = 1;
                        limit = std::min(limit + 1, mega ? 3 : 2);
                    } else {
                        ++radius;
                    }
                }
            } else if (wood == "acacia" || wood == "cherry") {
                const int dir = draw(4);
                const int dx = (dir == 0) - (dir == 1), dz = (dir == 2) - (dir == 3);
                for (int side : {-1, 1}) {
                    const int y = height - (side < 0 ? 2 : 1);
                    const int span = side < 0 ? 2 : 3;
                    for (int k = 1; k <= span; ++k) {
                        const int ly = y - (k < span);
                        shape.logs.push_back({side * k * dx, ly, side * k * dz});
                        if (k == span)
                            shape.logs.push_back({side * k * dx, ly - 1, side * k * dz});
                    }
                    const int x = side * span * dx, z = side * span * dz;
                    if (wood == "cherry")
                        crown(x, y - 1, z, 2, 1, true);
                    crown(x, y, z, 2, 1, false);
                    crown(x, y + 1, z, 1, 1, wood == "cherry");
                }
                crown(0, height, 0, 1, 1, false);
            } else if (mega) {
                crown(0, height - 3, 0, 2, 2, true);
                crown(0, height - 2, 0, 3, 2, false);
                crown(0, height - 1, 0, 3, 2, false);
                crown(0, height, 0, 2, 2, false);
            } else {
                for (int y = height - 3; y <= height; ++y)
                    crown(0, y, 0, y < height - 1 ? 2 : 1, 1, y != height);
            }
            return shape;
        }
    };
}
