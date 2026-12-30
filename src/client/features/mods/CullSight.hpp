#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace perlin::mods::cull {
    struct Box {
        glm::dvec3 lo{0.0}, hi{0.0};

        bool Valid() const {
            for (int axis = 0; axis < 3; ++axis)
                if (!std::isfinite(lo[axis]) || !std::isfinite(hi[axis]) || lo[axis] > hi[axis])
                    return false;
            return true;
        }
        bool Contains(const glm::dvec3& point) const {
            return glm::all(glm::greaterThanEqual(point, lo)) && glm::all(glm::lessThanEqual(point, hi));
        }
        double Distance(const glm::dvec3& point) const {
            return glm::length(point - glm::clamp(point, lo, hi));
        }
    };

    // Planes relative to the eye: a point is inside when ax + by + cz + d >= 0 for all six.
    struct View {
        glm::dvec3 eye{0.0};
        std::array<float, 24> planes{};
        int renderDistance = 0;
        bool valid = false;

        void SetPlanes(const float (&world)[6][4]) {
            for (size_t i = 0; i < 6; ++i) {
                const float* p = world[i];
                std::copy_n(p, 3, planes.begin() + static_cast<std::ptrdiff_t>(i * 4));
                planes[i * 4 + 3] = static_cast<float>(p[0] * eye.x + p[1] * eye.y + p[2] * eye.z + p[3]);
            }
        }
        bool Touches(const Box& box) const {
            if (box.Contains(eye))
                return true;
            const glm::dvec3 lo = box.lo - eye, hi = box.hi - eye;
            for (size_t i = 0; i < planes.size(); i += 4) {
                const float* p = &planes[i];
                if (p[0] * (p[0] >= 0 ? hi.x : lo.x) + p[1] * (p[1] >= 0 ? hi.y : lo.y) +
                        p[2] * (p[2] >= 0 ? hi.z : lo.z) + p[3] <
                    0)
                    return false;
            }
            return true;
        }
    };

    // Asks whether full opaque blocks hide every tested point of a box from the eye. The points lie on
    // the sides of the box that face the eye, edges included, at most half a block apart. Boxes over
    // eight blocks use up to a whole block between points, so a hole of one block in a wall is found.
    // `opaque(x, y, z)` says whether a block hides what is behind it.
    template <class Opaque> class Sight {
    public:
        Sight(const glm::dvec3& eye, Opaque& opaque) : eye(eye), opaque(opaque) {
            const glm::ivec3 cell(glm::floor(eye));
            // The game draws what is outside when the eye is inside a block, so nothing is hidden then.
            inBlock = opaque(cell.x, cell.y, cell.z);
        }

        bool Visible(const Box& box) {
            if (inBlock || box.Contains(eye))
                return true;
            // The centre and the corners decide most boxes.
            if (Clear((box.lo + box.hi) * 0.5))
                return true;
            for (int corner = 0; corner < 8; ++corner)
                if (Clear({corner & 1 ? box.hi.x : box.lo.x, corner & 2 ? box.hi.y : box.lo.y,
                           corner & 4 ? box.hi.z : box.lo.z}))
                    return true;
            for (int axis = 0; axis < 3; ++axis) {
                double side;
                if (eye[axis] < box.lo[axis])
                    side = box.lo[axis];
                else if (eye[axis] > box.hi[axis])
                    side = box.hi[axis];
                else
                    continue;
                const int a = (axis + 1) % 3, b = (axis + 2) % 3;
                const int na = Steps(box.hi[a] - box.lo[a]), nb = Steps(box.hi[b] - box.lo[b]);
                for (int i = 0; i <= na; ++i)
                    for (int j = 0; j <= nb; ++j) {
                        glm::dvec3 point;
                        point[axis] = side;
                        point[a] = box.lo[a] + (box.hi[a] - box.lo[a]) * i / na;
                        point[b] = box.lo[b] + (box.hi[b] - box.lo[b]) * j / nb;
                        if (Clear(point))
                            return true;
                    }
            }
            return false;
        }

    private:
        static constexpr double kEnd = 1.0 - 1e-6;
        // A longer way counts as clear.
        static constexpr int kMaxCells = 2048;

        static int Steps(double size) {
            const double spacing = std::clamp(size / 16.0, 0.5, 1.0);
            return static_cast<int>(std::clamp(std::ceil(size / spacing), 1.0, 64.0));
        }

        bool Clear(const glm::dvec3& to) {
            const glm::dvec3 way = to - eye;
            // Neighbouring points are mostly hidden by the same block.
            for (const glm::ivec3& cell : last)
                if (Crosses(way, cell))
                    return false;
            glm::ivec3 cell(glm::floor(eye)), step(0);
            glm::dvec3 next(2.0), delta(2.0);
            for (int axis = 0; axis < 3; ++axis) {
                if (way[axis] == 0.0)
                    continue;
                step[axis] = way[axis] > 0 ? 1 : -1;
                delta[axis] = std::abs(1.0 / way[axis]);
                const double border = cell[axis] + (way[axis] > 0 ? 1.0 : 0.0);
                next[axis] = (border - eye[axis]) / way[axis];
            }
            for (int i = 0; i < kMaxCells; ++i) {
                const int axis = next.x < next.y ? (next.x < next.z ? 0 : 2) : (next.y < next.z ? 1 : 2);
                if (next[axis] >= kEnd)
                    return true;
                cell[axis] += step[axis];
                next[axis] += delta[axis];
                if (opaque(cell.x, cell.y, cell.z)) {
                    // Only a block that the line really goes through may answer for others.
                    if (cell != last[0]) {
                        last[1] = last[0];
                        last[0] = cell;
                    }
                    return false;
                }
            }
            return true;
        }

        bool Crosses(const glm::dvec3& way, const glm::ivec3& cell) const {
            double from = 0.0, to = kEnd;
            for (int axis = 0; axis < 3; ++axis) {
                const double lo = cell[axis] - eye[axis], hi = lo + 1.0;
                if (way[axis] == 0.0) {
                    if (lo >= 0.0 || hi <= 0.0)
                        return false;
                    continue;
                }
                const double a = lo / way[axis], b = hi / way[axis];
                from = std::max(from, std::min(a, b));
                to = std::min(to, std::max(a, b));
            }
            return to - from > 1e-9;
        }

        glm::dvec3 eye;
        Opaque& opaque;
        bool inBlock = false;
        // Two blocks that hid the last points. The first values are never crossed.
        std::array<glm::ivec3, 2> last{glm::ivec3(INT32_MAX / 2), glm::ivec3(INT32_MAX / 2)};
    };
}
