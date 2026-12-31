#include "world/level/levelgen/feature/Features.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace perlin::server::bedrock {
    void PaleMoss::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        static const BlockKinds replaceable{"dirt",        "coarse_dirt",    "podzol",    "dirt_with_roots",
                                            "grass_block", "mycelium",       "stone",     "granite",
                                            "diorite",     "andesite",       "deepslate", "tuff",
                                            "moss_block",  "pale_moss_block"};
        constexpr int reach = 5;
        const Blocks& blocks = view.blocks;
        const BlockId moss = blocks.Id("pale_moss_block");
        const int radiusX = 2 + random.NextInt(2);
        const int radiusZ = 2 + random.NextInt(2);
        std::vector<IVec3> covered;
        for (int x = -radiusX - 1; x <= radiusX + 1; ++x) {
            for (int z = -radiusZ - 1; z <= radiusZ + 1; ++z) {
                const bool edgeX = std::abs(x) > radiusX, edgeZ = std::abs(z) > radiusZ;
                if ((edgeX && edgeZ) || ((edgeX || edgeZ) && random.NextFloat() > 0.75f)) {
                    continue;
                }
                IVec3 above = p + IVec3{x, 0, z};
                for (int n = 0; n < reach && view.Air(above); ++n) {
                    above = above.Down();
                }
                for (int n = 0; n < reach && !view.Air(above); ++n) {
                    above = above.Up();
                }
                const BlockId ground = view.Get(above.Down());
                if (view.Air(above) && blocks.Entry(ground).full && replaceable.Contains(ground)) {
                    view.Set(above.Down(), moss);
                    covered.push_back(above);
                }
            }
        }
        const BlockId carpet = blocks.Id("pale_moss_carpet"), grass = blocks.Id("short_grass");
        const BlockId lower = blocks.With(blocks.Id("tall_grass"), "upper_block_bit", false);
        for (const IVec3& at : covered) {
            if (random.NextFloat() >= 0.3f) {
                continue;
            }
            const int pick = random.NextInt(60);
            if (!view.Air(at)) {
                continue;
            }
            if (pick < 25) {
                view.Set(at, MossCarpet::Get().UpdateShape(view, carpet, at));
            } else if (pick < 50) {
                view.Set(at, grass);
            } else if (view.Air(at.Up())) {
                view.Set(at, lower);
                view.Set(at.Up(), blocks.With(lower, "upper_block_bit", true));
            }
        }
    }

    void HangPaleMoss(RegionView& view, const IVec3& p, MersenneTwister& random) {
        static const BlockKinds tree{"pale_oak_leaves", "pale_oak_log"};
        const BlockId strand = view.blocks.With(view.blocks.Id("pale_hanging_moss"), "tip", false);
        const BlockId tip = view.blocks.With(strand, "tip", true);
        for (int n = 0; n < 20; ++n) {
            const int x = random.NextInt(8) - 4;
            const int z = random.NextInt(8) - 4;
            IVec3 top = p + IVec3{x, 0, z};
            if (!view.Air(top)) {
                continue;
            }
            for (int up = 0; up < 11 && view.Air(top.Up()); ++up) {
                top = top.Up();
            }
            if (!tree.Contains(view.Get(top.Up()))) {
                continue;
            }
            // Each length is half as likely as the one before.
            int length = 1;
            for (int roll = random.NextInt(255), weight = 128; roll >= weight; weight /= 2) {
                roll -= weight;
                ++length;
            }
            for (int y = 0; y < length; ++y) {
                const IVec3 at = top.Down(y);
                const bool last = y == length - 1 || !view.Air(at.Down());
                view.Set(at, last ? tip : strand);
                random.Skip(1);
                if (last) {
                    break;
                }
            }
        }
    }

    void PutCreakingHeart(RegionView& view, const IVec3& p) {
        const Blocks& blocks = view.blocks;
        const BlockId log = blocks.Id("pale_oak_log");
        const auto wood = [&](const IVec3& at) {
            return blocks.SameKind(view.Get(at), log);
        };
        for (int y = 1; y <= 9; ++y) {
            for (int x = 0; x <= 2; ++x) {
                for (int z = 0; z <= 2; ++z) {
                    const IVec3 at = p + IVec3{x, y, z};
                    const auto sides = std::ranges::count_if(kAllDirections, [&](Direction side) {
                        return wood(at + Offset(side));
                    });
                    if (wood(at) && sides >= 4) {
                        view.Set(at, blocks.IdWith("creaking_heart",
                                                   {{"creaking_heart_state", std::string("dormant")},
                                                    {"natural", true}}));
                        return;
                    }
                }
            }
        }
    }

    void Eyeblossoms::Place(RegionView& view, const IVec3& corner, MersenneTwister& random) const {
        const BlockId flower = view.blocks.Id("closed_eyeblossom");
        const auto offset = [&] {
            return static_cast<int>(std::round(random.NextFloat() * 16.0f)) - 8;
        };
        for (int patch = 0; patch < 5; ++patch) {
            const int x = corner.x + offset();
            const int z = corner.z + offset();
            if (random.NextInt(8) != 0) {
                continue;
            }
            for (int n = 0; n < 5; ++n) {
                const int px = x + 4 + Spread(random, 4);
                const int pz = z + 4 + Spread(random, 4);
                const IVec3 at{px, view.Terrain(px, pz), pz};
                if (view.Air(at) && CanSurvive(view, flower, at)) {
                    view.Set(at, flower);
                }
            }
        }
    }
}
