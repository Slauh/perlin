#include "world/level/levelgen/OreVein.hpp"
#include "world/level/levelgen/feature/Features.hpp"

#include <algorithm>
#include <string>
#include <tuple>

namespace perlin::server::bedrock {
    bool OreRequiresExposureCheck(MersenneTwister& random, double discardChance) {
        return discardChance > 0.0 && (discardChance >= 1.0 || random.NextFloat() < discardChance);
    }

    Ore::Ore(std::string_view name, int veinSize, float discardWhenExposed, Host host)
        : host(host), size(veinSize), discard(discardWhenExposed),
          stoneOre(Blocks::Get().Id("minecraft:" + std::string(name))),
          deepslateOre(host == Host::Both || host == Host::Stone
                           ? stoneOre
                           : Blocks::Get().Id("minecraft:deepslate_" + std::string(name))),
          stone({"stone", "granite", "diorite", "andesite"}), deepslate({"deepslate", "tuff"}) {
        if (host != Host::Legacy) {
            stone = BlockKinds({"stone"});
            deepslate = BlockKinds({"deepslate"});
        }
    }

    void Ore::Place(RegionView& view, const IVec3& p, MersenneTwister& random) const {
        const OreVein vein(random, p.x, p.y, p.z, size);
        std::vector<IVec3> tested;
        auto place = [&](int x, int y, int z) {
            const IVec3 q{x, y, z};
            if (!RegionView::Contains(q)) {
                return;
            }
            const BlockId old = view.Get(q);
            const bool deep = host != Host::Stone && deepslate.Contains(old);
            if (!deep && !stone.Contains(old)) {
                return;
            }
            // A block inside two spheres is tested once, also when its ore was discarded.
            if (discard > 0 && host == Host::Legacy) {
                if (std::ranges::any_of(tested, [&](const IVec3& seen) {
                        return seen == q;
                    })) {
                    return;
                }
                tested.push_back(q);
            }
            if (OreRequiresExposureCheck(random, discard) &&
                std::ranges::any_of(kAllDirections, [&](Direction d) {
                    return view.Air(q + Offset(d));
                })) {
                return;
            }
            view.Set(q, deep ? deepslateOre : stoneOre);
        };
        if (host == Host::Legacy || discard <= 0 || discard >= 1) {
            vein.ForEach(place);
            return;
        }
        // Fractional exposure draws depend on column order, even for overlapping spheres.
        tested.reserve(size * 4);
        vein.ForEach([&](int x, int y, int z) {
            tested.push_back({x, y, z});
        });
        std::ranges::sort(tested, {}, [](IVec3 q) {
            return std::tuple(q.x, q.z, q.y);
        });
        const auto end = std::unique(tested.begin(), tested.end());
        for (auto i = tested.begin(); i != end; ++i)
            place(i->x, i->y, i->z);
    }
}
