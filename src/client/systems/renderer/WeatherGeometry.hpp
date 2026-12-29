#pragma once

#include "client/systems/renderer/WeatherVisuals.hpp"
#include "render/UiPrimitives.hpp"
#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace perlin::weather_visuals {
    struct Column {
        // Numeric values returned by BiomeWeatherKind.
        static constexpr int8_t Dry = 0, Rain = 1, Snow = 2;
        int x = 0, z = 0, top = 0;
        bool assigned = false;
        int8_t kind = Dry;
        double stamp = -1000.0;
        ColumnMotion motion;
    };

    class WeatherGeometry {
    public:
        struct View {
            glm::ivec3 cell;
            int radius;
            double cameraX, cameraZ;
            float rain;
            uint32_t rainRGB, snowRGB;
        };

        // Column slots can be reused for different world positions. Invalidate on
        // reassignment, a change to kind or roof, and a reset of the whole grid.
        void Invalidate() {
            previous.radius = 0;
        }

        // A true result invalidates the two position-only mesh bounds.
        bool Update(std::span<const Column> columns, const View& view, const FrustumSoa* frustum,
                    double ticks) {
            assert(columns.size() == CacheSide * CacheSide && view.radius > 0 && view.radius <= MaxRadius);
            const bool gridChanged = previous.radius != view.radius || previous.cell != view.cell;
            const bool fadeChanged = previous.cameraX != view.cameraX || previous.cameraZ != view.cameraZ ||
                                     previous.rain != view.rain;
            const bool clipChanged = hasFrustum != (frustum != nullptr) ||
                                     (frustum && std::memcmp(&planes, frustum, sizeof(planes)) != 0);
            // Opacity is at least half the rain level. Only a fading storm can
            // cross the visibility threshold while the grid and planes stay put.
            const bool thresholdChanged = fadeChanged && std::min(previous.rain, view.rain) < 2 * MinOpacity;
            bool rebuild = false;
            if (gridChanged || clipChanged || thresholdChanged) {
                const auto visible = VisibleRows(columns, view, frustum);
                rebuild = gridChanged || visible != rows;
                if (rebuild) {
                    rows = visible;
                    Build(columns, view);
                }
                hasFrustum = frustum != nullptr;
                if (frustum)
                    planes = *frustum;
            }

            const auto tick = static_cast<int64_t>(std::floor(ticks));
            const float partial = static_cast<float>(ticks - static_cast<double>(tick));
            rain.Animate(columns, view, tick, partial, false, rebuild || fadeChanged, previous.rainRGB);
            snow.Animate(columns, view, tick, partial, true, rebuild || fadeChanged, previous.snowRGB);
            previous = view;
            return rebuild;
        }

        const std::vector<UiVertex>& Rain() const {
            return rain.vertices;
        }
        const std::vector<UiVertex>& Snow() const {
            return snow.vertices;
        }

    private:
        static constexpr float MinOpacity = 0.01f;
        static constexpr int Side = MaxRadius * 2 + 1;
        static_assert(Side <= 32);
        using Rows = std::array<uint32_t, Side>;

        static float Alpha(const Column& column, const View& view) {
            const float px = static_cast<float>(column.x + 0.5 - view.cameraX);
            const float pz = static_cast<float>(column.z + 0.5 - view.cameraZ);
            const float distSq = px * px + pz * pz;
            return Opacity(column.kind == Column::Snow, distSq, view.radius, view.rain);
        }

        static Rows VisibleRows(std::span<const Column> columns, const View& view,
                                const FrustumSoa* frustum) {
            Rows result{};
            const int cx = view.cell.x, cy = view.cell.y, cz = view.cell.z, radius = view.radius;
            unsigned mask = 0;
            for (int dz = -radius; dz <= radius; ++dz) {
                const int z = cz + dz;
                if (frustum && (dz + radius) % RowsPerGroup == 0)
                    mask = RowGroupMask(*frustum, cx, cy, cz, radius, dz);
                if (mask == kFrustumOutside)
                    continue;
                for (int dx = -radius; dx <= radius; ++dx) {
                    if (dx == 0 && dz == 0)
                        continue;
                    const int x = cx + dx;
                    const Column& column = columns[ColumnIndex(x, z)];
                    if (!column.assigned || column.x != x || column.z != z || !column.kind ||
                        column.top >= cy + radius)
                        continue;
                    if (mask &&
                        !FrustumVisibleMasked(*frustum, mask, x - .25f,
                                              static_cast<float>(std::max(cy - radius, column.top)), z - .25f,
                                              x + 1.25f, static_cast<float>(cy + radius), z + 1.25f))
                        continue;
                    if (view.rain < 2 * MinOpacity && Alpha(column, view) < MinOpacity)
                        continue;
                    result[dz + radius] |= 1u << (dx + radius);
                }
            }
            return result;
        }

        static glm::vec2 SheetAxis(int dx, int dz) {
            static const auto axes = [] {
                std::array<glm::vec2, Side * Side> table{};
                for (int z = -MaxRadius; z <= MaxRadius; ++z)
                    for (int x = -MaxRadius; x <= MaxRadius; ++x) {
                        if (!x && !z)
                            continue;
                        const float len = std::sqrt(static_cast<float>(x * x + z * z));
                        table[(z + MaxRadius) * Side + x + MaxRadius] = glm::vec2(-z, x) / len * .5f;
                    }
                return table;
            }();
            return axes[(dz + MaxRadius) * Side + dx + MaxRadius];
        }

        struct Batch {
            std::vector<unsigned> slots;
            std::vector<UiVertex> vertices;

            void Clear() {
                slots.clear();
                vertices.clear();
            }

            void Animate(std::span<const Column> columns, const View& view, int64_t tick, float partial,
                         bool isSnow, bool updateAlpha, uint32_t previousRGB) {
                const float time = static_cast<float>(tick & ScrollTickMask) + partial;
                const uint32_t rgb = isSnow ? view.snowRGB : view.rainRGB;
                for (std::size_t i = 0; i < slots.size(); ++i) {
                    const Column& column = columns[slots[i]];
                    auto* quad = vertices.data() + 4 * i;
                    if (updateAlpha || previousRGB != rgb) {
                        const uint32_t alpha =
                            updateAlpha ? static_cast<uint32_t>(Alpha(column, view) * 255.0f + 0.5f) << 24
                                        : quad[0].abgr & 0xFF000000u;
                        const uint32_t color = rgb | alpha;
                        quad[0].abgr = quad[1].abgr = quad[2].abgr = quad[3].abgr = color;
                    }
                    float vOffset;
                    if (isSnow) {
                        const float u =
                            static_cast<float>(column.motion.u + time * 0.01 * column.motion.uDrift);
                        quad[0].u = quad[3].u = u;
                        quad[1].u = quad[2].u = u + 1.0f;
                        vOffset = -(static_cast<float>(tick & 511) + partial) / 512.0f +
                                  static_cast<float>(column.motion.v + time * 0.001 * column.motion.vDrift);
                    } else {
                        vOffset = RainScroll(tick, partial, column.motion.rainPhase, column.motion.rainSpeed);
                    }
                    // Texture V at the upper edge is anchored to the bottom height.
                    quad[0].v = quad[1].v = quad[2].y * 0.25f + vOffset;
                    quad[2].v = quad[3].v = quad[0].y * 0.25f + vOffset;
                }
            }
        };

        void Build(std::span<const Column> columns, const View& view) {
            rain.Clear();
            snow.Clear();
            const int radius = view.radius;
            for (int dz = -radius; dz <= radius; ++dz) {
                const int z = view.cell.z + dz;
                // Visit the low bits first to retain the translucent draw order.
                for (uint32_t row = rows[dz + radius]; row; row &= row - 1) {
                    const int dx = std::countr_zero(row) - radius;
                    const int x = view.cell.x + dx;
                    const unsigned slot = ColumnIndex(x, z);
                    const auto& column = columns[slot];
                    const auto axis = SheetAxis(dx, dz);
                    const float x0 = static_cast<float>(x + 0.5) - axis.x,
                                x1 = static_cast<float>(x + 0.5) + axis.x;
                    const float z0 = static_cast<float>(z + 0.5) - axis.y,
                                z1 = static_cast<float>(z + 0.5) + axis.y;
                    const float y0 = static_cast<float>(std::max(view.cell.y - radius, column.top));
                    const float y1 = static_cast<float>(view.cell.y + radius);
                    auto& batch = column.kind == Column::Rain ? rain : snow;
                    batch.slots.push_back(slot);
                    batch.vertices.push_back({x0, y1, z0, 0, 0, 0});
                    batch.vertices.push_back({x1, y1, z1, 0, 1, 0});
                    batch.vertices.push_back({x1, y0, z1, 0, 1, 0});
                    batch.vertices.push_back({x0, y0, z0, 0, 0, 0});
                }
            }
        }

        View previous{};
        FrustumSoa planes;
        bool hasFrustum = false;
        Rows rows{};
        Batch rain, snow;
    };
}
