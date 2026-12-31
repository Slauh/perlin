#include "world/level/levelgen/feature/TreeSite.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::server::bedrock {
    namespace {
        constexpr int kWidth = 2;

        template <class Visit> void ForTrunk(Visit visit) {
            for (int x = 0; x < kWidth; ++x) {
                for (int z = 0; z < kWidth; ++z) {
                    visit(x, z);
                }
            }
        }

        bool HasRoomForGiant(const TreeSite& site, const IVec3& p, int height) {
            if (!site.world.Reaches(p.y - 1) || !site.world.Reaches(p.y + height + 1) ||
                !site.CarriesTree(p.Down())) {
                return false;
            }
            for (int y = 0; y < height + 2; ++y) {
                const int reach = y == 0 ? 1 : kWidth;
                for (int x = -reach; x <= reach; ++x) {
                    for (int z = -reach; z <= reach; ++z) {
                        if (!site.PassesThrough(p + IVec3{x, y, z})) {
                            return false;
                        }
                    }
                }
            }
            return true;
        }

        // Vines on the outer sides of a log, each with `chance` in `of`.
        void HangTrunkVines(const TreeSite& site, const IVec3& log, int x, int z, int chance, int of) {
            for (const Direction side :
                 {x == 0 ? Direction::West : Direction::East, z == 0 ? Direction::North : Direction::South}) {
                if (site.random.NextInt(of) < chance) {
                    site.HangVine(log, side, 1);
                }
            }
        }

        void PutGiantTrunk(const TreeSite& site, const IVec3& p, int height, bool vines) {
            const auto put = [&](const IVec3& log) {
                if (!site.Takes(log)) {
                    return false;
                }
                site.world.Set(log, site.wood.upright);
                return true;
            };
            ForTrunk([&](int x, int z) {
                put(p + IVec3{x, 0, z});
            });
            for (int x = 0; x < kWidth; ++x) {
                for (int y = 1; y <= height - 2; ++y) {
                    for (int z = 0; z < kWidth; ++z) {
                        const IVec3 log = p + IVec3{x, y, z};
                        if (put(log) && vines) {
                            HangTrunkVines(site, log, x, z, 1, 3);
                        }
                    }
                }
            }
            put(p.Up(height - 1));
        }

        // A disc of podzol on the ground near the height of `p`.
        void PutPodzol(const TreeSite& site, const IVec3& p) {
            const BlockId podzol = Blocks::Get().Id("podzol");
            for (int x = -2; x <= 2; ++x) {
                for (int z = -2; z <= 2; ++z) {
                    if (std::abs(x) == 2 && std::abs(z) == 2) {
                        continue;
                    }
                    for (int y = 2; y >= -3; --y) {
                        const IVec3 ground = p + IVec3{x, y, z};
                        if (site.CarriesTree(ground)) {
                            site.world.Set(ground, podzol);
                            break;
                        }
                    }
                }
            }
        }

        // The flat crown of an acacia branch, `size` blocks to each side.
        void PutUmbrella(const TreeSite& site, const IVec3& p, int size, bool simple) {
            const int top = simple ? size - 1 : size - 2;
            for (int x = -top; x <= top; ++x) {
                for (int z = -top; z <= top; ++z) {
                    site.PutLeaves(p + IVec3{x, 1, z});
                }
            }
            if (!simple) {
                for (const Direction side : kTurns) {
                    site.PutLeaves(p.Up() + Offset(side) * (size - 1));
                }
            }
            for (int x = -size; x <= size; ++x) {
                for (int z = -size; z <= size; ++z) {
                    if (std::abs(x) != size || std::abs(z) != size) {
                        site.PutLeaves(p + IVec3{x, 0, z});
                    }
                }
            }
        }

        // `p` is the trunk's highest log with the largest x and z.
        void PutBroadCrown(const TreeSite& site, const IVec3& p) {
            const auto leaf = [&](int x, int y, int z) {
                if (const IVec3 at = p + IVec3{x, y, z}; site.Air(at)) {
                    site.world.Set(at, site.wood.leaves);
                }
            };
            const auto mirrored = [&](int x, int y, int z) {
                leaf(x, y, z);
                leaf(1 - x, y, z);
                leaf(x, y, 1 - z);
                leaf(1 - x, y, 1 - z);
            };
            for (int x = -2; x <= 0; ++x) {
                for (int z = -2; z <= 0; ++z) {
                    mirrored(x, -1, z);
                    if ((z > -1 || x > -2) && (x != -1 || z != -2)) {
                        mirrored(x, 1, z);
                    }
                }
            }
            if (site.random.NextBoolean()) {
                ForTrunk([&](int x, int z) {
                    leaf(x, 2, z);
                });
            }
            for (int x = -3; x <= 4; ++x) {
                for (int z = -3; z <= 4; ++z) {
                    if (std::abs(x) < 3 || std::abs(z) < 3) {
                        leaf(x, 0, z);
                    }
                }
            }
        }
    }

    Grown GrowGiantConifer(const TreeSite& site, const IVec3& p, Range crown) {
        const int height = site.DrawHeight(13, 3, 15);
        if (!HasRoomForGiant(site, p, height)) {
            return {};
        }
        const int layers = site.Draw(crown);
        int previous = 0;
        for (int depth = layers; depth >= 0; --depth) {
            const IVec3 layer = p.Up(height - depth);
            const int radius =
                static_cast<int>(std::floor(static_cast<float>(depth) / static_cast<float>(layers) * 3.5f));
            const bool widens = radius == previous && depth > 0 && (layer.y & 1) == 0;
            PutRoundLayer(site, layer, radius + widens, kWidth);
            previous = radius;
        }
        PutGiantTrunk(site, p, height, false);

        const IVec3 ground = p.Down();
        const BlockId podzol = Blocks::Get().Id("podzol");
        ForTrunk([&](int x, int z) {
            site.world.Set(ground + IVec3{x, 0, z}, podzol);
        });
        for (const int x : {-1, kWidth}) {
            for (const int z : {-1, kWidth}) {
                PutPodzol(site, ground + IVec3{x, 0, z});
            }
        }
        for (int n = 0; n < 5; ++n) {
            const int cell = site.random.NextInt(64), x = cell % 8, z = cell / 8;
            if (x == 0 || x == 7 || z == 0 || z == 7) {
                PutPodzol(site, ground + IVec3{x - 3, 0, z - 3});
            }
        }
        return p;
    }

    Grown GrowGiantJungle(const TreeSite& site, const IVec3& p) {
        const int height = site.DrawHeight(10, 3, 20);
        if (!HasRoomForGiant(site, p, height)) {
            return {};
        }
        const IVec3 top = p.Up(height);
        for (int depth = 2; depth >= 0; --depth) {
            PutRoundLayer(site, top.Down(depth), 3 + depth, kWidth);
        }

        constexpr Range interval{2, 6};
        const int lowest = p.y + height / 2;
        for (int y = top.y - site.Draw(interval); y > lowest; y -= site.Draw(interval)) {
            const float turn = site.random.NextFloat();
            const float angle = (turn * 3.1415927f + turn * 3.1415927f) * 10430.378f;
            IVec3 end = p;
            for (int step = 0; step < 5; ++step) {
                const auto distance = static_cast<float>(step);
                end = {p.x + static_cast<int>(Sine(angle + 16384.0f) * distance + 1.5f), y - 3 + step / 2,
                       p.z + static_cast<int>(Sine(angle) * distance + 1.5f)};
                site.PutLog(end, site.wood.upright);
            }
            const int layers = site.Draw({2, 4});
            for (int depth = layers - 1; depth >= 0; --depth) {
                PutRoundLayer(site, {end.x, y - depth, end.z}, 1 + depth, 1);
            }
        }
        PutGiantTrunk(site, p, height, true);
        ForTrunk([&](int x, int z) {
            site.PutDirt(p + IVec3{x, -1, z});
        });
        return p;
    }

    Grown GrowAcacia(const TreeSite& site, const IVec3& p) {
        const int height = site.DrawHeight(5, 3, 3);
        if (!site.HasRoom(p, height)) {
            return {};
        }
        site.PutDirt(p.Down());
        const Direction lean = kTurns[static_cast<size_t>(site.random.NextInt(4))];
        const int bend = height - site.Draw({1, 5});
        int steps = site.Draw({1, 4});
        IVec3 column = p, top = p;
        for (int y = 0; y < height; ++y) {
            if (y >= bend && steps > 0) {
                column = column + Offset(lean);
                --steps;
            }
            if (const IVec3 log = column.Up(y); site.PutLog(log, site.wood.upright)) {
                top = log;
            }
        }
        PutUmbrella(site, top, 3, false);

        const Direction side = kTurns[static_cast<size_t>(site.random.NextInt(4))];
        if (side == lean) {
            return p;
        }
        int y = bend - site.Draw({1, 3});
        Grown end;
        column = p;
        for (int length = site.Draw({1, 4}); y < height && length > 0; ++y, --length) {
            if (y <= 0) {
                continue;
            }
            column = column + Offset(side);
            if (const IVec3 log = column.Up(y); site.PutLog(log, site.wood.upright)) {
                end = log;
            }
        }
        if (end) {
            PutUmbrella(site, *end, 2, true);
        }
        return p;
    }

    Grown GrowBroadOak(const TreeSite& site, const IVec3& p, bool vines) {
        const int height = site.DrawHeight(6, 3, 2);
        if (!site.HasRoom(p, height)) {
            return {};
        }
        ForTrunk([&](int x, int z) {
            site.PutDirt(p + IVec3{x, -1, z});
        });
        // The trunk itself stays upright. A layer is missing where a leaning one would be blocked.
        const Direction lean = kTurns[static_cast<size_t>(site.random.NextInt(4))];
        const int bend = height - site.Draw({0, 4});
        int steps = site.Draw({0, 3});
        IVec3 column = p;
        Grown top;
        for (int y = 0; y < height; ++y) {
            if (y >= bend && steps > 0) {
                column = column + Offset(lean);
                --steps;
            }
            if (const IVec3 log = column.Up(y); !site.Takes(log) && !site.Open(log)) {
                continue;
            }
            ForTrunk([&](int x, int z) {
                const IVec3 log = p + IVec3{x, y, z};
                if (!site.PutLog(log, site.wood.upright)) {
                    return;
                }
                if (vines) {
                    HangTrunkVines(site, log, x, z, 6, 7);
                }
                top = log;
            });
        }
        if (!top) {
            return {};
        }
        PutBroadCrown(site, *top);
        for (int x = -1; x <= kWidth; ++x) {
            for (int z = -1; z <= kWidth; ++z) {
                const bool inside = x >= 0 && x < kWidth && z >= 0 && z < kWidth;
                if (inside || site.random.NextInt(3) != 0) {
                    continue;
                }
                const int length = site.Draw({2, 5});
                for (int y = 1; y <= length; ++y) {
                    site.PutLog({p.x + x, top->y - y, p.z + z}, site.wood.upright);
                }
                PutUmbrella(site, *top + IVec3{x, -1, z}, 2, true);
            }
        }
        return p;
    }
}
