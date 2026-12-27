#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <span>
#include <vector>

namespace perlin::gpu {
    // Each cell holds the minimum reversed depth of an 8x8 rectangle of
    // opaque pixels. A hole in any rectangle therefore keeps the box visible.
    struct StaticDepthGrid {
        static constexpr uint32_t shift = 3;
        glm::mat4 clip{1.0f};
        glm::vec3 origin{};
        uint32_t width = 0, height = 0;
        std::vector<float> depths;
        std::vector<std::vector<uint64_t>> visibleQuads;
        bool includesCutout = false;
        std::array<uint64_t, 1024> changingTextureBits{};

        static constexpr uint32_t pageBits = 8;
        static constexpr uint32_t quadBits = 32 - pageBits;
        static constexpr uint32_t quadMask = (1u << quadBits) - 1;

        void SetVisibleQuad(uint32_t token) {
            if ((token & quadMask) == 0)
                return;
            const uint32_t page = token >> quadBits;
            const uint32_t quad = (token & quadMask) - 1;
            if (page >= visibleQuads.size())
                visibleQuads.resize(page + 1);
            auto& bits = visibleQuads[page];
            if (quad / 64 >= bits.size())
                bits.resize(quad / 64 + 1);
            bits[quad / 64] |= uint64_t{1} << (quad % 64);
        }

        void SetChangingTextures(std::span<const uint16_t> changing) {
            changingTextureBits.fill(0);
            for (const uint16_t tile : changing)
                changingTextureBits[tile / 64] |= uint64_t{1} << (tile % 64);
        }

        bool ChangingTexture(uint16_t tile) const {
            return (changingTextureBits[tile / 64] & (uint64_t{1} << (tile % 64))) != 0;
        }

        template <class Emit>
        void VisibleRuns(uint32_t page, uint32_t first, uint32_t end, uint32_t tileBase,
                         std::span<const uint16_t> tiles, const Emit& emit) const {
            const auto wordMasks =
                page < visibleQuads.size() ? std::span(visibleQuads[page]) : std::span<const uint64_t>();
            for (uint32_t at = first; at < end;) {
                const uint32_t word = at / 64;
                const uint32_t shift = at % 64;
                const uint32_t count = std::min(end - at, 64 - shift);
                uint64_t bits = word < wordMasks.size() ? wordMasks[word] >> shift : 0;
                if (!tiles.empty()) {
                    for (uint32_t i = 0; i < count; ++i) {
                        const uint32_t local = at + i - tileBase;
                        if (local >= tiles.size() || ChangingTexture(tiles[local]))
                            bits |= uint64_t{1} << i;
                    }
                }
                if (count < 64)
                    bits &= (uint64_t{1} << count) - 1;
                while (bits) {
                    const uint32_t start = std::countr_zero(bits);
                    const uint32_t run = std::countr_one(bits >> start);
                    emit(at + start, run);
                    if (start + run == 64)
                        break;
                    bits &= ~uint64_t{0} << (start + run);
                }
                at += count;
            }
        }

        bool Occludes(const glm::vec3& minimum, const glm::vec3& maximum) const {
            if (depths.empty())
                return false;
            glm::vec2 lo(1.0f), hi(-1.0f);
            float nearest = 0.0f;
            for (unsigned corner = 0; corner < 8; ++corner) {
                const glm::vec3 point{corner & 1u ? maximum.x : minimum.x,
                                      corner & 2u ? maximum.y : minimum.y,
                                      corner & 4u ? maximum.z : minimum.z};
                const glm::vec4 position = clip * glm::vec4(point - origin, 1.0f);
                if (!(position.w > 0.001f))
                    return false;
                const glm::vec3 ndc = glm::vec3(position) / position.w;
                if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y) || !std::isfinite(ndc.z))
                    return false;
                const glm::vec2 pixel{ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f};
                lo = glm::min(lo, pixel);
                hi = glm::max(hi, pixel);
                nearest = std::max(nearest, ndc.z);
            }
            if (nearest >= 1.0f || hi.x < 0.0f || hi.y < 0.0f || lo.x > 1.0f || lo.y > 1.0f)
                return false;
            const auto tile = [](float uv, uint32_t extent, int padding) {
                const int pixel = static_cast<int>(std::clamp(uv, 0.0f, 1.0f) * extent) + padding;
                return static_cast<uint32_t>(std::clamp(pixel, 0, static_cast<int>(extent) - 1)) >> shift;
            };
            const uint32_t rowWidth = ((width - 1) >> shift) + 1;
            const uint32_t firstX = tile(lo.x, width, -1), lastX = tile(hi.x, width, 1);
            const uint32_t firstY = tile(lo.y, height, -1), lastY = tile(hi.y, height, 1);
            constexpr float tolerance = 0.000002f;
            for (uint32_t y = firstY; y <= lastY; ++y)
                for (uint32_t x = firstX; x <= lastX; ++x)
                    if (!(nearest + tolerance < depths[y * rowWidth + x]))
                        return false;
            return true;
        }
    };
}
