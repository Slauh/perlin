#pragma once
#include <glm/glm.hpp>
#include "client/systems/gfx/FrustumPlanes.hpp"

#include <cmath>

namespace perlin {
    struct Frustum {
        enum class Result { Outside, Intersecting, Inside };

        // Row-major plane coefficients. Kept in sync with `soa` by FromViewProjection and
        // Refresh(); call Refresh() after editing `planes` in place.
        float planes[6][4];
        // Structure-of-arrays copy used by the SIMD tests in FrustumPlanes.hpp.
        FrustumSoa soa;

        static Frustum FromViewProjection(const glm::mat4& vp) {
            auto row = [&](int i) {
                return glm::vec4(vp[0][i], vp[1][i], vp[2][i], vp[3][i]);
            };
            const glm::vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
            const glm::vec4 raw[6] = {r3 + r0, r3 - r0, r3 + r1, r3 - r1, r2, r3 - r2};
            Frustum f{};
            for (int i = 0; i < 6; i++) {
                const float len = std::sqrt(raw[i].x * raw[i].x + raw[i].y * raw[i].y + raw[i].z * raw[i].z);
                const float inv = len > 1e-6f ? 1.0f / len : 1.0f;
                f.planes[i][0] = raw[i].x * inv;
                f.planes[i][1] = raw[i].y * inv;
                f.planes[i][2] = raw[i].z * inv;
                f.planes[i][3] = raw[i].w * inv;
            }
            PrepareFrustumSoa(f.planes, f.soa);
            return f;
        }

        // Re-derives the SIMD copy after `planes` was modified in place.
        void Refresh() {
            PrepareFrustumSoa(planes, soa);
        }

        Result Test(float x0, float y0, float z0, float x1, float y1, float z1) const {
            if (frustum_detail::OutsideBits(soa, x0, y0, z0, x1, y1, z1) != 0)
                return Result::Outside;
            unsigned intersecting = 0, unknown = 0;
            frustum_detail::NearBits(soa, x0, y0, z0, x1, y1, z1, intersecting, unknown);
            return intersecting ? Result::Intersecting : Result::Inside;
        }

        bool Visible(float x0, float y0, float z0, float x1, float y1, float z1) const {
            return FrustumVisible(soa, x0, y0, z0, x1, y1, z1);
        }
    };
}
