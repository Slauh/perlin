#include "world/level/levelgen/feature/Trees.hpp"

#include "world/level/levelgen/feature/TreeSite.hpp"

#include <algorithm>
#include <cmath>
#include <variant>
#include <vector>

namespace perlin::server::bedrock {
    namespace {
        // Layers of leaves from `lowest` to `highest`, counted from the block above the trunk.
        struct RoundCrown {
            int lowest = -3, highest = 0;
            int narrowest = 1;
            int layersPerBlock = 2;
            bool cutsTop = true;
            bool vines = false;
        };
        struct SpruceCrown {
            Range lower{1, 3}, upper{0, 3}, widest{2, 4};
        };
        struct PineCrown {
            Range height{3, 5};
        };
        struct PlainTree {
            Range height;
            std::variant<RoundCrown, SpruceCrown, PineCrown> crown;
            Range extra{};
            float vines = 0.0f;
            int maxDepth = 0;
        };

        void Hang(const TreeSite& site, const RoundCrown& crown, const IVec3& top) {
            for (int y = crown.lowest; y <= crown.highest; ++y) {
                const int radius = crown.narrowest + (crown.highest - y) / crown.layersPerBlock;
                for (int x = -radius; x <= radius; ++x) {
                    for (int z = -radius; z <= radius; ++z) {
                        const IVec3 leaves = top + IVec3{x, y, z};
                        if (!site.HasLeaves(leaves)) {
                            continue;
                        }
                        for (const Direction side : kVineSides) {
                            if (site.random.NextInt(4) == 0) {
                                site.HangVine(leaves, side, 4);
                            }
                        }
                    }
                }
            }
        }

        bool Grow(const TreeSite& site, const RoundCrown& crown, const IVec3&, const IVec3& top) {
            bool placed = false;
            for (int y = crown.lowest; y <= crown.highest; ++y) {
                const int radius =
                    crown.narrowest + crown.highest / crown.layersPerBlock - y / crown.layersPerBlock;
                for (int x = -radius; x <= radius; ++x) {
                    for (int z = -radius; z <= radius; ++z) {
                        const bool corner = std::abs(x) == radius && std::abs(z) == radius;
                        if (corner &&
                            ((crown.cutsTop && y == crown.highest) || site.random.NextInt(2) == 0)) {
                            continue;
                        }
                        placed = site.PushLeaves(top + IVec3{x, y, z}) || placed;
                    }
                }
            }
            if (crown.vines) {
                Hang(site, crown, top);
            }
            return placed;
        }

        // A square without its corners.
        template <class Put> void Layer(const IVec3& p, int radius, Put put) {
            for (int x = -radius; x <= radius; ++x) {
                for (int z = -radius; z <= radius; ++z) {
                    if (radius == 0 || std::abs(x) != radius || std::abs(z) != radius) {
                        put(p + IVec3{x, 0, z});
                    }
                }
            }
        }

        bool Grow(const TreeSite& site, const SpruceCrown& crown, const IVec3& base, const IVec3& top) {
            const int lower = site.Draw(crown.lower), upper = site.Draw(crown.upper);
            const int widest = site.Draw(crown.widest);
            const int range = crown.widest.max - crown.widest.min;
            int radius = site.random.NextInt(range), limit = range - 1, narrowest = 0;
            bool placed = false;
            for (int y = top.y + upper; y >= base.y + lower; --y) {
                Layer({top.x, y, top.z}, radius, [&](const IVec3& p) {
                    placed = site.PushLeaves(p) || placed;
                });
                if (radius >= limit) {
                    radius = narrowest;
                    narrowest = 1;
                    limit = std::min(limit + 1, widest);
                } else {
                    ++radius;
                }
            }
            return placed;
        }

        bool Grow(const TreeSite& site, const PineCrown& crown, const IVec3&, const IVec3& top) {
            const int height = site.Draw(crown.height);
            const int widest = 1 + site.random.NextInt(height + 1);
            int radius = 0;
            bool placed = false;
            for (int y = 1; y >= 1 - height; --y) {
                Layer(top.Up(y), radius, [&](const IVec3& p) {
                    placed = site.PutLeaves(p) || placed;
                });
                if (y == 2 - height && radius > 0) {
                    --radius;
                } else if (radius < widest) {
                    ++radius;
                }
            }
            return placed;
        }

        Grown GrowPlain(const TreeSite& site, IVec3 p, const PlainTree& tree) {
            const int height = site.Draw(tree.height);
            for (int depth = 0; depth < tree.maxDepth && site.Takes(p.Down()); ++depth) {
                p = p.Down();
            }
            if (!site.HasRoom(p, height)) {
                return {};
            }
            const int logs = height + site.Draw(tree.extra);
            Grown top;
            for (int y = 0; y < logs; ++y) {
                const IVec3 log = p.Up(y);
                if (!site.Takes(log)) {
                    continue;
                }
                site.world.Set(log, site.wood.upright);
                site.HangVines(log, tree.vines);
                top = log.Up();
            }
            if (!top || !std::visit(
                            [&](const auto& crown) {
                                return Grow(site, crown, p, *top);
                            },
                            tree.crown)) {
                return {};
            }
            site.PutDirt(p.Down());
            return top;
        }

        // Visits the cells of a straight line until `visit` returns false.
        template <class Visit> bool Line(const IVec3& from, const IVec3& way, Visit visit) {
            const int steps = std::max({std::abs(way.x), std::abs(way.y), std::abs(way.z)});
            const auto along = [steps](int distance, int step) {
                return static_cast<int>(static_cast<float>(step) *
                                            (static_cast<float>(distance) / static_cast<float>(steps)) +
                                        0.5f);
            };
            for (int step = 0; steps > 0 && step <= steps; ++step) {
                if (!visit(from, IVec3{along(way.x, step), along(way.y, step), along(way.z, step)})) {
                    return false;
                }
            }
            return true;
        }

        Grown GrowFancyOak(const TreeSite& site, const IVec3& p) {
            constexpr int shortest = 5, variance = 12, crownHeight = 4;
            constexpr int foliage = (variance + 1) / 3;
            int height = shortest + site.random.NextInt(variance);
            if (!site.world.Reaches(p.y - 1) || !site.world.Reaches(p.y + height + crownHeight) ||
                !site.CarriesTree(p.Down())) {
                return {};
            }
            for (int y = 0; y < height; ++y) {
                if (site.PassesThrough(p.Up(y))) {
                    continue;
                }
                if (y <= shortest) {
                    return {};
                }
                height = y;
            }

            struct Branch {
                IVec3 end;
                int startY;
            };
            const auto size = static_cast<float>(height);
            const int trunk = std::min(static_cast<int>(0.618f * size), height - 1);
            const float share = size / static_cast<float>(variance + 1);
            const int perLayer = std::max(1, static_cast<int>(share * share + 1.382f));
            const auto clear = [&](const IVec3& from, const IVec3& offset) {
                return site.PassesThrough(from + offset);
            };
            std::vector<Branch> branches{{p.Up(height - foliage), p.y + trunk}};
            const float half = 0.5f * size;
            for (int layer = height - foliage; layer >= 0 && 0.3f * size <= static_cast<float>(layer);
                 --layer) {
                const float offset = half - static_cast<float>(layer);
                const float radius =
                    half > std::abs(offset) ? std::sqrt(half * half - offset * offset) * 0.5f : 0.0f;
                for (int n = 0; n < perLayer; ++n) {
                    const float reach = (site.random.NextFloat() + 0.328f) * radius;
                    const float turn = site.random.NextFloat();
                    const float angle = ((turn + turn) * 3.1415927f) * 10430.378f;
                    const IVec3 end = p + IVec3{static_cast<int>(reach * Sine(angle) + 0.5f), layer - 1,
                                                static_cast<int>(Sine(angle + 16384.0f) * reach + 0.5f)};
                    const int dx = p.x - end.x, dz = p.z - end.z;
                    const auto distance = static_cast<int>(std::sqrt(static_cast<double>(dx * dx + dz * dz)));
                    const float start = static_cast<float>(end.y) - static_cast<float>(distance) * 0.381f;
                    const int startY = std::min(p.y + trunk, static_cast<int>(start));
                    const IVec3 from{p.x, startY, p.z};
                    if (Line(end, {0, foliage, 0}, clear) && Line(from, end - from, clear)) {
                        branches.push_back({end, startY});
                    }
                }
            }

            for (const Branch& branch : branches) {
                for (int y = 0; y < crownHeight; ++y) {
                    const int radius = y == 0 || y == crownHeight - 1 ? 2 : 3;
                    for (int x = -radius; x <= radius; ++x) {
                        for (int z = -radius; z <= radius; ++z) {
                            const float dx = static_cast<float>(std::abs(x)) + 0.5f;
                            const float dz = static_cast<float>(std::abs(z)) + 0.5f;
                            if (dx * dx + dz * dz <= static_cast<float>(radius * radius)) {
                                site.PutLeaves(branch.end + IVec3{x, y, z});
                            }
                        }
                    }
                }
            }
            const auto logs = [&](const IVec3& from, const IVec3& offset) {
                const int dx = std::abs(offset.x), dz = std::abs(offset.z);
                site.world.Set(from + offset, dx == 0 && dz == 0 ? site.wood.upright
                                              : dx >= dz         ? site.wood.alongX
                                                                 : site.wood.alongZ);
                return true;
            };
            Line(p, {0, trunk, 0}, logs);
            for (const Branch& branch : branches) {
                if (static_cast<float>(branch.startY - p.y) >= 0.2f * size) {
                    const IVec3 from{p.x, branch.startY, p.z};
                    Line(from, branch.end - from, logs);
                }
            }
            return p;
        }

        bool PutMushroom(const TreeSite& site, const IVec3& log, std::string_view mushroom) {
            if (!site.Air(log.Up()) || !site.Solid(log)) {
                return false;
            }
            site.world.Set(log.Up(), Blocks::Get().Id(mushroom));
            return true;
        }

        void DecorateFallenLog(const TreeSite& site, const IVec3& log, bool poplar) {
            if (poplar) {
                if (site.random.NextInt(2) == 0) {
                    PutShelfMushroom(site, log);
                } else if (site.Percent(50.0f)) {
                    PutMushroom(site, log, "brown_mushroom");
                }
            } else if (site.random.NextInt(10) == 0) {
                if (!site.Percent(50.0f) || !PutMushroom(site, log, "brown_mushroom")) {
                    PutMushroom(site, log, "red_mushroom");
                }
            }
        }

        struct FallenTree {
            Range length;
            Range extra{};
            float vines = 0.0f;
            bool poplar = false;
        };

        // A stump and a log that lies two or three blocks away.
        Grown GrowFallen(const TreeSite& site, const IVec3& p, const FallenTree& tree) {
            const int length = site.Draw(tree.length);
            if (!site.HasRoom(p, length)) {
                return {};
            }
            const int logs = length + site.Draw(tree.extra) - 2;
            static constexpr std::array ways{Direction::North, Direction::South, Direction::West,
                                             Direction::East};
            const Direction way = ways[static_cast<size_t>(site.random.NextInt(4))];
            const IVec3 step = Offset(way);
            IVec3 start = p.Up() + step * (site.random.NextInt(2) + 2);
            while (site.world.Reaches(start.y - 1) && site.Open(start.Down())) {
                start = start.Down();
            }
            bool fits = true;
            int hanging = 0;
            for (int n = 0; n < logs; ++n) {
                const IVec3 log = start + step * n;
                hanging = site.Solid(log.Down()) ? 0 : hanging + 1;
                fits = fits && site.Open(log) && hanging <= 2;
            }
            for (int n = 0; fits && n < logs; ++n) {
                const IVec3 log = start + step * n;
                site.world.Set(log, site.wood.Along(way));
                DecorateFallenLog(site, log, tree.poplar);
            }
            const bool stump = site.Takes(p);
            if (stump) {
                site.world.Set(p, site.wood.upright);
                site.HangVines(p, tree.vines);
            }
            site.PutDirt(p.Down());
            return stump ? Grown(p) : Grown();
        }

        const Wood& WoodOf(TreeKind kind) {
            static const Wood oak("oak_log", "oak_leaves"), birch("birch_log", "birch_leaves"),
                spruce("spruce_log", "spruce_leaves"), jungle("jungle_log", "jungle_leaves"),
                bush("jungle_log", "oak_leaves"), acacia("acacia_log", "acacia_leaves"),
                cherry("cherry_log", "cherry_leaves"), darkOak("dark_oak_log", "dark_oak_leaves"),
                paleOak("pale_oak_log", "pale_oak_leaves"), mangrove("mangrove_log", "mangrove_leaves"),
                redPoplar("poplar_log", "red_poplar_leaves"),
                orangePoplar("poplar_log", "orange_poplar_leaves"),
                yellowPoplar("poplar_log", "yellow_poplar_leaves");
            switch (kind) {
            case TreeKind::Oak:
            case TreeKind::OakWithVines:
            case TreeKind::FancyOak:
            case TreeKind::SwampOak:
            case TreeKind::FallenOak:
                return oak;
            case TreeKind::Birch:
            case TreeKind::TallBirch:
            case TreeKind::FallenBirch:
            case TreeKind::FallenTallBirch:
                return birch;
            case TreeKind::Spruce:
            case TreeKind::SpruceWithVines:
            case TreeKind::MountainSpruce:
            case TreeKind::GiantSpruce:
            case TreeKind::FallenSpruce:
            case TreeKind::Pine:
            case TreeKind::MountainPine:
            case TreeKind::GiantPine:
                return spruce;
            case TreeKind::Jungle:
            case TreeKind::PlantedJungle:
            case TreeKind::PlantedJungleWithVines:
            case TreeKind::GiantJungle:
            case TreeKind::FallenJungle:
                return jungle;
            case TreeKind::JungleBush:
                return bush;
            case TreeKind::Acacia:
                return acacia;
            case TreeKind::Cherry:
                return cherry;
            case TreeKind::DarkOak:
            case TreeKind::DarkOakWithVines:
                return darkOak;
            case TreeKind::PaleOak:
                return paleOak;
            case TreeKind::Mangrove:
            case TreeKind::TallMangrove:
                return mangrove;
            case TreeKind::RedPoplar:
                return redPoplar;
            case TreeKind::OrangePoplar:
            case TreeKind::FallenPoplar:
                return orangePoplar;
            case TreeKind::YellowPoplar:
                return yellowPoplar;
            }
            return oak;
        }

        Cover CoverOf(TreeKind kind) {
            switch (kind) {
            case TreeKind::SwampOak:
                return Cover::Water;
            case TreeKind::DarkOakWithVines:
                return Cover::Nothing;
            case TreeKind::PaleOak:
                return Cover::PaleGarden;
            case TreeKind::Mangrove:
            case TreeKind::TallMangrove:
                return Cover::Mangrove;
            case TreeKind::RedPoplar:
            case TreeKind::OrangePoplar:
            case TreeKind::YellowPoplar:
            case TreeKind::FallenPoplar:
                return Cover::Poplar;
            default:
                return Cover::Ground;
            }
        }

        BlockId SoilOf(TreeKind kind) {
            switch (kind) {
            case TreeKind::MountainSpruce:
            case TreeKind::MountainPine:
                return Blocks::Get().Id("snow");
            case TreeKind::Jungle:
            case TreeKind::JungleBush:
            case TreeKind::GiantJungle:
                return Blocks::Get().Id("clay");
            default:
                return kAirId;
            }
        }
    }

    std::optional<IVec3> GrowTree(TreeKind kind, BlockEditor& world, const IVec3& at,
                                  MersenneTwister& random) {
        const Wood& wood = WoodOf(kind);
        if (wood.upright == kAirId || wood.leaves == kAirId) {
            return {};
        }
        const TreeSite site(world, random, wood, CoverOf(kind), SoilOf(kind));
        const auto plain = [&](const PlainTree& tree) {
            return GrowPlain(site, at, tree);
        };
        const auto fallen = [&](const FallenTree& tree) {
            return GrowFallen(site, at, tree);
        };
        switch (kind) {
        case TreeKind::Oak:
            return plain({.height = {4, 7}, .crown = RoundCrown{}});
        case TreeKind::OakWithVines:
            return plain({.height = {4, 7}, .crown = RoundCrown{}, .vines = 100.0f});
        case TreeKind::FancyOak:
            return GrowFancyOak(site, at);
        case TreeKind::SwampOak:
            return plain(
                {.height = {5, 9}, .crown = RoundCrown{.narrowest = 2, .vines = true}, .maxDepth = 2});
        case TreeKind::FallenOak:
            return fallen({.length = {4, 7}, .vines = 75.0f});
        case TreeKind::Birch:
            return plain({.height = {5, 8}, .crown = RoundCrown{}});
        case TreeKind::TallBirch:
            return plain({.height = {5, 8}, .crown = RoundCrown{}, .extra = {0, 7}});
        case TreeKind::FallenBirch:
            return fallen({.length = {5, 8}});
        case TreeKind::FallenTallBirch:
            return fallen({.length = {5, 8}, .extra = {0, 7}});
        case TreeKind::Spruce:
        case TreeKind::MountainSpruce:
            return plain({.height = {6, 10}, .crown = SpruceCrown{}, .extra = {-2, 1}});
        case TreeKind::SpruceWithVines:
            return plain({.height = {6, 10}, .crown = SpruceCrown{}, .extra = {-2, 1}, .vines = 100.0f});
        case TreeKind::GiantSpruce:
            return GrowGiantConifer(site, at, {13, 18});
        case TreeKind::FallenSpruce:
            return fallen({.length = {6, 10}});
        case TreeKind::Pine:
        case TreeKind::MountainPine:
            return plain({.height = {7, 12}, .crown = PineCrown{}});
        case TreeKind::GiantPine:
            return GrowGiantConifer(site, at, {3, 8});
        case TreeKind::Jungle:
            return plain({.height = {4, 11}, .crown = RoundCrown{.vines = true}, .vines = 33.33f});
        case TreeKind::PlantedJungle:
            return plain({.height = {4, 11}, .crown = RoundCrown{}});
        case TreeKind::PlantedJungleWithVines:
            return plain({.height = {4, 11}, .crown = RoundCrown{}, .vines = 100.0f});
        case TreeKind::JungleBush:
            return plain(
                {.height = {1, 2},
                 .crown = RoundCrown{
                     .lowest = -1, .highest = 1, .narrowest = 0, .layersPerBlock = 1, .cutsTop = false}});
        case TreeKind::GiantJungle:
            return GrowGiantJungle(site, at);
        case TreeKind::FallenJungle:
            return fallen({.length = {4, 11}, .vines = 75.0f});
        case TreeKind::Acacia:
            return GrowAcacia(site, at);
        case TreeKind::Cherry:
            return GrowCherry(site, at);
        case TreeKind::DarkOak:
        case TreeKind::PaleOak:
            return GrowBroadOak(site, at, false);
        case TreeKind::DarkOakWithVines:
            return GrowBroadOak(site, at, true);
        case TreeKind::Mangrove:
            return GrowMangrove(site, at, false);
        case TreeKind::TallMangrove:
            return GrowMangrove(site, at, true);
        case TreeKind::RedPoplar:
        case TreeKind::OrangePoplar:
        case TreeKind::YellowPoplar:
            return GrowPoplar(site, at);
        case TreeKind::FallenPoplar:
            return fallen({.length = {4, 7}, .poplar = true});
        }
        return {};
    }
}
