#include "world/level/levelgen/feature/Features.hpp"

#include <span>
#include <string>
#include <utility>

namespace perlin::server::bedrock {
    namespace {
        constexpr std::array<std::string_view, 5> kColors{"tube", "brain", "bubble", "fire", "horn"};

        // The value of a wall fan's direction state.
        int FanDirection(Direction side) {
            switch (side) {
            case Direction::East:
                return 1;
            case Direction::North:
                return 2;
            case Direction::South:
                return 3;
            default:
                return 0;
            }
        }
        void Shuffle(std::span<Direction> sides, MersenneTwister& random) {
            for (size_t left = sides.size(); left > 1; --left) {
                std::swap(sides[left - 1],
                          sides[static_cast<size_t>(random.NextInt(static_cast<int>(left)))]);
            }
        }
    }

    CoralReef::CoralReef() {
        const Blocks& all = Blocks::Get();
        for (size_t color = 0; color < kColors.size(); ++color) {
            const std::string name = std::string(kColors[color]) + "_coral";
            blocks[color] = all.Id(name + "_block");
            plants[color] = all.Flooded(all.Id(name));
            plants[kColors.size() + color] = all.Flooded(all.Id(name + "_fan"));
            for (size_t side = 0; side < kHorizontal.size(); ++side) {
                wallFans[color][side] =
                    all.Flooded(all.With(all.Id(name + "_wall_fan"), "coral_direction",
                                         static_cast<int32_t>(FanDirection(kHorizontal[side]))));
            }
        }
        for (size_t extra = 0; extra < pickles.size(); ++extra) {
            pickles[extra] =
                all.Flooded(all.With(all.Id("sea_pickle"), "cluster_count", static_cast<int32_t>(extra)));
        }
    }

    // One piece of coral.
    struct CoralReef::Growth {
        const CoralReef& reef;
        RegionView& view;
        MersenneTwister& random;
        BlockId block;

        // A block of coral under water, some with a plant on top or fans at the sides.
        bool Grow(const IVec3& p) const {
            if ((!view.Water(p) && !view.blocks.Is(view.Get(p), Tag::Corals)) || !view.Water(p.Up())) {
                return false;
            }
            view.Set(p, block);
            if (random.NextFloat() < 0.25f) {
                view.Set(p.Up(), reef.plants[static_cast<size_t>(random.NextInt(10))]);
            } else if (random.NextFloat() < 0.05f) {
                view.Set(p.Up(), reef.pickles[static_cast<size_t>(random.NextInt(4))]);
            }
            for (size_t side = 0; side < kHorizontal.size(); ++side) {
                if (random.NextFloat() < 0.2f) {
                    if (const IVec3 beside = p + Offset(kHorizontal[side]); view.Water(beside)) {
                        view.Set(beside, reef.wallFans[static_cast<size_t>(random.NextInt(5))][side]);
                    }
                }
            }
            return true;
        }

        void Tree(IVec3 p) const {
            for (int left = 1 + random.NextInt(3); left > 0; --left, p = p.Up()) {
                if (!Grow(p)) {
                    return;
                }
            }
            const int branches = 2 + random.NextInt(3);
            std::array<Direction, 4> sides = kHorizontal;
            Shuffle(sides, random);
            for (const Direction side : std::span(sides).first(static_cast<size_t>(branches))) {
                IVec3 at = p + Offset(side);
                const int length = 2 + random.NextInt(5);
                int straight = 0;
                for (int i = 0; i < length && Grow(at); ++i) {
                    ++straight;
                    at = at.Up();
                    if (i == 0 || (straight >= 2 && random.NextFloat() < 0.25f)) {
                        at = at + Offset(side);
                        straight = 0;
                    }
                }
            }
        }

        void Claw(const IVec3& p) const {
            if (!Grow(p)) {
                return;
            }
            const size_t facing = static_cast<size_t>(random.NextInt(4));
            const Direction ahead = kHorizontal[facing];
            const int fingers = 2 + random.NextInt(2);
            std::array<Direction, 3> sides{ahead, kHorizontal[(facing + 1) % 4],
                                           kHorizontal[(facing + 3) % 4]};
            Shuffle(sides, random);
            for (const Direction side : std::span(sides).first(static_cast<size_t>(fingers))) {
                IVec3 at = p + Offset(side);
                const int stem = 1 + random.NextInt(2);
                Direction bend = side;
                int length;
                if (side == ahead) {
                    length = 2 + random.NextInt(3);
                } else {
                    at = at.Up();
                    bend = random.NextInt(2) == 0 ? side : Direction::Up;
                    length = 3 + random.NextInt(3);
                }
                for (int i = 0; i < stem && Grow(at); ++i) {
                    at = at + Offset(bend);
                }
                at = (at - Offset(bend)).Up();
                for (int i = 0; i < length; ++i) {
                    at = at + Offset(ahead);
                    if (!Grow(at)) {
                        break;
                    }
                    if (random.NextFloat() < 0.25f) {
                        at = at.Up();
                    }
                }
            }
        }

        // The faces of a box without its edges, partly in the ground.
        void Mushroom(const IVec3& p) const {
            const int height = 3 + random.NextInt(3), width = 3 + random.NextInt(3),
                      depth = 3 + random.NextInt(3), sunk = 1 + random.NextInt(3);
            for (int x = 0; x <= width; ++x) {
                for (int y = 0; y <= height; ++y) {
                    for (int z = 0; z <= depth; ++z) {
                        const int borders =
                            (x == 0 || x == width) + (y == 0 || y == height) + (z == 0 || z == depth);
                        if (borders == 1 && random.NextFloat() >= 0.1f) {
                            Grow(p + IVec3{x, y - sunk, z});
                        }
                    }
                }
            }
        }
    };

    void CoralReef::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const int form = random.NextInt(3);
        const Growth growth{*this, view, random, blocks[static_cast<size_t>(random.NextInt(5))]};
        if (form == 0) {
            growth.Tree(p);
        } else if (form == 1) {
            growth.Claw(p);
        } else {
            growth.Mushroom(p);
        }
    }
}
