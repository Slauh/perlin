#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace perlin::ui::draw {
    struct Box {
        float left = 0, top = 0, right = 0, bottom = 0;
        bool Empty() const {
            return right <= left || bottom <= top;
        }
        void Add(const Box& other) {
            if (other.Empty())
                return;
            *this = Empty() ? other
                            : Box{std::min(left, other.left), std::min(top, other.top),
                                  std::max(right, other.right), std::max(bottom, other.bottom)};
        }
        Box Cut(const Box& other) const {
            return {std::max(left, other.left), std::max(top, other.top), std::min(right, other.right),
                    std::min(bottom, other.bottom)};
        }
    };

    // Multiplies a premultiplied ABGR colour by an ARGB one.
    inline uint32_t TintPremultiplied(uint32_t abgr, uint32_t argb) {
        const uint32_t alpha = argb >> 24;
        const uint32_t by[4] = {(argb >> 16 & 255) * alpha / 255, (argb >> 8 & 255) * alpha / 255,
                                (argb & 255) * alpha / 255, alpha};
        uint32_t out = 0;
        for (int i = 0; i < 4; ++i)
            out |= ((abgr >> (i * 8) & 255) * by[i] + 127) / 255 << (i * 8);
        return out;
    }

    // x' = a x + c y + e, y' = b x + d y + f
    struct Affine {
        float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
        bool operator==(const Affine&) const = default;

        static Affine Move(float x, float y) {
            return {1, 0, 0, 1, x, y};
        }
        static Affine Scale(float x, float y) {
            return {x, 0, 0, y, 0, 0};
        }
        // Clockwise on the screen, in degrees.
        static Affine Turn(float degrees) {
            const float angle = degrees * 3.14159265358979f / 180.0f;
            const float s = std::sin(angle), k = std::cos(angle);
            return {k, s, -s, k, 0, 0};
        }
        // This one is applied after `first`.
        Affine operator*(const Affine& first) const {
            return {a * first.a + c * first.b, b * first.a + d * first.b,     a * first.c + c * first.d,
                    b * first.c + d * first.d, a * first.e + c * first.f + e, b * first.e + d * first.f + f};
        }
        std::array<float, 2> Apply(float x, float y) const {
            return {a * x + c * y + e, b * x + d * y + f};
        }
        Affine Inverse() const {
            const float det = a * d - b * c;
            if (det == 0 || !std::isfinite(det))
                return {0, 0, 0, 0, -1e9f, -1e9f};
            const float k = 1.0f / det;
            return {d * k, -b * k, -c * k, a * k, (c * f - d * e) * k, (b * e - a * f) * k};
        }
        Box Bounds(const Box& box) const {
            const auto p0 = Apply(box.left, box.top), p1 = Apply(box.right, box.top),
                       p2 = Apply(box.left, box.bottom), p3 = Apply(box.right, box.bottom);
            return {std::min({p0[0], p1[0], p2[0], p3[0]}), std::min({p0[1], p1[1], p2[1], p3[1]}),
                    std::max({p0[0], p1[0], p2[0], p3[0]}), std::max({p0[1], p1[1], p2[1], p3[1]})};
        }
        // Writes the parts of a column-major 4x4 matrix that move points of the screen.
        void Store(float model[16]) const {
            model[0] = a;
            model[1] = b;
            model[4] = c;
            model[5] = d;
            model[12] = e;
            model[13] = f;
        }
        static Affine Load(const float model[16]) {
            return {model[0], model[1], model[4], model[5], model[12], model[13]};
        }
    };
}
