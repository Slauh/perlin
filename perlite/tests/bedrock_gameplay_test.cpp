#include "world/level/end/GatewaySearch.hpp"
#include "server/level/LightSearch.hpp"
#include "world/actor/spawn/AnimalAppearance.hpp"
#include "server/blocks/FarmRules.hpp"
#include "world/actor/access/BodySize.hpp"
#include "world/actor/mob/NativeMobRules.hpp"
#include "world/level/end/EndFightRules.hpp"
#include "world/level/levelgen/feature/TreeShape.hpp"

#include <cstdio>
#include <set>

using namespace perlin::server;
using namespace perlin::server::theend;
using bedrock::TreeShape;

#define VERIFY(expr)                                                                                         \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            std::fprintf(stderr, "failed line %d: %s\n", __LINE__, #expr);                                   \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

int main() {
    const auto origin = [](int x, int z, auto land) {
        GatewayRoute route(x, z);
        for (int i = 0; i <= 32; ++i)
            if (route.Advance(land))
                return std::array{route.X(), route.Z()};
        return std::array{-1, -1};
    };
    auto none = [](int, int) {
        return false;
    };
    auto all = [](int, int) {
        return true;
    };
    VERIFY((origin(96, 0, none) == std::array{1280, 0}));
    VERIFY((origin(-96, 0, none) == std::array{-1280, 0}));
    VERIFY((origin(96, 0, all) == std::array{768, 0}));
    VERIFY((origin(0, 0, all) == std::array{0, 0}));
    VERIFY((origin(68, 68, none) == std::array{905, 905}));
    VERIFY((origin(-68, -68, none) == std::array{-906, -906}));
    VERIFY((origin(96, 0, [](int x, int) {
                return x >= 50;
            }) == std::array{800, 0}));
    const auto terrain = [](int x, int y, int z) {
        if (x == 0 && z == 0 && y == 78)
            return Ground::Liquid;
        if (x == 0 && z == 0 && y == 77)
            return Ground::Stone;
        if (x == 1 && z == 0 && y == 51)
            return Ground::Stone;
        if (x >= 7 && x <= 9 && z >= -1 && z <= 1 && y == 65)
            return Ground::Stone;
        return Ground::Air;
    };
    VERIFY((GatewaySpot({0, 0, 0}, 16, true, terrain) == GatewayPoint{8, 65, 0}));
    VERIFY((GatewaySpot({0, 0, 0}, 4, true, terrain) == GatewayPoint{1, 51, 0}));
    VERIFY(!GatewaySpot({0, 0, 0}, 0, true, terrain));
    const auto frame = [](int x, int y, int z) {
        if (x == 0 && z == 0 && y == 87)
            return Ground::Bedrock;
        if (x == 0 && z == 0 && y == 85)
            return Ground::Gateway;
        if (x == 0 && z == 0 && (y == 83 || y == 84 || y == 86))
            return Ground::Bedrock;
        return y == 75 ? Ground::Stone : Ground::Air;
    };
    VERIFY((GatewaySpot({0, 85, 0}, 16, false, frame) == GatewayPoint{0, 75, 0}));
    int queried = 0;
    const auto measured = [&](int x, int y, int z) {
        ++queried;
        return frame(x, y, z);
    };
    VERIFY((GatewaySpot({0, 85, 0}, 48, false, measured) == GatewayPoint{0, 75, 0}));
    VERIFY(queried < 30000);
    const auto lowCeiling = [&](int x, int y, int z) {
        return y == 80 ? Ground::Stone : frame(x, y, z);
    };
    VERIFY(GatewaySpot({0, 85, 0}, 0, false, lowCeiling).has_value());
    VERIFY(!GatewaySpot({0, 85, 0}, 0, false, lowCeiling, true));
    using namespace actor::appearance;
    VERIFY(babyInterval("minecraft:rabbit") == 4 && babyInterval("minecraft:sheep") == 20);
    VERIFY(farmClimate(5) == Climate::Cold && farmClimate(191) == Climate::Warm);
    VERIFY(farmClimate(1) == Climate::Temperate && farmClimate(9) == Climate::Cold);
    for (const int biome : {5, 191, 1}) {
        std::array<int, 16> count{};
        for (int i = 0; i < 100000; ++i)
            ++count[wool(farmClimate(biome), i)];
        VERIFY(count[biome == 5 ? 15 : biome == 191 ? 12 : 0] == 81836);
        VERIFY(count[6] == 164 && count[7] == 5000 && count[8] == 5000);
    }
    for (int i = 0; i < 100; ++i) {
        VERIFY(rabbitCoat(2, i) == 4);
        VERIFY(rabbitCoat(12, i) == (i < 80 ? 1 : 3));
        VERIFY(rabbitCoat(5, i) == (i < 50 ? 0 : i < 90 ? 2 : 5));
    }
    VERIFY(farm::growthInterval([](int, int) {
               return farm::Plot{true, true, false};
           }) == 3);
    VERIFY(farm::growthInterval([](int, int) {
               return farm::Plot{true, true, true};
           }) == 6);
    VERIFY(farm::growthInterval([](int x, int z) {
               return farm::Plot{!x && !z, false, false};
           }) == 13);
    VERIFY(farm::growthInterval([](int x, int z) {
               return farm::Plot{true, true, x == z};
           }) == 6);
    VERIFY(farm::growthInterval([](int x, int) {
               return farm::Plot{true, true, x == 0};
           }) == 3);
    VERIFY(farm::fertilizedAge(0, 2, false, false) == 4);
    VERIFY(farm::fertilizedAge(0, 2, true, true) == 1);
    VERIFY(farm::fertilizedAge(1, 0, false, true) == 7);
    VERIFY(farm::fertilizedAge(1, 0, true, false) == 7);
    const auto dark = [](int, int, int, int) {
        return false;
    };
    VERIFY(farm::canGrowPitcher(1, false, false, false));
    VERIFY(!farm::canGrowPitcher(2, false, false, false));
    VERIFY(farm::canGrowPitcher(2, false, true, false));
    VERIFY(farm::canGrowPitcher(3, false, false, true));
    VERIFY(!farm::canGrowPitcher(3, true, true, false));
    VERIFY(!farm::canGrowPitcher(4, false, false, true));
    int visited = 0;
    VERIFY(!lighting::brightest<9>(
        [&](int, int, int) {
            ++visited;
            return lighting::Cell{0, true};
        },
        dark));
    VERIFY(visited == 377);
    auto source = [&](int distance, int light, bool wall) {
        return lighting::brightest<9>(
            [&](int x, int y, int z) {
                const bool lamp = x == distance && !y && !z;
                return lighting::Cell{lamp ? light : 0, !lamp && !(wall && x == 1)};
            },
            dark);
    };
    VERIFY(source(6, 15, false) && !source(6, 14, false));
    VERIFY(source(5, 14, false) && !source(2, 15, true));
    VERIFY(!source(7, 15, false));
    VERIFY(lighting::brightest<9>(
        [](int, int, int) {
            return lighting::Cell{0, true};
        },
        [](int x, int, int, int needed) {
            return x == 3 && needed <= 12 ? 12 : 0;
        }));
    const auto roof = [](int x, int, int z, int) {
        return x >= -1 && x <= 4 && z >= -5 && z <= 5 ? 0 : 15;
    };
    VERIFY(lighting::brightest<1>(
               [](int, int y, int) {
                   return lighting::Cell{0, y == 0};
               },
               roof) == 13);
    VERIFY(lighting::brightest<1>(
               [](int, int, int) {
                   return lighting::Cell{0, false};
               },
               roof) == 0);
    visited = 0;
    VERIFY(!lighting::brightest<1>(
        [&](int, int, int) {
            ++visited;
            return lighting::Cell{0, true};
        },
        dark));
    VERIFY(visited == 4089);
    const auto native = NativeMobRules();
    const auto& rabbit = native.at("minecraft:rabbit");
    MobDef def{};
    def.width = rabbit.width;
    def.height = rabbit.height;
    def.scale = rabbit.scale;
    def.babyScale = rabbit.babyScale;
    for (bool baby : {false, true}) {
        const auto box = actor::measureBody(def, nullptr, baby);
        VERIFY(box.definitionHeight == 1.0f && std::abs(box.definitionWidth - 0.816667f) < 1e-5f);
        VERIFY(box.scale == (baby ? 0.4f : 0.6f));
        VERIFY(std::abs(box.width - rabbit.width * box.scale) < 1e-6f && box.height == box.scale);
    }
    def.babyWidth = 0.25f;
    VERIFY(actor::measureBody(def, nullptr, true).width == 0.1f);
    actor::SizeClass size{2, 2.08f, 2.08f};
    VERIFY(actor::measureBody(def, &size, true).width == size.width);
    const std::array<int, 20> seedZero{17, 8, 6, 7, 2, 11, 15, 16, 13, 14, 5, 18, 3, 10, 19, 1, 9, 4, 12, 0};
    const std::array<int, 20> seedOne{18, 5, 19, 7, 0, 8, 6, 4, 14, 9, 3, 1, 17, 15, 16, 10, 11, 13, 12, 2};
    const std::array<int, 20> seedOther{5, 17, 8, 4, 13, 14, 7, 1, 6, 18, 9, 15, 0, 12, 2, 3, 16, 10, 11, 19};
    VERIFY(gatewayOrder(0) == seedZero && gatewayOrder(1) == seedOne && gatewayOrder(12345) == seedOther);
    VERIFY(gatewayOrder(1LL << 32) == seedZero);
    std::set<std::array<int, 2>> targets;
    for (int index : seedZero)
        targets.insert(gatewayPosition(index));
    VERIFY(targets.size() == 20);
    VERIFY((gatewayPosition(0) == std::array{96, 0}));
    VERIFY((gatewayPosition(1) == std::array{91, 29}));
    for (bool repeat : {false, true}) {
        int sum = 0;
        for (int t = 0; t < 250; ++t)
            sum += dragonXp(t, repeat);
        VERIFY(sum == (repeat ? 500 : 12000));
    }
    int blasted = 0, rebuilt = 0;
    for (int t = 0; t < 602; ++t) {
        const auto action = ritualAction(t);
        VERIFY(action != RitualAction::Finish);
        if (action == RitualAction::Blast) {
            VERIFY(t == 139 + blasted * 40);
            ++blasted;
        }
        if (action == RitualAction::Build) {
            VERIFY(t == 140 + rebuilt * 40 && blasted == rebuilt + 1);
            ++rebuilt;
        }
    }
    VERIFY(rebuilt == 10 && ritualAction(602) == RitualAction::Finish);
    int ox, oz;
    VERIFY(!TreeShape::square(
        [](int x, int z) {
            return !x && !z;
        },
        ox, oz));
    for (int a : {-1, 0})
        for (int b : {-1, 0}) {
            VERIFY(TreeShape::square(
                [&](int x, int z) {
                    return x >= a && x <= a + 1 && z >= b && z <= b + 1;
                },
                ox, oz));
            VERIFY(ox == a && oz == b);
        }
    std::mt19937 rng(41);
    for (const auto wood : {"oak", "dark_oak", "pale_oak", "spruce", "cherry", "acacia", "birch", "jungle"})
        for (int i = 0; i < 100; ++i) {
            const bool mega =
                TreeShape::needsSquare(wood) ||
                ((std::string_view(wood) == "spruce" || std::string_view(wood) == "jungle") && i % 2);
            const int height = 5 + (i % 6);
            const auto tree = TreeShape::make(wood, height, mega, [&](int n) {
                return int(rng() % n);
            });
            const auto soil = [](int, int) {
                return true;
            };
            VERIFY(tree.fits(soil, [](int, int, int) {
                return true;
            }));
            VERIFY(!tree.fits(soil, [](int x, int y, int z) {
                return x || y != 3 || z;
            }));
            VERIFY(!tree.leaves.empty());
            VERIFY(tree.width == (mega ? 2 : 1));
            for (auto leaf : tree.leaves)
                VERIFY(std::ranges::any_of(tree.logs, [&](auto log) {
                    return std::abs(leaf.x - log.x) + std::abs(leaf.y - log.y) + std::abs(leaf.z - log.z) <=
                           4;
                }));
        }
    std::puts("Bedrock gameplay checks passed");
}
