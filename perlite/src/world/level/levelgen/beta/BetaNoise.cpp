#include "BetaTerrain.hpp"
#include <numeric>

namespace perlin::server::beta {
    namespace {
        double Fade(double x) {
            return x * x * x * (x * (x * 6 - 15) + 10);
        }
        double Mix(double t, double a, double b) {
            return a + t * (b - a);
        }
        double Gradient(int hash, double x, double y, double z) {
            // Each hash selects two signed axes. A lookup avoids branching
            // on the permutation for every corner of every octave.
            static constexpr auto directions = [] {
                std::array<std::array<double, 3>, 16> axes{};
                for (int h = 0; h < 16; ++h) {
                    axes[h][h < 8 ? 0 : 1] = h & 1 ? -1 : 1;
                    axes[h][h < 4 ? 1 : h == 12 || h == 14 ? 0 : 2] = h & 2 ? -1 : 1;
                }
                return axes;
            }();
            const auto& d = directions[hash & 15];
            return d[0] * x + d[1] * y + d[2] * z;
        }
    }

    double Noise::Perlin(double x, double y) const {
        x += ox;
        y += oy;
        const int X = int(std::floor(x)) & 255, Y = int(std::floor(y)) & 255, Z = int(oz) & 255;
        x -= std::floor(x);
        y -= std::floor(y);
        const double z = oz - std::floor(oz);
        const auto corner = [&](int dx, int dy, int dz) {
            return Gradient(p[p[p[X + dx] + Y + dy] + Z + dz], x - dx, y - dy, z - dz);
        };
        const auto row = [&](int dy, int dz) {
            return Mix(Fade(x), corner(0, dy, dz), corner(1, dy, dz));
        };
        return Mix(Fade(z), Mix(Fade(y), row(0, 0), row(1, 0)), Mix(Fade(y), row(0, 1), row(1, 1)));
    }

    Noise::Noise(Random& random)
        : ox(random.NextDouble() * 256), oy(random.NextDouble() * 256), oz(random.NextDouble() * 256) {
        std::iota(p.begin(), p.begin() + 256, 0);
        for (int i = 0; i < 256; ++i) {
            std::swap(p[i], p[i + random.NextInt(256 - i)]);
            p[i + 256] = p[i];
        }
    }

    double Noise::Simplex(double x, double z) const {
        constexpr double skew = 0.3660254037844386, unskew = 0.21132486540518713;
        x += ox;
        z += oy;
        const double s = (x + z) * skew;
        const int i = static_cast<int>(std::floor(x + s)), j = static_cast<int>(std::floor(z + s));
        const double t = (i + j) * unskew;
        x -= i - t;
        z -= j - t;
        const auto corner = [&](int dx, int dz) {
            const double a = x - dx + (dx + dz) * unskew, b = z - dz + (dx + dz) * unskew;
            const double weight = 0.5 - a * a - b * b;
            if (weight <= 0)
                return 0.0;
            const int h = p[(i & 255) + dx + p[(j & 255) + dz]] % 12;
            const double square = weight * weight;
            return square * square * Gradient(h, a, b, 0);
        };
        return 70 * (corner(0, 0) + corner(x > z, x <= z) + corner(1, 1));
    }

    // The Beta bulk sampler keeps its four interpolants until the integer Y cell changes.
    // Recomputing gradients at every Y changes mountains, even with identical permutations.
    void Noise::Add(double* out, int size, int height, int x, int z, double horizontal, double vertical,
                    double frequency, bool surface) const {
        struct Row {
            int cell;
            double local, fade;
        };
        const auto row = [&](int iy) {
            const double ay = height == 1 ? 0 : (surface ? z + iy : iy) * (vertical * frequency) + oy;
            const double base = std::floor(ay), v = ay - base;
            return Row{static_cast<int>(base) & 255, v, Fade(v)};
        };
        // Density grids have 17 Y samples, surface grids have 16.
        std::array<Row, 17> rows;
        const int cached = std::min(height, int(rows.size()));
        for (int iy = 0; iy < cached; ++iy)
            rows[iy] = row(iy);
        const double step = horizontal * frequency;
        for (int ix = 0; ix < size; ++ix) {
            const double ax = (x + ix) * step + ox;
            const int X = static_cast<int>(static_cast<int64_t>(std::floor(ax)) & 255);
            const double u = ax - std::floor(ax), fx = Fade(u);
            for (int iz = 0; iz < (surface ? 1 : size); ++iz) {
                const double az = surface ? oz : (z + iz) * step + oz;
                const int Z = static_cast<int>(static_cast<int64_t>(std::floor(az)) & 255);
                const double w = az - std::floor(az), fz = Fade(w);
                int previous = -1;
                double corners[4]{};
                for (int iy = 0; iy < height; ++iy) {
                    const auto [Y, v, fy] = iy < cached ? rows[iy] : row(iy);
                    if (Y != previous) {
                        previous = Y;
                        for (int k = 0; k < (height == 1 ? 2 : 4); ++k) {
                            const int dy = height == 1 ? 0 : k % 2, dz = height == 1 ? k : k / 2;
                            const auto dot = [&](int dx) {
                                return Gradient(p[p[p[X + dx] + Y + dy] + Z + dz], u - dx, v - dy, w - dz);
                            };
                            corners[k] = Mix(fx, dot(0), dot(1));
                        }
                    }
                    *out++ += (height == 1 ? Mix(fz, corners[0], corners[1])
                                           : Mix(fz, Mix(fy, corners[0], corners[1]),
                                                 Mix(fy, corners[2], corners[3]))) /
                              frequency;
                }
            }
        }
    }
}
