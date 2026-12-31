#include "client/systems/replay/Timeline.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace perlin::replay {
    namespace {
        constexpr double kRadians = std::numbers::pi / 180;
        // How long a moving camera takes to reach the next shot.
        constexpr double kBlendMs = 1000;

        double CatmullRom(double p0, double p1, double p2, double p3, double u) {
            const double u2 = u * u, u3 = u2 * u;
            return 0.5 * ((2 * p1) + (-p0 + p2) * u + (2 * p0 - 5 * p1 + 4 * p2 - p3) * u2 +
                          (-p0 + 3 * p1 - 3 * p2 + p3) * u3);
        }

        double Near(double a, double b) {
            while (b - a > 180.0)
                b -= 360.0;
            while (b - a < -180.0)
                b += 360.0;
            return b;
        }

        void Face(CamPose& pose, const CamPose& target, double weight = 1) {
            const double dx = target.x - pose.x, dy = target.y - pose.y, dz = target.z - pose.z;
            const double flat = std::hypot(dx, dz);
            if (flat < 1e-3)
                return;
            const float yaw = static_cast<float>(std::atan2(dz, dx) / kRadians);
            const float pitch = static_cast<float>(std::atan2(dy, flat) / kRadians);
            pose.yaw += static_cast<float>(std::remainder(yaw - pose.yaw, 360.0f) * weight);
            pose.pitch += static_cast<float>((pitch - pose.pitch) * weight);
        }

        void Blend(CamPose& pose, const CamPose& next, double u) {
            pose.throughEyes = false;
            pose.x += (next.x - pose.x) * u;
            pose.y += (next.y - pose.y) * u;
            pose.z += (next.z - pose.z) * u;
            pose.yaw += static_cast<float>(std::remainder(next.yaw - pose.yaw, 360.0f) * u);
            pose.pitch += static_cast<float>((next.pitch - pose.pitch) * u);
            pose.roll += static_cast<float>(std::remainder(next.roll - pose.roll, 360.0f) * u);
            pose.fov += static_cast<float>((next.fov - pose.fov) * u);
        }

        CamPose PoseOf(const CamKey& key, const CamPose* player, double progress) {
            CamPose pose{key.x, key.y, key.z, key.yaw, key.pitch, key.roll, key.fov};
            const bool standing = key.shot == Shot::Fly || key.shot == Shot::Still;
            if (standing) {
                if (key.facesPlayer && player)
                    Face(pose, *player);
                return pose;
            }
            const bool aroundSpot = key.shot == Shot::Circle && !key.facesPlayer;
            if (!player && !aroundSpot)
                return pose;
            if (key.shot == Shot::Player) {
                pose = *player;
                pose.throughEyes = true;
                pose.fov = key.fov;
                pose.roll = key.roll;
                return pose;
            }
            double x = 0, y = 0, z = 0;
            if (aroundSpot) {
                x = key.x + std::cos(key.yaw * kRadians) * key.distance;
                y = key.y - key.height;
                z = key.z + std::sin(key.yaw * kRadians) * key.distance;
            } else {
                x = player->x;
                y = player->y;
                z = player->z;
            }
            const double yaw = key.shot == Shot::Circle ? key.yaw + key.turn * progress : player->yaw;
            pose.x = x - std::cos(yaw * kRadians) * key.distance;
            pose.y = y + key.height;
            pose.z = z - std::sin(yaw * kRadians) * key.distance;
            pose.yaw = static_cast<float>(yaw);
            pose.pitch = static_cast<float>(-std::atan2(key.height, key.distance) / kRadians);
            return pose;
        }
    }

    bool Timeline::EvaluateCamera(double t, CamPose& out, const CamPose* player, double durationMs) const {
        if (camera.empty())
            return false;
        const auto next = std::ranges::upper_bound(camera, t, {}, &CamKey::tMs);
        if (next == camera.begin()) {
            out = PoseOf(camera.front(), player, 0);
            return true;
        }
        const size_t i1 = static_cast<size_t>(next - camera.begin()) - 1, i2 = i1 + 1;
        const CamKey& a = camera[i1];
        const bool last = i2 == camera.size();
        const double span = std::max(1.0, (last ? durationMs : camera[i2].tMs) - a.tMs);
        const double raw = std::clamp((t - a.tMs) / span, 0.0, 1.0);
        const double u = a.interp == Interp::Smooth || a.interp == Interp::Hold ? raw : Ease(a.interp, raw);
        if (last || a.CutsToNext()) {
            out = PoseOf(a, player, u);
            return true;
        }
        const CamKey& b = camera[i2];
        if (a.shot != Shot::Fly || b.shot != Shot::Fly) {
            out = PoseOf(a, player, u);
            const Interp ease = a.interp == Interp::Smooth ? Interp::EaseInOut : a.interp;
            const double blendMs = a.shot == Shot::Fly ? span : std::min(kBlendMs, span);
            const double done = Ease(ease, 1 - (b.tMs - t) / blendMs);
            if (done > 0)
                Blend(out, PoseOf(b, player, 0), done);
            return true;
        }
        const CamKey& c0 =
            i1 == 0 || camera[i1 - 1].shot != Shot::Fly || camera[i1 - 1].cut ? a : camera[i1 - 1];
        const CamKey& c3 =
            i2 + 1 == camera.size() || camera[i2 + 1].shot != Shot::Fly || b.cut ? b : camera[i2 + 1];
        const auto lerp = [&](double p0, double p1, double p2, double p3) {
            return a.interp == Interp::Smooth ? CatmullRom(p0, p1, p2, p3, u) : p1 + (p2 - p1) * u;
        };
        out = {};
        out.x = lerp(c0.x, a.x, b.x, c3.x);
        out.y = lerp(c0.y, a.y, b.y, c3.y);
        out.z = lerp(c0.z, a.z, b.z, c3.z);
        const double ya = a.yaw, yb = Near(ya, b.yaw), y0 = Near(ya, c0.yaw), y3 = Near(yb, c3.yaw);
        out.yaw = static_cast<float>(lerp(y0, ya, yb, y3));
        out.pitch = static_cast<float>(lerp(c0.pitch, a.pitch, b.pitch, c3.pitch));
        const double ra = a.roll, rb = Near(ra, b.roll), r0 = Near(ra, c0.roll), r3 = Near(rb, c3.roll);
        out.roll = static_cast<float>(lerp(r0, ra, rb, r3));
        const double zoom = a.interp == Interp::Smooth ? Ease(Interp::EaseInOut, u) : u;
        out.fov = std::clamp(static_cast<float>(a.fov + (b.fov - a.fov) * zoom), 1.0f, 170.0f);
        if (player && (a.facesPlayer || b.facesPlayer))
            Face(out, *player, a.facesPlayer ? (b.facesPlayer ? 1 : 1 - zoom) : zoom);
        return true;
    }
}
