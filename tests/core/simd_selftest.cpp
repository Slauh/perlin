// SIMD kernels against the scalar formulas they replace.
#include "client/systems/blocks/GrassSideBase.hpp"
#include "client/systems/gfx/CloudMask.hpp"
#include "client/systems/gfx/Frustum.hpp"
#include "client/systems/resources/AnimationFrame.hpp"
#include "client/systems/gfx/FrustumPlanes.hpp"
#include "client/systems/renderer/gpu/passes/UiBounds.hpp"
#include "client/ui/draw/Premultiply.hpp"
#include "network/bedrock/BatchCodec.hpp"
#include "world/level/chunk/ChunkCodec.hpp"
#include "world/level/chunk/ChunkSection.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

namespace {
    using namespace perlin;

    void ScalarPremultiply(uint8_t* p, size_t pixels) {
        for (size_t i = 0; i < pixels; i++) {
            const unsigned a = p[i * 4 + 3];
            if (a == 255)
                continue;
            p[i * 4] = static_cast<uint8_t>((p[i * 4] * a + 127) / 255);
            p[i * 4 + 1] = static_cast<uint8_t>((p[i * 4 + 1] * a + 127) / 255);
            p[i * 4 + 2] = static_cast<uint8_t>((p[i * 4 + 2] * a + 127) / 255);
        }
    }

    void ReferencePremultiplyRgba(uint8_t* dst, const uint8_t* src, size_t pixels) {
        for (size_t i = 0; i < pixels; i++) {
            const unsigned a = src[i * 4 + 3];
            if (a != 255 || dst != src) {
                dst[i * 4] = static_cast<uint8_t>((src[i * 4] * a + 127) / 255);
                dst[i * 4 + 1] = static_cast<uint8_t>((src[i * 4 + 1] * a + 127) / 255);
                dst[i * 4 + 2] = static_cast<uint8_t>((src[i * 4 + 2] * a + 127) / 255);
                dst[i * 4 + 3] = static_cast<uint8_t>(a);
            }
        }
    }

    bool ScalarFrustumVisible(const float (&planes)[6][4], float x0, float y0, float z0, float x1, float y1,
                              float z1) {
        for (const auto& p : planes) {
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return false;
        }
        return true;
    }

    uint8_t ScalarPlaneMask(const float (&planes)[6][4], float x0, float y0, float z0, float x1, float y1,
                            float z1) {
        unsigned active = 0, unknown = 0;
        for (unsigned i = 0; i < 6; ++i) {
            const auto& p = planes[i];
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return kFrustumOutside;
            const float minDistance = p[0] * (p[0] >= 0 ? x0 : x1) + p[1] * (p[1] >= 0 ? y0 : y1) +
                                      p[2] * (p[2] >= 0 ? z0 : z1) + p[3];
            if (minDistance < 0.0f)
                active |= 1u << i;
            else if (!(minDistance >= 0.0f))
                unknown |= 1u << i;
        }
        return static_cast<uint8_t>(active ? active | unknown : 0u);
    }

    bool ScalarVisibleMasked(const float (&planes)[6][4], unsigned active, float x0, float y0, float z0,
                             float x1, float y1, float z1) {
        if (active == kAllFrustumPlanes)
            return ScalarFrustumVisible(planes, x0, y0, z0, x1, y1, z1);
        while (active) {
            const auto& p = planes[std::countr_zero(active)];
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return false;
            active &= active - 1;
        }
        return true;
    }

    Frustum::Result ScalarTest(const Frustum& f, float x0, float y0, float z0, float x1, float y1, float z1) {
        Frustum::Result result = Frustum::Result::Inside;
        for (const auto& p : f.planes) {
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return Frustum::Result::Outside;
            const float minDistance = p[0] * (p[0] >= 0 ? x0 : x1) + p[1] * (p[1] >= 0 ? y0 : y1) +
                                      p[2] * (p[2] >= 0 ? z0 : z1) + p[3];
            if (minDistance < 0.0f)
                result = Frustum::Result::Intersecting;
        }
        return result;
    }

    void ReferenceScalarSphere(const UiVertex* v, uint32_t n, float out[4]) {
        if (!n) {
            out[0] = out[1] = out[2] = 0;
            out[3] = -1;
            return;
        }
        float lo[3] = {v[0].x, v[0].y, v[0].z}, hi[3] = {v[0].x, v[0].y, v[0].z};
        for (uint32_t i = 1; i < n; i++) {
            const float p[3] = {v[i].x, v[i].y, v[i].z};
            for (int k = 0; k < 3; k++) {
                lo[k] = std::min(lo[k], p[k]);
                hi[k] = std::max(hi[k], p[k]);
            }
        }
        for (int k = 0; k < 3; k++)
            out[k] = (lo[k] + hi[k]) * 0.5f;
        float r2 = 0;
        for (uint32_t i = 0; i < n; i++) {
            const float dx = v[i].x - out[0], dy = v[i].y - out[1], dz = v[i].z - out[2];
            r2 = std::max(r2, dx * dx + dy * dy + dz * dz);
        }
        out[3] = std::sqrt(r2);
    }

    void ReferenceUiSphere(const UiVertex* v, uint32_t n, float out[4]) {
        if (n < 16 || n % 4 != 0) {
            ReferenceScalarSphere(v, n, out);
            return;
        }
        float lx[4], ly[4], lz[4], hx[4], hy[4], hz[4];
        for (unsigned j = 0; j < 4; ++j) {
            lx[j] = hx[j] = v[0].x;
            ly[j] = hy[j] = v[0].y;
            lz[j] = hz[j] = v[0].z;
        }
        for (uint32_t i = 0; i < n; i += 4) {
            for (unsigned j = 0; j < 4; ++j) {
                const auto& p = v[i + j];
                lx[j] = std::min(lx[j], p.x);
                ly[j] = std::min(ly[j], p.y);
                lz[j] = std::min(lz[j], p.z);
                hx[j] = std::max(hx[j], p.x);
                hy[j] = std::max(hy[j], p.y);
                hz[j] = std::max(hz[j], p.z);
            }
        }
        const auto center = [](const float* l, const float* h) {
            return (*std::min_element(l, l + 4) + *std::max_element(h, h + 4)) * 0.5f;
        };
        out[0] = center(lx, hx);
        out[1] = center(ly, hy);
        out[2] = center(lz, hz);
        float radii[4] = {};
        for (uint32_t i = 0; i < n; i += 4) {
            for (unsigned j = 0; j < 4; ++j) {
                const auto& p = v[i + j];
                const float dx = p.x - out[0], dy = p.y - out[1], dz = p.z - out[2];
                radii[j] = std::max(radii[j], dx * dx + dy * dy + dz * dz);
            }
        }
        out[3] = std::sqrt(*std::max_element(radii, radii + 4));
    }

    bool ReferenceAnimationFrame(uint8_t* dst, const uint8_t* current, const uint8_t* next, size_t bytes,
                                 uint64_t ticks, uint64_t subframe) {
        if (subframe == 0 || current == next) {
            if (std::memcmp(dst, current, bytes) == 0)
                return false;
            std::memcpy(dst, current, bytes);
            return true;
        }
        constexpr uint32_t one = 1u << 24;
        const bool fixed = ticks <= 16384;
        const uint32_t weight = fixed ? static_cast<uint32_t>(subframe * one / ticks) : 0;
        bool changed = false;
        for (size_t i = 0; i < bytes; i += 4) {
            if (current[i + 3] <= 2 || next[i + 3] <= 2) {
                const auto* sample = (current[i + 3] <= 2 ? next : current) + i;
                if (std::memcmp(dst + i, sample, 4) != 0) {
                    std::memcpy(dst + i, sample, 4);
                    changed = true;
                }
                continue;
            }
            for (size_t c = i; c < i + 4; ++c) {
                const auto value = static_cast<uint8_t>(
                    fixed ? (current[c] * (one - weight) + next[c] * weight + one / 2 + 255) >> 24
                          : (current[c] * (ticks - subframe) + next[c] * subframe + ticks / 2) / ticks);
                changed |= dst[c] != value;
                dst[c] = value;
            }
        }
        return changed;
    }

    void ReferenceGrassTint(std::vector<uint8_t>& rgba, const std::array<float, 3>& grass) {
        for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
            if (rgba[i + 3] >= kGrassMaskAlphaThreshold)
                for (size_t c = 0; c < 3; ++c)
                    rgba[i + c] = static_cast<uint8_t>(static_cast<float>(rgba[i + c]) * grass[c] + 0.5f);
            rgba[i + 3] = 255;
        }
    }
}

TEST(Simd, PremultiplyPixelsMatchesScalar) {
    std::mt19937 rng(99);
    for (const size_t pixels :
         {size_t(0), size_t(1), size_t(2), size_t(3), size_t(4), size_t(5), size_t(7), size_t(8), size_t(15),
          size_t(16), size_t(17), size_t(31), size_t(64), size_t(257)}) {
        std::vector<uint8_t> source(pixels * 4);
        for (size_t i = 0; i < pixels; i++) {
            const uint8_t alpha =
                static_cast<uint8_t>(rng() % 4 == 0 ? rng() % 256 : (rng() % 2 ? 255 : 128));
            for (int c = 0; c < 3; c++)
                source[i * 4 + c] = static_cast<uint8_t>(rng());
            source[i * 4 + 3] = alpha;
        }
        std::vector<uint8_t> expected = source, actual = source;
        ScalarPremultiply(expected.data(), pixels);
        ui::draw::PremultiplyPixels(actual.data(), actual.data(), pixels);
        EXPECT_EQ(actual, expected) << pixels << " pixels in place";
        std::vector<uint8_t> separate(pixels * 4 + 3, 0xAB);
        ui::draw::PremultiplyPixels(separate.data() + 1, source.data(), pixels);
        EXPECT_EQ(std::memcmp(separate.data() + 1, expected.data(), pixels * 4), 0) << pixels << " pixels";
        EXPECT_EQ(separate.front(), 0xAB);
        EXPECT_EQ(separate.back(), 0xAB);
    }
}

TEST(Simd, PremultiplyRgbaSkipsBlankBlocks) {
    std::mt19937 rng(7);
    const size_t pixels = 15 + 16 * 4;
    std::vector<uint8_t> source(pixels * 4);
    for (size_t i = 49; i < pixels; i++)
        for (int c = 0; c < 4; c++)
            source[i * 4 + c] = static_cast<uint8_t>(rng());
    std::vector<uint8_t> expected = source, actual = source;
    ReferencePremultiplyRgba(expected.data(), expected.data(), pixels);
    ui::draw::PremultiplyRgba(actual.data(), actual.data(), pixels);
    EXPECT_EQ(actual, expected);
    std::vector<uint8_t> dst(pixels * 4 + 8, 0x55);
    ui::draw::PremultiplyRgba(dst.data() + 3, source.data(), pixels);
    EXPECT_EQ(std::memcmp(dst.data() + 3, expected.data(), pixels * 4), 0);
    EXPECT_EQ(dst[2], 0x55);
    EXPECT_EQ(dst[3 + pixels * 4], 0x55);
}

TEST(Simd, GrayscaleRgbaMatchesScalar) {
    std::mt19937 rng(123);
    for (const size_t pixels :
         {size_t(0), size_t(1), size_t(3), size_t(4), size_t(5), size_t(7), size_t(16), size_t(33)}) {
        std::vector<uint8_t> source(pixels * 4);
        for (auto& b : source)
            b = static_cast<uint8_t>(rng());
        std::vector<uint8_t> actual = source;
        for (size_t i = 0; i < pixels; i++) {
            uint8_t* px = &source[i * 4];
            const uint8_t v = static_cast<uint8_t>((54u * px[0] + 183u * px[1] + 19u * px[2] + 128u) / 256u);
            px[0] = px[1] = px[2] = v;
        }
        ui::draw::GrayscaleRgba(actual.data(), pixels);
        EXPECT_EQ(actual, source) << pixels << " pixels";
    }
}

TEST(Simd, FrustumSoaMatchesRowMajor) {
    std::mt19937 rng(2024);
    std::uniform_real_distribution<float> planeCoef(-1.2f, 1.2f);
    std::uniform_real_distribution<float> planeOffset(-64.0f, 64.0f);
    std::uniform_real_distribution<float> coord(-80.0f, 80.0f);
    std::uniform_real_distribution<float> extent(0.0f, 24.0f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (int iteration = 0; iteration < 400; iteration++) {
        float planes[6][4];
        for (int i = 0; i < 6; i++) {
            planes[i][0] = planeCoef(rng);
            planes[i][1] = planeCoef(rng);
            planes[i][2] = planeCoef(rng);
            planes[i][3] = planeOffset(rng);
            if (iteration % 37 == 5 && i == iteration % 6)
                planes[i][0] = nan;
            if (iteration % 41 == 7 && i == iteration % 6)
                planes[i][3] = nan;
            if (iteration % 53 == 9 && i == iteration % 6) {
                planes[i][0] = 0.0f;
                planes[i][1] = 0.0f;
                planes[i][2] = 0.0f;
                planes[i][3] = -1.0f;
            }
            if (iteration % 59 == 11 && i == iteration % 6)
                planes[i][2] = -0.0f;
        }
        FrustumSoa soa;
        PrepareFrustumSoa(planes, soa);
        for (int box = 0; box < 200; box++) {
            const float x0 = coord(rng), y0 = coord(rng), z0 = coord(rng);
            const float x1 = x0 + extent(rng), y1 = y0 + extent(rng), z1 = z0 + extent(rng);
            const bool expectedVisible = ScalarFrustumVisible(planes, x0, y0, z0, x1, y1, z1);
            EXPECT_EQ(FrustumVisible(soa, x0, y0, z0, x1, y1, z1), expectedVisible);
            const uint8_t mask = ScalarPlaneMask(planes, x0, y0, z0, x1, y1, z1);
            EXPECT_EQ(FrustumPlaneMask(soa, x0, y0, z0, x1, y1, z1), mask);
            if (box % 13 == 0) {
                for (unsigned active = 0; active <= kAllFrustumPlanes; active++) {
                    EXPECT_EQ(FrustumVisibleMasked(soa, active, x0, y0, z0, x1, y1, z1),
                              ScalarVisibleMasked(planes, active, x0, y0, z0, x1, y1, z1))
                        << "active " << active;
                }
                if (mask != kFrustumOutside) {
                    const float parentLo = y0 - 4.0f, parentHi = y1 + (box % 2 ? 4.0f : -2.0f);
                    const bool scalar = !mask ? true
                                        : (y0 >= parentLo && y1 <= parentHi)
                                            ? ScalarVisibleMasked(planes, mask, x0, y0, z0, x1, y1, z1)
                                            : ScalarFrustumVisible(planes, x0, y0, z0, x1, y1, z1);
                    EXPECT_EQ(FrustumSectionVisible(soa, mask, x0, parentLo, parentHi, z0, y0, y1, x1, z1),
                              scalar);
                }
            }
        }
    }
}

TEST(Simd, FrustumClassifiesLikeTheScalarTest) {
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> matrixValue(-2.0f, 2.0f);
    for (int iteration = 0; iteration < 50; iteration++) {
        glm::mat4 vp(1.0f);
        for (int c = 0; c < 4; c++)
            for (int r = 0; r < 4; r++)
                vp[c][r] = matrixValue(rng);
        Frustum f = Frustum::FromViewProjection(vp);
        for (int i = 0; i < 6; i++)
            EXPECT_FLOAT_EQ(f.soa.x[i], f.planes[i][0]);
        for (int box = 0; box < 300; box++) {
            const float x0 = matrixValue(rng) * 30.0f, y0 = matrixValue(rng) * 30.0f,
                        z0 = matrixValue(rng) * 30.0f;
            const float x1 = x0 + std::abs(matrixValue(rng)) * 30.0f;
            const float y1 = y0 + std::abs(matrixValue(rng)) * 30.0f;
            const float z1 = z0 + std::abs(matrixValue(rng)) * 30.0f;
            EXPECT_EQ(f.Test(x0, y0, z0, x1, y1, z1), ScalarTest(f, x0, y0, z0, x1, y1, z1));
            EXPECT_EQ(f.Visible(x0, y0, z0, x1, y1, z1),
                      ScalarFrustumVisible(f.planes, x0, y0, z0, x1, y1, z1));
        }
        Frustum edited = f;
        edited.planes[2][1] = std::numeric_limits<float>::quiet_NaN();
        edited.Refresh();
        for (int box = 0; box < 100; box++) {
            const float x0 = matrixValue(rng) * 30.0f, y0 = matrixValue(rng) * 30.0f,
                        z0 = matrixValue(rng) * 30.0f;
            const float x1 = x0 + 20.0f, y1 = y0 + 20.0f, z1 = z0 + 20.0f;
            EXPECT_EQ(edited.Test(x0, y0, z0, x1, y1, z1), ScalarTest(edited, x0, y0, z0, x1, y1, z1));
        }
    }
}

TEST(Simd, AnimationFrameBlendMatchesScalar) {
    std::mt19937 rng(12345);
    for (int iteration = 0; iteration < 3000; iteration++) {
        const size_t bytes = 4 * (rng() % 40);
        std::vector<uint8_t> a(bytes), b(bytes), initial(bytes);
        for (auto& x : a)
            x = static_cast<uint8_t>(rng());
        for (auto& x : b)
            x = static_cast<uint8_t>(rng());
        for (auto& x : initial)
            x = static_cast<uint8_t>(rng());
        for (size_t p = 0; p < bytes / 4; p++) {
            if (rng() % 4 == 0)
                a[p * 4 + 3] = static_cast<uint8_t>(rng() % 5);
            if (rng() % 4 == 0)
                b[p * 4 + 3] = static_cast<uint8_t>(rng() % 5);
        }
        // Cover the fixed Q24 path, the ticks/subframe fallback, and both skip rules.
        const uint64_t ticks = 1 + rng() % 20000;
        const uint64_t subframe = rng() % (ticks + 1);
        std::vector<uint8_t> expected = initial, actual = initial;
        const bool expectedChanged =
            ReferenceAnimationFrame(expected.data(), a.data(), b.data(), bytes, ticks, subframe);
        const bool actualChanged =
            UpdateAnimationFrame(actual.data(), a.data(), b.data(), bytes, ticks, subframe);
        EXPECT_EQ(actualChanged, expectedChanged) << bytes << " bytes, ticks " << ticks;
        EXPECT_EQ(actual, expected) << bytes << " bytes, ticks " << ticks << ", subframe " << subframe;
        EXPECT_FALSE(UpdateAnimationFrame(actual.data(), a.data(), b.data(), bytes, ticks, subframe));
        // In place against the current frame.
        std::vector<uint8_t> expectedInPlace = a, actualInPlace = a;
        EXPECT_EQ(UpdateAnimationFrame(actualInPlace.data(), actualInPlace.data(), b.data(), bytes, ticks,
                                       subframe),
                  ReferenceAnimationFrame(expectedInPlace.data(), expectedInPlace.data(), b.data(), bytes,
                                          ticks, subframe));
        EXPECT_EQ(actualInPlace, expectedInPlace);
    }
}

TEST(Simd, CloudMasksMatchScalar) {
    std::mt19937 rng(808);
    for (const size_t pixels :
         {size_t(1), size_t(3), size_t(4), size_t(5), size_t(16), size_t(37), size_t(256)}) {
        for (const int mode : {0, 1, 2}) {
            std::vector<uint8_t> source(pixels * 4);
            for (size_t p = 0; p < pixels; p++) {
                for (int c = 0; c < 3; c++)
                    source[p * 4 + c] = static_cast<uint8_t>(rng());
                source[p * 4 + 3] = static_cast<uint8_t>(rng());
            }
            if (mode == 1) {
                // Constant alpha: the red channel carries the shape.
                const uint8_t alpha = static_cast<uint8_t>(rng());
                for (size_t p = 0; p < pixels; p++)
                    source[p * 4 + 3] = alpha;
            } else if (mode == 2) {
                // Boundary values around both thresholds.
                for (size_t p = 0; p < pixels; p++) {
                    source[p * 4] = static_cast<uint8_t>((p * 3) % 13);
                    source[p * 4 + 3] = static_cast<uint8_t>(p % 5);
                }
            }
            std::vector<uint8_t> expected = source, actual = source;
            unsigned char lowest = 255, highest = 0;
            for (size_t p = 0; p < pixels; p++) {
                lowest = std::min(lowest, expected[p * 4 + 3]);
                highest = std::max(highest, expected[p * 4 + 3]);
            }
            const bool byAlpha = lowest != highest;
            for (size_t p = 0; p < pixels; p++) {
                const uint8_t alpha = expected[p * 4 + 3];
                const uint8_t mask = byAlpha ? alpha : expected[p * 4];
                expected[p * 4] = alpha >= 2 ? 255 : 0;
                expected[p * 4 + 1] = expected[p * 4 + 2] = 255;
                expected[p * 4 + 3] = mask >= 10 ? 255 : 0;
            }
            ConvertCloudMasks(actual);
            EXPECT_EQ(actual, expected) << pixels << " pixels, mode " << mode;
        }
    }
}

TEST(Simd, AnyNonZeroIdMatchesScalar) {
    std::mt19937 rng(31);
    for (const size_t count :
         {size_t(0), size_t(1), size_t(7), size_t(8), size_t(9), size_t(4095), size_t(4096)}) {
        std::vector<uint16_t> cells(count, 0);
        EXPECT_FALSE(AnyNonZeroId(cells.data(), count));
        if (count) {
            for (const uint16_t value : {uint16_t(1), uint16_t(0x8000), uint16_t(0xffff)}) {
                cells[rng() % count] = value;
                EXPECT_TRUE(AnyNonZeroId(cells.data(), count));
                cells[rng() % count] = 0;
                std::fill(cells.begin(), cells.end(), 0);
            }
        }
    }
    std::vector<uint16_t> cells(kCells, 0);
    for (int i = 0; i < 50; i++) {
        cells[rng() % kCells] = 1;
        EXPECT_TRUE(AnyNonZeroId(cells.data(), kCells));
        std::fill(cells.begin(), cells.end(), 0);
    }
}

TEST(Simd, UiSpheresMatchScalarReference) {
    std::mt19937 rng(8437);
    std::uniform_real_distribution<float> coord(-128.0f, 128.0f);
    std::array<UiVertex, 1024> vertices{};
    for (auto& v : vertices)
        v = {coord(rng), coord(rng), coord(rng), 0, 0, 0};
    for (uint32_t n = 0; n <= 300; n++) {
        float expected[4], actual[4];
        ReferenceScalarSphere(vertices.data(), n, expected);
        gpu::ScalarSphere(vertices.data(), n, actual);
        EXPECT_EQ(std::memcmp(expected, actual, sizeof(actual)), 0) << n << " scalar vertices";
        ReferenceUiSphere(vertices.data(), n, expected);
        gpu::UiSphere(vertices.data(), n, actual);
        EXPECT_EQ(std::memcmp(expected, actual, sizeof(actual)), 0) << n << " ui vertices";
    }
    for (uint32_t n : {16u, 20u, 64u, 100u, 512u, 1024u}) {
        float scalar[4], ui[4];
        gpu::ScalarSphere(vertices.data(), n, scalar);
        gpu::UiSphere(vertices.data(), n, ui);
        EXPECT_EQ(std::memcmp(scalar, ui, sizeof(ui)), 0) << n << " quad count";
    }
    for (auto& vertex : vertices)
        vertex.z = -0.0f;
    float scalar[4], reference[4];
    gpu::ScalarSphere(vertices.data(), 1024, scalar);
    ReferenceScalarSphere(vertices.data(), 1024, reference);
    EXPECT_EQ(std::memcmp(scalar, reference, sizeof(scalar)), 0);
}

TEST(Simd, GrassTintMatchesScalarReference) {
    std::mt19937 rng(77);
    std::uniform_real_distribution<float> colour(0.0f, 1.0f);
    for (const size_t pixels :
         {size_t(1), size_t(3), size_t(4), size_t(5), size_t(8), size_t(16), size_t(64), size_t(257)}) {
        std::vector<uint8_t> source(pixels * 4);
        for (size_t i = 0; i < pixels; i++) {
            for (int c = 0; c < 3; c++)
                source[i * 4 + c] = static_cast<uint8_t>(rng());
            const uint32_t pick = rng() % 5;
            source[i * 4 + 3] = pick == 0   ? 0
                                : pick == 1 ? 255
                                : pick == 2 ? 127
                                : pick == 3 ? 128
                                            : static_cast<uint8_t>(rng());
        }
        const std::array<float, 3> grass = {colour(rng), colour(rng), colour(rng)};
        std::vector<uint8_t> expected = source;
        ReferenceGrassTint(expected, grass);
        TintGrassSideBase(source, grass);
        EXPECT_EQ(source, expected) << pixels << " pixels";
    }
}

TEST(Simd, ChunkCodecExpandsEightAndSixteenBits) {
    std::mt19937 rng(4096);
    const auto verify = [&](unsigned bits, size_t paletteSize, bool valid) {
        const unsigned perWord = 32 / bits;
        const size_t words = (kCells + perWord - 1) / perWord;
        PaletteStorage storage;
        storage.bitsPerBlock = static_cast<int>(bits);
        storage.palette.resize(paletteSize);
        for (size_t i = 0; i < paletteSize; i++)
            storage.palette[i] = static_cast<int32_t>(i);
        storage.words.assign(words, 0);
        ChunkCodec::CellIndices expected{};
        for (size_t i = 0; i < kCells; i++) {
            const uint16_t index = static_cast<uint16_t>(rng() % paletteSize);
            expected[i] = index;
            if (valid)
                storage.words[i / perWord] |= uint32_t{index} << ((i % perWord) * bits);
            else if (i == 1234)
                storage.words[i / perWord] |= static_cast<uint32_t>(paletteSize) << ((i % perWord) * bits);
            else
                storage.words[i / perWord] |= uint32_t{index} << ((i % perWord) * bits);
        }
        ChunkCodec::CellIndices out{};
        ASSERT_EQ(ChunkCodec::ExpandIndices(storage, out), valid) << bits << "-bit";
        if (valid)
            EXPECT_EQ(out, expected) << bits << "-bit";
    };
    verify(8, 200, true);
    verify(8, 256, true);
    verify(8, 200, false);
    verify(16, 50000, true);
    verify(16, 60000, true);
    verify(16, 40000, false);
    verify(4, 12, true);
    verify(5, 20, true);
}

TEST(Simd, SnappyCompressRoundTrips) {
    std::mt19937 rng(17);
    std::vector<uint8_t> source(300000);
    // Long identical runs, overlapping repeats at odd distances and random noise, across the 64 KiB blocks.
    for (size_t i = 0; i < source.size();) {
        const size_t run = std::min(source.size() - i, static_cast<size_t>(1 + rng() % 300));
        switch (rng() % 3) {
        case 0:
            std::fill_n(source.begin() + static_cast<std::ptrdiff_t>(i), run,
                        static_cast<uint8_t>(rng() % 7));
            break;
        case 1: {
            const size_t distance = 1 + rng() % 97;
            for (size_t k = 0; k < run; k++)
                source[i + k] = i + k >= distance ? source[i + k - distance] : static_cast<uint8_t>(k);
            break;
        }
        default:
            for (size_t k = 0; k < run; k++)
                source[i + k] = static_cast<uint8_t>(rng());
            break;
        }
        i += run;
    }
    std::vector<uint8_t> packed, decoded;
    batchcodec::SnappyCompress(source, packed);
    ASSERT_TRUE(batchcodec::SnappyDecompress(packed, decoded));
    EXPECT_EQ(decoded, source);
    EXPECT_LT(packed.size(), source.size());
}
