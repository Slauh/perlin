#pragma once
#include <cmath>
#include <limits>
#include <optional>
#include <array>
#include <utility>

// The flight of plugin projectiles, without a world.
namespace perlin::server::sweep {
    using Vec = std::array<double, 3>;

    struct Entry {
        double t = 0; // how much of the way is left behind
        int axis = 0; // x, y or z
        int face = 1; // of the box: down, up, north, south, west, east
    };

    // Where a point on its way enters a box from outside. A point that starts inside does not.
    inline std::optional<Entry> Enter(const Vec& from, const Vec& way, const Vec& low, const Vec& high) {
        constexpr int kLowFace[3] = {4, 0, 2};
        double enter = -std::numeric_limits<double>::infinity(), leave = -enter;
        int axis = -1;
        for (int i = 0; i < 3; ++i) {
            const auto a = static_cast<size_t>(i);
            if (std::abs(way[a]) < 1e-12) {
                if (from[a] <= low[a] || from[a] >= high[a])
                    return std::nullopt;
                continue;
            }
            double first = (low[a] - from[a]) / way[a], second = (high[a] - from[a]) / way[a];
            if (first > second)
                std::swap(first, second);
            if (first > enter) {
                enter = first;
                axis = i;
            }
            leave = std::min(leave, second);
        }
        if (axis < 0 || enter < 0 || enter > 1 || enter >= leave)
            return std::nullopt;
        return Entry{enter, axis, kLowFace[axis] + (way[static_cast<size_t>(axis)] < 0 ? 1 : 0)};
    }

    inline bool Inside(const Vec& at, const Vec& low, const Vec& high) {
        for (size_t a = 0; a < 3; ++a)
            if (at[a] <= low[a] || at[a] >= high[a])
                return false;
        return true;
    }

    // What a projectile hits that starts inside of it: the face against its way.
    inline Entry StartsInside(const Vec& way) {
        int axis = 1;
        for (int i = 0; i < 3; ++i)
            if (std::abs(way[static_cast<size_t>(i)]) > std::abs(way[static_cast<size_t>(axis)]))
                axis = i;
        constexpr int kLowFace[3] = {4, 0, 2};
        return {0.0, axis, kLowFace[axis] + (way[static_cast<size_t>(axis)] <= 0 ? 1 : 0)};
    }

    struct BlockHit {
        Entry entry;
        int x = 0, y = 0, z = 0;
    };

    // The first solid block that a box of this half size meets. Meant for ways of a block or less.
    template <class Solid>
    std::optional<BlockHit> EnterBlock(const Vec& from, const Vec& way, double radius, Solid&& solid) {
        int low[3], high[3];
        for (size_t a = 0; a < 3; ++a) {
            const double to = from[a] + way[a];
            low[a] = static_cast<int>(std::floor(std::min(from[a], to) - radius));
            high[a] = static_cast<int>(std::floor(std::max(from[a], to) + radius));
        }
        std::optional<BlockHit> hit;
        for (int y = low[1]; y <= high[1]; ++y)
            for (int z = low[2]; z <= high[2]; ++z)
                for (int x = low[0]; x <= high[0]; ++x) {
                    const Vec lo{x - radius, y - radius, z - radius};
                    const Vec hi{x + 1 + radius, y + 1 + radius, z + 1 + radius};
                    const auto entry = Enter(from, way, lo, hi);
                    if (entry && (!hit || entry->t < hit->entry.t) && solid(x, y, z))
                        hit = {*entry, x, y, z};
                }
        return hit;
    }
}
