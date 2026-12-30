#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

// The outline around the shape an actor covers on the screen, made from its posed quads.
namespace perlin::entity {
    class ActorOutline {
    public:
        // Corners on the plane one unit before the camera.
        using Quad = std::array<glm::vec2, 4>;
        struct Run {
            float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        };

        void Clear() {
            quads.clear();
        }
        void Add(const Quad& quad) {
            quads.push_back(quad);
        }
        bool Empty() const {
            return quads.empty();
        }

        // `pixel` is the size of a pixel and `width` that of the outline, both on the same plane.
        std::vector<Run> Trace(float pixel, float width) {
            std::vector<Run> runs;
            if (quads.empty() || !(pixel > 0.0f) || !(width > 0.0f))
                return runs;
            glm::vec2 lo = quads.front()[0], hi = lo;
            for (const Quad& quad : quads)
                for (const glm::vec2& at : quad) {
                    lo = glm::min(lo, at);
                    hi = glm::max(hi, at);
                }
            // The camera can stand in an actor. The outline is then out of the picture.
            constexpr float kWidest = 8.0f;
            lo = glm::max(lo, glm::vec2(-kWidest));
            hi = glm::min(hi, glm::vec2(kWidest));
            if (lo.x >= hi.x || lo.y >= hi.y)
                return runs;
            const glm::vec2 size = hi - lo;
            const float cell = std::max(pixel, std::max(size.x, size.y) / kMostCells);
            const float reach = std::max(1.0f, width / cell);
            const int border = static_cast<int>(std::ceil(reach)) + 1;
            columns = static_cast<int>(std::ceil(size.x / cell)) + 2 * border;
            rows = static_cast<int>(std::ceil(size.y / cell)) + 2 * border;
            const glm::vec2 corner = lo - glm::vec2(static_cast<float>(border) * cell);
            distance.assign(static_cast<size_t>(columns) * static_cast<size_t>(rows), kFar);
            for (const Quad& quad : quads)
                Fill(quad, corner, cell);
            Spread();

            const auto drawn = [&](int x, int y) {
                const float away = At(x, y);
                return away > 0.0f && away <= reach;
            };
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < columns; ++x) {
                    if (!drawn(x, y))
                        continue;
                    const int from = x;
                    while (x < columns && drawn(x, y))
                        ++x;
                    const auto at = [&](int cx, int cy) {
                        return corner + glm::vec2(static_cast<float>(cx), static_cast<float>(cy)) * cell;
                    };
                    const glm::vec2 a = at(from, y), b = at(x, y + 1);
                    runs.push_back({a.x, a.y, b.x, b.y});
                }
            return runs;
        }

    private:
        static constexpr float kMostCells = 320.0f, kFar = 1e6f;

        float& At(int x, int y) {
            return distance[static_cast<size_t>(y) * static_cast<size_t>(columns) + static_cast<size_t>(x)];
        }

        // Covers every cell whose centre is in the quad, whichever way the quad turns.
        void Fill(const Quad& quad, glm::vec2 corner, float cell) {
            std::array<glm::vec2, 4> p;
            for (size_t i = 0; i < 4; ++i)
                p[i] = (quad[i] - corner) / cell - 0.5f;
            const auto triangle = [&](glm::vec2 a, glm::vec2 b, glm::vec2 c) {
                const float low = std::min({a.y, b.y, c.y}), high = std::max({a.y, b.y, c.y});
                const int first = std::max(0, static_cast<int>(std::ceil(std::max(low, 0.0f))));
                const int last =
                    std::min(rows - 1, static_cast<int>(std::floor(std::min(high, float(rows)))));
                for (int y = first; y <= last; ++y) {
                    float left = kFar, right = -kFar;
                    const auto edge = [&](glm::vec2 from, glm::vec2 to) {
                        if (from.y > to.y)
                            std::swap(from, to);
                        const float line = static_cast<float>(y);
                        if (line < from.y || line > to.y)
                            return;
                        const float part = to.y > from.y ? (line - from.y) / (to.y - from.y) : 0.0f;
                        const float x = from.x + (to.x - from.x) * part;
                        left = std::min(left, x);
                        right = std::max(right, x);
                    };
                    edge(a, b);
                    edge(b, c);
                    edge(c, a);
                    if (left > right)
                        continue;
                    const int begin = static_cast<int>(std::ceil(std::max(left, 0.0f)));
                    const int end = static_cast<int>(std::floor(std::min(right, float(columns - 1))));
                    for (int x = begin; x <= end; ++x)
                        At(x, y) = 0.0f;
                }
            };
            triangle(p[0], p[1], p[2]);
            triangle(p[0], p[2], p[3]);
        }

        // Gives every cell its distance to the shape, in cells.
        void Spread() {
            constexpr float kDiagonal = 1.4142135f;
            const auto take = [&](int x, int y, int fromX, int fromY, float step) {
                if (fromX >= 0 && fromX < columns && fromY >= 0 && fromY < rows)
                    At(x, y) = std::min(At(x, y), At(fromX, fromY) + step);
            };
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < columns; ++x) {
                    take(x, y, x - 1, y, 1.0f);
                    take(x, y, x, y - 1, 1.0f);
                    take(x, y, x - 1, y - 1, kDiagonal);
                    take(x, y, x + 1, y - 1, kDiagonal);
                }
            for (int y = rows - 1; y >= 0; --y)
                for (int x = columns - 1; x >= 0; --x) {
                    take(x, y, x + 1, y, 1.0f);
                    take(x, y, x, y + 1, 1.0f);
                    take(x, y, x + 1, y + 1, kDiagonal);
                    take(x, y, x - 1, y + 1, kDiagonal);
                }
        }

        std::vector<Quad> quads;
        std::vector<float> distance;
        int columns = 0, rows = 0;
    };
}
