#include "world/level/levelgen/bedrock/OverworldNoise.hpp"
#include "world/level/levelgen/feature/Features.hpp"

#include <bit>
#include <cmath>
#include <string>

namespace perlin::server::bedrock {
    namespace {
        constexpr int kReach = 16;
        constexpr int kCrackOffset = 2;

        // The game's own approximation shapes the walls.
        float InverseRoot(float v) {
            const float guess = std::bit_cast<float>(0x5F3759DFu - (std::bit_cast<uint32_t>(v) >> 1));
            return ((v * -0.5f) * guess * guess + 1.5f) * guess;
        }
        float Pull(const IVec3& p, const IVec3& to, int offset) {
            const IVec3 d = p - to;
            return InverseRoot(static_cast<float>(d.x * d.x + d.y * d.y + d.z * d.z) +
                               static_cast<float>(offset));
        }
        // 0, 1, ... kReach, then -1, -2, ... -kReach.
        int Outward(int step) {
            return step <= kReach ? step : kReach - step;
        }
    }

    Geode::Geode(bool java) : roughness(java ? 0.05f : 0.025f), largestWall(java ? 6.0f : 7.0f) {
        const Blocks& all = Blocks::Get();
        amethyst = all.Id("amethyst_block");
        budding = all.Id("budding_amethyst");
        calcite = all.Id("calcite");
        basalt = all.Id("smooth_basalt");
        const std::array kinds{"amethyst_cluster", "large_amethyst_bud", "medium_amethyst_bud",
                               "small_amethyst_bud"};
        for (size_t kind = 0; kind < kinds.size(); ++kind) {
            for (const Direction side : kAllDirections) {
                buds[kind][static_cast<size_t>(side)] =
                    all.With(all.Id(kinds[kind]), "minecraft:block_face", std::string(DirectionName(side)));
            }
        }
    }

    void Geode::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        static const BlockKinds unfit{"bedrock", "ice", "packed_ice", "blue_ice"};
        struct Point {
            IVec3 at;
            int offset;
        };
        const int count = 3 + random.NextInt(2);
        const NormalNoise noise(random, -4, std::array{1.0});
        const float spread = static_cast<float>(count) / largestWall;
        const auto wall = [](float thickness) {
            return 1.0f / std::sqrt(thickness);
        };
        const float hollow = wall(1.7f), inner = wall(spread + 2.2f), middle = wall(spread + 3.2f),
                    outer = wall(spread + 4.2f);
        const float opening = wall(random.NextFloat() * 0.5f + 2.0f + (count > 3 ? spread : 0.0f));
        const bool cracked = random.NextFloat() < 0.95f;

        std::vector<Point> points;
        int misses = 0;
        for (int i = 0; i < count; ++i) {
            const int x = 4 + random.NextInt(3), y = 4 + random.NextInt(3), z = 4 + random.NextInt(3);
            const IVec3 at = p + IVec3{x, y, z};
            const BlockId there = view.Get(at);
            if ((view.Air(at) || view.blocks.Entry(there).liquid || unfit.Contains(there)) && ++misses > 1) {
                return;
            }
            points.push_back({at, 1 + random.NextInt(2)});
        }
        std::vector<IVec3> crack;
        if (cracked) {
            const int side = random.NextInt(4), away = count * 2 + 1;
            for (const int up : {7, 5, 1}) {
                crack.push_back(
                    p + IVec3{side == 0 || side == 2 ? away : 0, up, side == 1 || side == 2 ? away : 0});
            }
        }

        const auto put = [&](const IVec3& at, BlockId block) {
            if (!view.blocks.Is(view.Get(at), Tag::FeaturesCannotReplace)) {
                view.Replace(at, block);
            }
        };
        std::vector<IVec3> sites;
        const auto shape = [&](const IVec3& at) {
            const float bump =
                noise.Value(static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)) *
                roughness;
            float body = static_cast<float>(count) * bump;
            for (const Point& point : points) {
                body += Pull(at, point.at, point.offset);
            }
            if (body < outer) {
                return;
            }
            float open = static_cast<float>(crack.size()) * bump;
            for (const IVec3& to : crack) {
                open += Pull(at, to, kCrackOffset);
            }
            if (body >= hollow || (cracked && open >= opening)) {
                put(at, kAirId);
            } else if (body >= inner) {
                const bool grows = random.NextFloat() < 0.083f;
                put(at, grows ? budding : amethyst);
                if (grows && random.NextFloat() < 0.35f) {
                    sites.push_back(at);
                }
            } else {
                put(at, body >= middle ? calcite : basalt);
            }
        };
        for (int x = 0; x <= 2 * kReach; ++x) {
            for (int y = 0; y <= 2 * kReach; ++y) {
                for (int z = -kReach; z <= kReach; ++z) {
                    shape(p + IVec3{Outward(x), Outward(y), z});
                }
            }
        }
        for (const IVec3& site : sites) {
            const auto& kind = buds[static_cast<size_t>(random.NextInt(4))];
            for (const Direction side : {Direction::Up, Direction::Down, Direction::North, Direction::South,
                                         Direction::West, Direction::East}) {
                const IVec3 at = site + Offset(side);
                if (view.Air(at) || view.Water(at)) {
                    view.Replace(at, kind[static_cast<size_t>(side)]);
                    break;
                }
            }
        }
    }
}
