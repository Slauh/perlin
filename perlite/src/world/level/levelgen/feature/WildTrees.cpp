#include "world/level/levelgen/feature/RegionView.hpp"
#include "world/level/levelgen/feature/TreeSite.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace perlin::server::bedrock {
    namespace {
        // One layer of a cherry crown. The lowest layers also let a few leaves hang down.
        void PutCherryLayer(const TreeSite& site, const IVec3& p, int radius, bool frayed, bool hangs) {
            for (int x = -radius; x <= radius; ++x) {
                for (int z = -radius; z <= radius; ++z) {
                    const int dx = std::abs(x), dz = std::abs(z);
                    if (frayed && (dx == radius || dz == radius) && site.Percent(25.0f)) {
                        continue;
                    }
                    const bool corner = dx == radius && dz == radius;
                    if (radius >= 3 ? corner || (dx + dz > radius * 2 - 2 && site.Percent(50.0f))
                                    : corner && site.Percent(50.0f)) {
                        continue;
                    }
                    site.PutLeaves(p + IVec3{x, 0, z});
                }
            }
            if (!hangs) {
                return;
            }
            for (size_t side = 0; side < kTurns.size(); ++side) {
                const IVec3 along = Offset(kTurns[side]);
                const IVec3 edge = p.Down() + Offset(kTurns[(side + 3) % 4]) * radius;
                for (int n = -radius; n < radius; ++n) {
                    const IVec3 leaf = edge + along * n;
                    if (site.HasLeaves(leaf.Up()) && site.Percent(16.6666f) && site.PutLeaves(leaf) &&
                        site.Percent(33.3333f)) {
                        site.PutLeaves(leaf.Down());
                    }
                }
            }
        }

        void PutCherryCrown(const TreeSite& site, const IVec3& p) {
            PutCherryLayer(site, p.Up(2), 1, false, false);
            PutCherryLayer(site, p.Up(1), 2, false, false);
            PutCherryLayer(site, p, 3, false, false);
            PutCherryLayer(site, p.Down(), 3, true, true);
            PutCherryLayer(site, p.Down(2), 2, false, true);
        }

        // A branch that leaves the trunk at `start` and climbs. Returns the block above its end.
        IVec3 GrowCherryBranch(const TreeSite& site, const IVec3& p, int height, Direction way, int start,
                               bool longer) {
            const IVec3 step = Offset(way);
            const int end = height - 1 + site.DrawInclusive({-1, 0});
            const int length = site.DrawInclusive({2, 4});
            longer = longer || end < start;
            IVec3 log = p + step + IVec3{0, start, 0};
            site.PutLog(log, site.wood.Along(way));
            if (longer) {
                log = log + step;
                site.PutLog(log, site.wood.Along(way));
            }
            const IVec3 target = p + step * (length + longer) + IVec3{0, end, 0};
            const int climb = target.y > log.y ? 1 : -1;
            while (!(log == target)) {
                const int up = std::abs(target.y - log.y);
                const int away = std::abs(target.x - log.x) + std::abs(target.z - log.z);
                const float chance = static_cast<float>(up) / static_cast<float>(up + away);
                if (chance <= site.random.NextFloat() && away > 0) {
                    log = log + step;
                    site.PutLog(log, site.wood.Along(way));
                } else {
                    log.y += climb;
                    site.PutLog(log, site.wood.upright);
                }
            }
            return target.Up();
        }

        // What the roots of a mangrove go through.
        bool LetsRootsPass(const TreeSite& site, const IVec3& p) {
            static const BlockKinds soft{"mud", "mangrove_roots", "muddy_mangrove_roots"};
            return site.Takes(p) || site.Open(p) || soft.Contains(site.world.Get(p));
        }

        // Follows a root down to the ground. False when it gets too long.
        bool FindRoot(const TreeSite& site, const IVec3& trunk, const IVec3& from, Direction way, int depth,
                      std::vector<IVec3>& root) {
            constexpr int longest = 15, widest = 8;
            if (depth == longest || root.size() > static_cast<size_t>(longest)) {
                return false;
            }
            const IVec3 below = from.Down(), beside = from + Offset(way);
            const int distance =
                std::abs(trunk.x - from.x) + std::abs(trunk.y - from.y) + std::abs(trunk.z - from.z);
            std::array<IVec3, 2> next{below, below};
            size_t count = 1;
            if (distance > widest - 3 && distance <= widest) {
                if (site.random.NextFloat() < 0.2f) {
                    next[count++] = beside.Down();
                }
            } else if (distance <= widest && site.random.NextFloat() >= 0.2f && site.random.NextBoolean()) {
                next[0] = beside;
            }
            for (size_t i = 0; i < count; ++i) {
                if (!LetsRootsPass(site, next[i])) {
                    continue;
                }
                root.push_back(next[i]);
                if (!FindRoot(site, trunk, next[i], way, depth + 1, root)) {
                    return false;
                }
            }
            return true;
        }

        bool PutRoots(const TreeSite& site, const IVec3& p, const IVec3& trunk) {
            for (int y = p.y; y < trunk.y; ++y) {
                if (!LetsRootsPass(site, {p.x, y, p.z})) {
                    return false;
                }
            }
            std::vector<IVec3> roots{trunk.Down()};
            for (const Direction way : kHorizontal) {
                const IVec3 start = trunk + Offset(way);
                std::vector<IVec3> root;
                if (!FindRoot(site, trunk, start, way, 0, root) || root.empty() || root.size() > 15) {
                    return false;
                }
                roots.insert(roots.end(), root.begin(), root.end());
                roots.push_back(start);
            }
            const Blocks& blocks = Blocks::Get();
            const BlockId dry = blocks.Id("mangrove_roots"), muddy = blocks.Id("muddy_mangrove_roots");
            static const BlockKinds mud{"mud"};
            for (const IVec3& root : roots) {
                if (!LetsRootsPass(site, root)) {
                    continue;
                }
                if (mud.Contains(site.world.Get(root))) {
                    site.world.Set(root, muddy);
                    continue;
                }
                site.world.Set(root, site.Water(root) ? blocks.Flooded(dry) : dry);
                if (site.random.NextInt(2) == 0 && site.Air(root.Up())) {
                    site.world.Set(root.Up(), blocks.Id("moss_carpet"));
                }
            }
            return true;
        }

        void PutMangroveCrown(const TreeSite& site, const std::vector<IVec3>& ends, int propagules) {
            const auto spread = [&](int reach) {
                const int first = site.random.NextInt(reach);
                return first - site.random.NextInt(reach);
            };
            constexpr int radius = 3, height = 2;
            std::vector<IVec3> leaves;
            for (const IVec3& end : ends) {
                for (int n = 0; n < 70; ++n) {
                    site.random.Skip(1);
                    const int x = spread(radius), y = spread(height), z = spread(radius);
                    if (const IVec3 leaf = end + IVec3{x, y, z}; site.PutLog(leaf, site.wood.leaves)) {
                        leaves.push_back(leaf);
                    }
                }
            }
            for (size_t i = 1; i < leaves.size(); ++i) {
                std::swap(leaves[i], leaves[site.random.NextU32() % static_cast<uint32_t>(i + 1)]);
            }
            for (const IVec3& leaf : leaves) {
                for (const Direction side : kVineSides) {
                    if (site.random.NextInt(4) == 0) {
                        site.HangVine(leaf, side, 4);
                    }
                }
            }
            const Blocks& blocks = Blocks::Get();
            const BlockId propagule = blocks.With(blocks.Id("mangrove_propagule"), "hanging", true);
            std::vector<IVec3> hung;
            for (const IVec3& leaf : leaves) {
                const IVec3 below = leaf.Down();
                const bool crowded = std::ranges::any_of(hung, [&](const IVec3& other) {
                    const IVec3 away = other - below;
                    return std::abs(away.x) <= 1 && std::abs(away.y) <= 1 && std::abs(away.z) <= 1;
                });
                if (!crowded && site.random.NextInt(propagules) == 0 && site.Air(below) &&
                    site.Air(below.Down())) {
                    site.world.Set(below, propagule);
                    hung.push_back(below);
                }
            }
        }

        // One layer of a poplar crown, a diamond that reaches farther in two opposite quarters.
        void PutPoplarLayer(const TreeSite& site, const IVec3& p, int radius, bool top, bool flipped) {
            for (int x = -radius; x <= radius; ++x) {
                for (int z = -radius; z <= radius; ++z) {
                    if (top && (std::abs(x) == radius || std::abs(z) == radius)) {
                        continue;
                    }
                    const bool reaches = flipped ? x * z > 0 : x * z < 0;
                    const int hole = site.random.NextFloat() > 0.15f ? 0 : 1;
                    if (std::abs(x) + std::abs(z) <= radius + (reaches ? 1 : top ? -1 : 0) - hole) {
                        site.PutLeaves(p + IVec3{x, 0, z});
                    }
                }
            }
        }

        void PutPoplarCrown(const TreeSite& site, const IVec3& p) {
            const int pick = site.random.NextInt(12);
            const int radius = pick < 5 ? 4 : pick < 10 ? 5 : pick < 11 ? 6 : 7;
            const int height = site.DrawInclusive({5, 6});
            const bool flipped = site.random.NextBoolean();
            const auto layer = [&](int y, int reach) {
                PutPoplarLayer(site, p.Up(y), reach, y >= height - 2, flipped);
            };
            layer(height - 1, radius - 2);
            layer(height - 2, radius - 1);
            layer(height - 3, radius - 1);
            for (int y = height - 4; y >= 1; --y) {
                layer(y, radius);
            }
            for (int n = 4 - radius; n <= radius - 4; ++n) {
                for (const auto& [log, block] : {std::pair{IVec3{n, height - 4, 0}, site.wood.alongX},
                                                 std::pair{IVec3{0, height - 4, n}, site.wood.alongZ}}) {
                    if (site.Takes(p + log)) {
                        site.world.Set(p + log, block);
                    }
                }
            }
            layer(0, radius - 1);
            layer(-1, 2);
        }
    }

    Grown GrowCherry(const TreeSite& site, const IVec3& p) {
        const int height = 7 + site.random.NextInt(2);
        if (!site.HasRoom(p, height)) {
            return {};
        }
        site.PutDirt(p.Down());
        enum { OneBranch, TwoBranches, TwoBranchesAndTop };
        const int shape = site.random.NextInt(30) / 10;
        const int first = height - 1 + site.DrawInclusive({-4, -3});
        const int other = height - 1 + site.Draw({-4, -3});
        const int second = other + (first <= other ? 1 : 0);
        const auto turn = static_cast<size_t>(site.random.NextInt(4));
        const int trunk = shape == TwoBranchesAndTop ? height
                          : shape == TwoBranches     ? std::max(first, second) + 1
                                                     : first + 1;
        for (int y = 0; y < trunk; ++y) {
            site.PutLog(p.Up(y), site.wood.upright);
        }
        std::vector<IVec3> ends;
        if (shape == TwoBranchesAndTop) {
            ends.push_back(p.Up(trunk));
        }
        ends.push_back(GrowCherryBranch(site, p, height, kTurns[turn], first, first < trunk - 1));
        if (shape != OneBranch) {
            ends.push_back(
                GrowCherryBranch(site, p, height, kTurns[(turn + 2) % 4], second, second < trunk - 1));
        }
        for (const IVec3& end : ends) {
            PutCherryCrown(site, end);
        }
        return p;
    }

    Grown GrowMangrove(const TreeSite& site, const IVec3& p, bool tall) {
        const int height = tall ? site.DrawHeight(4, 2, 10) : site.DrawHeight(2, 2, 5);
        const IVec3 trunk = p.Up(site.Draw(tall ? Range{5, 8} : Range{1, 4}));
        if (!site.HasRoom(p, trunk.y - p.y + height) || !PutRoots(site, p, trunk)) {
            return {};
        }
        std::vector<IVec3> ends;
        for (int y = 0; y < height; ++y) {
            const IVec3 log = trunk.Up(y);
            if (site.PutLog(log, site.wood.upright) && y < height - 1 && site.random.NextBoolean()) {
                static constexpr std::array ways{Direction::North, Direction::South, Direction::West,
                                                 Direction::East};
                const IVec3 step = Offset(ways[static_cast<size_t>(site.random.NextInt(4))]);
                const int longer = site.DrawInclusive({0, 1}), shorter = site.DrawInclusive({0, 1});
                int steps = site.DrawInclusive(tall ? Range{1, 6} : Range{1, 4});
                IVec3 branch = log;
                int top = log.y;
                for (int rise = std::max(longer - shorter - 1, 0); rise < height && steps > 0;
                     ++rise, --steps) {
                    if (rise == 0) {
                        continue;
                    }
                    branch = branch + step;
                    branch.y = log.y + rise;
                    top = branch.y + site.PutLog(branch, site.wood.upright);
                    ends.push_back(branch);
                }
                if (top - log.y > 1) {
                    ends.push_back({branch.x, top, branch.z});
                    ends.push_back({branch.x, top - 2, branch.z});
                }
            }
        }
        ends.push_back(trunk.Up(height));
        PutMangroveCrown(site, ends, tall ? 7 : 4);
        return p;
    }

    void PutShelfMushroom(const TreeSite& site, const IVec3& log) {
        if (site.random.NextInt(4) != 0) {
            return;
        }
        static constexpr std::array sides{Direction::North, Direction::South, Direction::West,
                                          Direction::East};
        const Blocks& blocks = Blocks::Get();
        const BlockId shelf = blocks.Id("shelf_mushroom");
        const Direction side = sides[static_cast<size_t>(site.random.NextInt(4))];
        const IVec3 p = log + Offset(side);
        const auto taken = [&](const IVec3& at) {
            return blocks.SameKind(site.world.Get(at), shelf);
        };
        const bool crowded = std::ranges::any_of(kAllDirections, [&](Direction way) {
            return taken(p + Offset(way)) || taken(log + Offset(way));
        });
        const std::string* axis = blocks.Text(site.world.Get(log), "pillar_axis");
        const bool cut = axis && *axis != "y" && site.world.Get(log) == site.wood.Along(side);
        if (shelf == kAirId || crowded || cut || !site.Air(p)) {
            return;
        }
        const BlockId grown = blocks.With(shelf, "growth", static_cast<int32_t>(site.random.NextInt(2)));
        site.world.Set(p,
                       blocks.With(grown, "minecraft:cardinal_direction", std::string(DirectionName(side))));
    }

    Grown GrowPoplar(const TreeSite& site, const IVec3& p) {
        const int height = site.Draw({7, 11});
        if (!site.HasRoom(p, height)) {
            return {};
        }
        site.PutDirt(p.Down());
        for (int y = 0; y < height; ++y) {
            if (const IVec3 log = p.Up(y); site.Takes(log)) {
                site.world.Set(log, site.wood.upright);
            }
            PutShelfMushroom(site, p.Up(y));
        }
        std::array ways{Direction::North, Direction::East, Direction::South, Direction::West};
        for (uint32_t last = 1; last < ways.size(); ++last) {
            std::swap(ways[last], ways[site.random.NextU32() % (last + 1)]);
        }
        const IVec3 crown = p.Up(height - 4);
        const int branches = site.DrawInclusive({1, 4});
        for (int n = 0; n < branches; ++n) {
            const Direction way = ways[static_cast<size_t>(n)];
            if (const IVec3 log = crown.Down() + Offset(way); site.Takes(log)) {
                site.world.Set(log, site.wood.Along(way));
            }
        }
        PutPoplarCrown(site, crown);
        return p;
    }
}
