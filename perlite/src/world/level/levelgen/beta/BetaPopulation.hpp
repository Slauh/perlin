#pragma once
#include "DungeonLoot.hpp"
#include <memory>

namespace perlin::server::beta {
    struct Change {
        uint8_t x, y, z, block, depth = 0;
    };
    struct Dungeon {
        struct Container {
            int x, z;
            Chest slots;
        };
        int x, y, z;
        const char* mob;
        std::vector<Container> chests;
    };

    struct Population {
        std::array<std::vector<Change>, 4> blocks;
        std::vector<Dungeon> rooms;
        // Downward flows can continue past the four decoration columns.
        std::array<std::vector<Change>, 16> spill;
        static constexpr int Slot(int x, int z) {
            return (x + 1) * 4 + z + 1;
        }
        const std::vector<Change>& Edits(int x, int z) const {
            return unsigned(x) < 2 && unsigned(z) < 2 ? blocks[x + 2 * z] : spill[Slot(x, z)];
        }
        std::array<std::vector<Change>, 4> falls;

        const auto& operator[](size_t q) const {
            return blocks[q];
        }
    };

    // Falling blocks settle bottom-up during population. Only touch cells that actually move.
    template <class Read, class Write> void SettleColumn(Read&& read, Write&& write) {
        int free = 0;
        for (int y = 0; y < 128; ++y) {
            const auto id = read(y);
            if (!id || (id >= 8 && id <= 11))
                continue;
            if ((id == 12 || id == 13) && free < y) {
                write(y, 0);
                write(free++, id);
            } else
                free = y + 1;
        }
    }

    template <class Read, class Write> void SnowColumn(double temperature, Read&& read, Write&& write) {
        if (temperature >= 0.8)
            return;
        int y = 128;
        while (y && !read(y - 1))
            --y;
        if (y == 0 || y == 128 || temperature - (y - 64) / 64.0 * 0.3 >= 0.5)
            return;
        const int floor = read(y - 1);
        if ((floor < 8 || floor > 11) && floor != 78 && floor != 79 && floor != 31 && floor != 32 &&
            (floor < 37 || floor > 40) && floor != 83 && floor != 104)
            write(y, 78);
    }

    // Each population pass starts eight blocks inside its origin and can write into four columns.
    // Keep the writes separate from the immutable terrain so worker scheduling cannot change a seed.
    template <class Sample> class Decorator {
        static constexpr int sides[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        Sample sample;
        Random random, fluidRandom;
        int baseX, baseZ;
        std::unique_ptr<uint8_t[]> overlay = std::make_unique_for_overwrite<uint8_t[]>(32 * 32 * 128);
        Population changes;
        bool serverLighting = false;
        std::array<bool, 1024> freshCanopy{};
        std::unique_ptr<uint8_t[]> levels;
        std::array<std::array<bool, 4>, 2> directions{};
        static int Cell(int x, int y, int z) {
            return (x * 32 + z) * 128 + y;
        }

        struct FlowCell {
            uint8_t block = 255, depth = 0;
        };
        std::array<std::unique_ptr<FlowCell[]>, 16> outside;
        bool extend = false, updating = false;
        FlowCell& External(int x, int y, int z) {
            auto& column = outside[Population::Slot(x >> 4, z >> 4)];
            if (!column)
                column = std::make_unique<FlowCell[]>(32768);
            return column[Index(x & 15, y, z & 15)];
        }
        uint8_t& Depth(int x, int y, int z) {
            return Inside(x, y, z) ? levels[Cell(x, y, z)] : External(x, y, z).depth;
        }
        bool InFlowRange(int x, int y, int z) const {
            return updating ? unsigned(x + 16) < 64 && unsigned(z + 16) < 64 && unsigned(y) < 128
                            : Inside(x, y, z);
        }

        bool Passable(int x, int y, int z, bool lava) {
            if (!InFlowRange(x, y, z))
                return false;
            const auto id = Get(x, y, z);
            return !id || Plant(id) || (Liquid(id) && ((id >= 10) != lava || Depth(x, y, z)));
        }
        std::array<bool, 36> missing{};

        bool Ready(int x, int z) const {
            for (int i = (x - 8) >> 4; i <= (x + 8) >> 4; ++i)
                for (int k = (z - 8) >> 4; k <= (z + 8) >> 4; ++k)
                    if (missing[(i + 2) * 6 + k + 2])
                        return false;
            return true;
        }

        static bool Inside(int x, int y, int z) {
            return unsigned(x) < 32 && unsigned(z) < 32 && unsigned(y) < 128;
        }

        uint8_t Get(int x, int y, int z) {
            if (!InFlowRange(x, y, z))
                return 0;
            auto& id = Inside(x, y, z) ? overlay[Cell(x, y, z)] : External(x, y, z).block;
            if (id == 255)
                id = sample(x, y, z);
            return id;
        }

        void Set(int x, int y, int z, uint8_t block, uint8_t depth = 0) {
            if (!Inside(x, y, z)) {
                if (InFlowRange(x, y, z)) {
                    External(x, y, z) = {block, depth};
                    changes.spill[Population::Slot(x >> 4, z >> 4)].push_back(
                        {uint8_t(x & 15), uint8_t(y), uint8_t(z & 15), block, depth});
                }
                return;
            }
            // Ore generators place gravel with a delayed gravity tick.
            // Natural sand from the surface pass has no such placement event.
            if (block == 13 && y && Ready(x, z)) {
                const auto below = Get(x, y - 1, z);
                if (!below || Liquid(below))
                    changes.falls[(x >> 4) + 2 * (z >> 4)].push_back(
                        {uint8_t(x & 15), uint8_t(y), uint8_t(z & 15), block});
            }
            if (Leaves(block) || block == 17 || block == 100 || block == 102)
                freshCanopy[x * 32 + z] = true;
            overlay[(x * 32 + z) * 128 + y] = block;
            changes.blocks[(x >> 4) + 2 * (z >> 4)].push_back(
                {uint8_t(x & 15), uint8_t(y), uint8_t(z & 15), block, depth});
        }

        static bool Plant(uint8_t id) {
            return id == 31 || id == 32 || id == 104 || id == 83 || (id >= 37 && id <= 40);
        }

        int Top(int x, int z) {
            int y = 128;
            while (y) {
                const auto id = Get(x, y - 1, z);
                if (id && !Plant(id))
                    break;
                --y;
            }
            return y;
        }

        // Grass and flowers survive at light level 8. Leaves attenuate sky
        // light by one per layer, so a canopy need not block planting.
        bool Lit(int x, int y, int z, int required = 8) {
            // Server height-map updates darken air below the canopy by at
            // least one per cell. Side lighting is queued until after population.
            if (serverLighting && freshCanopy[x * 32 + z]) {
                const int top = Top(x, z);
                if (top <= y)
                    return true;
                if (15 - (top - y) < required)
                    return false;
                for (int h = y + 1; h < top; ++h) {
                    const auto id = Get(x, h, z);
                    if (id && !Leaves(id) && !Plant(id))
                        return false;
                }
                return true;
            }
            if (!serverLighting || required < 8) {
                int light = 15;
                for (int h = y + 1; h < 128; ++h) {
                    const auto id = Get(x, h, z);
                    if (!id || Plant(id))
                        continue;
                    if (!Leaves(id) || --light < required)
                        return false;
                }
                return true;
            }
            // Older canopies have already received their lateral skylight.
            // Trace only paths short enough to reach the planting threshold.
            const int radius = 15 - required;
            if (Top(x, z) <= y)
                return true;
            constexpr int reach = 7, width = 2 * reach + 1;
            struct Step {
                int x, z, d;
            };
            std::array<Step, width * width> queue;
            std::array<bool, width * width> visited{};
            int first = 0, last = 1;
            queue[0] = {x, z, 0};
            visited[reach * width + reach] = true;
            while (first < last) {
                const auto [u, v, d] = queue[first++];
                const int top = Top(u, v);
                if (top <= y + radius - d) {
                    bool clear = true;
                    for (int h = y + 1; h < top; ++h) {
                        const auto id = Get(u, h, v);
                        if (id && !Leaves(id) && !Plant(id)) {
                            clear = false;
                            break;
                        }
                    }
                    if (clear)
                        return true;
                }
                if (d == radius)
                    continue;
                for (const auto& [dx, dz] : sides) {
                    int a = u + dx, b = v + dz;
                    if (!Inside(a, y, b))
                        continue;
                    auto& seen = visited[(a - x + reach) * width + b - z + reach];
                    if (seen)
                        continue;
                    seen = true;
                    const auto id = Get(a, y, b);
                    if (!id || Leaves(id) || Plant(id))
                        queue[last++] = {a, b, d + 1};
                }
            }
            return false;
        }

        int Offset() {
            return 8 + random.NextInt(16);
        }
        int Scatter(int range) {
            const int positive = random.NextInt(range);
            return positive - random.NextInt(range);
        }

        static bool Liquid(int id) {
            return id >= 8 && id <= 11;
        }

        void Lake(int x, int y, int z, uint8_t fluid) {
            while (y > 0 && !Get(x, y, z))
                --y;
            y -= 4;
            std::array<bool, 2048> mask{};
            const auto at = [](int i, int j, int k) {
                return (i * 16 + k) * 8 + j;
            };
            const int ellipsoids = 4 + random.NextInt(4);
            for (int n = 0; n < ellipsoids; ++n) {
                const double a = random.NextDouble() * 6 + 3, b = random.NextDouble() * 4 + 2;
                const double c = random.NextDouble() * 6 + 3;
                const double u = random.NextDouble() * (16 - a - 2) + 1 + a / 2;
                const double v = random.NextDouble() * (8 - b - 4) + 2 + b / 2;
                const double w = random.NextDouble() * (16 - c - 2) + 1 + c / 2;
                for (int i = 1; i < 15; ++i)
                    for (int k = 1; k < 15; ++k)
                        for (int j = 1; j < 7; ++j) {
                            const double du = (i - u) * 2 / a, dv = (j - v) * 2 / b, dw = (k - w) * 2 / c;
                            if (du * du + dv * dv + dw * dw < 1)
                                mask[at(i, j, k)] = true;
                        }
            }
            const auto border = [&](int i, int j, int k) {
                return !mask[at(i, j, k)] &&
                       ((i > 0 && mask[at(i - 1, j, k)]) || (i < 15 && mask[at(i + 1, j, k)]) ||
                        (k > 0 && mask[at(i, j, k - 1)]) || (k < 15 && mask[at(i, j, k + 1)]) ||
                        (j > 0 && mask[at(i, j - 1, k)]) || (j < 7 && mask[at(i, j + 1, k)]));
            };
            for (int i = 0; i < 16; ++i)
                for (int k = 0; k < 16; ++k)
                    for (int j = 0; j < 8; ++j) {
                        if (!border(i, j, k))
                            continue;
                        const auto id = Get(x + i, y + j, z + k);
                        if (j >= 4 ? Liquid(id) : !id || (Liquid(id) && id != fluid))
                            return;
                    }
            for (int i = 0; i < 16; ++i)
                for (int k = 0; k < 16; ++k)
                    for (int j = 0; j < 8; ++j) {
                        if (mask[at(i, j, k)])
                            Set(x + i, y + j, z + k, j >= 4 ? 0 : fluid);
                        else if (fluid == 11 && border(i, j, k) && (j < 4 || random.NextInt(2))) {
                            const auto id = Get(x + i, y + j, z + k);
                            if (id && !Liquid(id))
                                Set(x + i, y + j, z + k, 1);
                        }
                    }
            if (serverLighting) {
                // The server probes the skylight of each carved cell before
                // queued lateral light updates reach the shaded rim.
                for (int i = 1; i < 15; ++i)
                    for (int k = 1; k < 15; ++k)
                        for (int j = 4; j < 8; ++j)
                            if (mask[at(i, j, k)] && Get(x + i, y + j - 1, z + k) == 3 &&
                                Lit(x + i, y + j, z + k, 1))
                                Set(x + i, y + j - 1, z + k, 2);
                return;
            }
            // The exposed dirt rim becomes grass where skylight reaches
            // the hollow. Propagate across the upper half of the lake only.
            std::array<int, 1024> queue;
            int head = 0, tail = 0;
            const auto visit = [&](int i, int j, int k) {
                const int cell = at(i, j, k);
                if (!mask[cell])
                    return;
                mask[cell] = false;
                queue[tail++] = cell;
            };
            for (int i = 1; i < 15; ++i)
                for (int k = 1; k < 15; ++k)
                    for (int j = 6; j >= 4; --j)
                        if (mask[at(i, j, k)]) {
                            if (Lit(x + i, y + j, z + k, 1))
                                visit(i, j, k);
                            break;
                        }
            while (head < tail) {
                const int cell = queue[head++];
                const int i = cell / 128, j = cell % 8, k = (cell / 8) % 16;
                if (Get(x + i, y + j - 1, z + k) == 3)
                    Set(x + i, y + j - 1, z + k, 2);
                for (auto& [dx, dz] : sides)
                    visit(i + dx, j, k + dz);
                if (j > 4)
                    visit(i, j - 1, k);
                visit(i, j + 1, k);
            }
        }

        void PlaceDungeon() {
            const int x = Offset(), y = random.NextInt(128), z = Offset();
            const int a = 3 + random.NextInt(2), b = 3 + random.NextInt(2);
            int doors = 0;
            for (int i = -a; i <= a; ++i)
                for (int k = -b; k <= b; ++k) {
                    const auto floor = Get(x + i, y - 1, z + k), roof = Get(x + i, y + 4, z + k);
                    if (!floor || !roof || Liquid(floor) || Liquid(roof))
                        return;
                    if ((std::abs(i) == a || std::abs(k) == b) && !Get(x + i, y, z + k) &&
                        !Get(x + i, y + 1, z + k))
                        ++doors;
                }
            if (doors < 1 || doors > 5)
                return;
            for (int i = -a; i <= a; ++i)
                for (int j = 3; j >= -1; --j)
                    for (int k = -b; k <= b; ++k) {
                        if (std::abs(i) < a && std::abs(k) < b && j >= 0)
                            Set(x + i, y + j, z + k, 0);
                        else {
                            const auto below = Get(x + i, y + j - 1, z + k);
                            const auto id = Get(x + i, y + j, z + k);
                            if (y + j >= 0 && (!below || Liquid(below)))
                                Set(x + i, y + j, z + k, 0);
                            else if (id && !Liquid(id))
                                Set(x + i, y + j, z + k, j == -1 && random.NextInt(4) ? 48 : 4);
                        }
                    }
            Dungeon room{x, y, z, nullptr, {}};
            for (int chest = 0; chest < 2; ++chest)
                for (int attempt = 0; attempt < 3; ++attempt) {
                    const int u = x + random.NextInt(2 * a - 1) - a + 1;
                    const int v = z + random.NextInt(2 * b - 1) - b + 1;
                    if (Get(u, y, v))
                        continue;
                    int walls = 0;
                    for (auto& [dx, dz] : sides) {
                        const auto id = Get(u + dx, y, v + dz);
                        walls += id && !Liquid(id);
                    }
                    if (walls == 1) {
                        Set(u, y, v, 54);
                        room.chests.push_back({u, v, DungeonChest(random)});
                        break;
                    }
                }
            Set(x, y, z, 52);
            constexpr const char* mobs[] = {"minecraft:skeleton", "minecraft:zombie", "minecraft:zombie",
                                            "minecraft:spider"};
            room.mob = mobs[random.NextInt(4)];
            changes.rooms.push_back(std::move(room));
        }

        static bool Leaves(uint8_t id) {
            return id == 18 || id == 101 || id == 103;
        }

        void BigOak(int x, int y, int z) {
            Random shape(random.NextLong());
            int height = 5 + shape.NextInt(12);
            if (Get(x, y - 1, z) != 2 && Get(x, y - 1, z) != 3)
                return;
            const auto clear = [&](int i, int j, int k) {
                const auto id = Get(i, j, k);
                return !id || Leaves(id);
            };
            for (int h = 0; h < height; ++h)
                if (!clear(x, y + h, z)) {
                    if (h < 6)
                        return;
                    height = h;
                }
            const int trunk = int(height * 0.618);
            struct Branch {
                int x, y, z, start;
            };
            const auto line = [&](Branch b, bool place) {
                const int dx = b.x - x, dy = b.y - b.start, dz = b.z - z;
                const int steps = std::max({std::abs(dx), std::abs(dy), std::abs(dz)});
                for (int i = 0; i <= steps && steps; ++i) {
                    const double t = double(i) / steps;
                    const double bias = place ? 0.5 : 0;
                    const int u = x + int(std::floor(dx * t + bias));
                    const int v = b.start + int(std::floor(dy * t + bias));
                    const int w = z + int(std::floor(dz * t + bias));
                    if (place)
                        Set(u, v, w, 17);
                    else if (!clear(u, v, w))
                        return false;
                }
                return true;
            };
            std::vector<Branch> branches{{x, y + height - 5, z, y + trunk}};
            const int attempts = int(1.382 + height * height / 169.0);
            for (int h = height - 5; h >= height * 0.3; --h) {
                const float radius = 0.5f * std::sqrt(float(h * (height - h)));
                for (int n = 0; n < attempts; ++n) {
                    const double distance = radius * (shape.NextFloat() + 0.328);
                    const double phi = shape.NextFloat() * 2 * 3.14159;
                    const int u = int(std::floor(x + distance * std::sin(phi) + 0.5));
                    const int v = y + h - 1;
                    const int w = int(std::floor(z + distance * std::cos(phi) + 0.5));
                    bool open = true;
                    for (int i = 0; i <= 5; ++i)
                        open &= clear(u, v + i, w);
                    const int start = std::min(y + trunk, int(v - 0.381 * std::hypot(x - u, z - w)));
                    Branch b{u, v, w, start};
                    if (open && line(b, false))
                        branches.push_back(b);
                }
            }
            for (auto b : branches)
                for (int i = 0; i < 5; ++i) {
                    const int radius = i == 0 || i == 4 ? 2 : 3;
                    for (int u = -radius; u <= radius; ++u)
                        for (int v = -radius; v <= radius; ++v) {
                            const double a = std::abs(u) + 0.5, c = std::abs(v) + 0.5;
                            if (a * a + c * c <= radius * radius && clear(b.x + u, b.y + i, b.z + v))
                                Set(b.x + u, b.y + i, b.z + v, 18);
                        }
                }
            line({x, y + trunk, z, y}, true);
            for (auto b : branches)
                if (b.start - y >= height * 0.2)
                    line(b, true);
        }

        void Conifer(int x, int y, int z) {
            const bool pine = random.NextInt(3) == 0;
            const int height = pine ? 7 + random.NextInt(5) : 6 + random.NextInt(4);
            const int bare = pine ? height - random.NextInt(2) - 3 : 1 + random.NextInt(2);
            const int depth = height - bare;
            const int maximum = pine ? 1 + random.NextInt(depth + 1) : 2 + random.NextInt(2);
            if (y < 1 || y + height + 1 >= 128 || (Get(x, y - 1, z) != 2 && Get(x, y - 1, z) != 3))
                return;
            for (int h = 0; h <= height + 1; ++h) {
                const int r = h < bare ? 0 : maximum;
                for (int i = -r; i <= r; ++i)
                    for (int k = -r; k <= r; ++k) {
                        const auto id = Get(x + i, y + h, z + k);
                        if (id && !Leaves(id))
                            return;
                    }
            }
            Set(x, y - 1, z, 3);
            int radius = pine ? 0 : random.NextInt(2);
            int limit = 1, reset = 0;
            for (int h = height; h >= bare; --h) {
                for (int i = -radius; i <= radius; ++i)
                    for (int k = -radius; k <= radius; ++k) {
                        if (radius && std::abs(i) == radius && std::abs(k) == radius)
                            continue;
                        if (const auto id = Get(x + i, y + h, z + k); !id || Plant(id))
                            Set(x + i, y + h, z + k, 101);
                    }
                if (pine) {
                    if (radius && h == bare + 1)
                        --radius;
                    else if (radius < maximum)
                        ++radius;
                } else if (radius >= limit) {
                    radius = reset;
                    reset = 1;
                    limit = std::min(maximum, limit + 1);
                } else
                    ++radius;
            }
            const int trunk = height - (pine ? 1 : random.NextInt(3));
            for (int h = 0; h < trunk; ++h)
                Set(x, y + h, z, 100);
        }

        void Tree(Habitat biome) {
            const int x = Offset(), z = Offset();
            const bool birch = biome == Habitat::Forest && random.NextInt(5) == 0;
            const int y = Top(x, z);
            if (biome == Habitat::Taiga)
                return Conifer(x, y, z);
            if (!birch && !random.NextInt(biome == Habitat::Forest || biome == Habitat::Rainforest ? 3 : 10))
                return BigOak(x, y, z);
            const int height = (birch ? 5 : 4) + random.NextInt(3);
            for (int h = 0; h <= height + 1; ++h) {
                const int r = !h ? 0 : h >= height - 1 ? 2 : 1;
                for (int i = -r; i <= r; ++i)
                    for (int k = -r; k <= r; ++k) {
                        const auto id = Get(x + i, y + h, z + k);
                        if (id && !Leaves(id))
                            return;
                    }
            }
            if (y < 1 || y + height + 1 >= 128 || (Get(x, y - 1, z) != 2 && Get(x, y - 1, z) != 3))
                return;
            Set(x, y - 1, z, 3);
            for (int h = height - 3; h <= height; ++h) {
                const int r = 1 + (height - h) / 2;
                for (int i = -r; i <= r; ++i)
                    for (int k = -r; k <= r; ++k) {
                        if (r && std::abs(i) == r && std::abs(k) == r && (!random.NextInt(2) || h == height))
                            continue;
                        if (const auto id = Get(x + i, y + h, z + k); !id || Plant(id))
                            Set(x + i, y + h, z + k, birch ? 103 : 18);
                    }
            }
            for (int h = 0; h < height; ++h)
                Set(x, y + h, z, birch ? 102 : 17);
        }

        void Patch(int id, int attempts = 64) {
            const int x = Offset();
            int y = random.NextInt(128);
            const int z = Offset();
            if (id == 31 || id == 32 || id == 104)
                while (y > 0 && (!Get(x, y, z) || Leaves(Get(x, y, z))))
                    --y;
            for (int n = 0; n < attempts; ++n) {
                const int i = x + Scatter(8), j = y + Scatter(4), k = z + Scatter(8);
                if (Get(i, j, k))
                    continue;
                // Cactus height is drawn even when the ground fails the placement test.
                const int height = id == 81 ? 1 + random.NextInt(random.NextInt(3) + 1) : 1;
                const auto floor = Get(i, j - 1, k);
                if (j <= 0 || j >= 128)
                    continue;
                if (id == 81) {
                    if (floor != 12 && floor != 81)
                        continue;
                    for (int h = 0; h < height && j + h < 128; ++h) {
                        bool clear = true;
                        for (const auto& [dx, dz] : sides) {
                            const auto neighbor = Get(i + dx, j + h, k + dz);
                            if (neighbor && !Liquid(neighbor) && !Plant(neighbor))
                                clear = false;
                        }
                        if (!clear)
                            break;
                        Set(i, j + h, k, 81);
                    }
                    continue;
                }
                if (id == 32) {
                    if (floor != 12)
                        continue;
                } else if (id == 39 || id == 40) {
                    if (!floor || Liquid(floor) || Plant(floor) || Lit(i, j, k, 13))
                        continue;
                } else if ((floor != 2 && floor != 3) || (id != 86 && !Lit(i, j, k)))
                    continue;
                for (int h = 0; h < height && !Get(i, j + h, k); ++h)
                    Set(i, j + h, k, id);
                if (id == 86)
                    random.NextInt(4);
            }
        }

        void Reeds() {
            const int x = Offset(), y = random.NextInt(128), z = Offset();
            for (int n = 0; n < 20; ++n) {
                const int i = x + Scatter(4), k = z + Scatter(4);
                if (Get(i, y, k))
                    continue;
                const auto water = [&](int u, int v) {
                    const auto id = Get(u, y - 1, v);
                    return id == 8 || id == 9;
                };
                if (!water(i - 1, k) && !water(i + 1, k) && !water(i, k - 1) && !water(i, k + 1))
                    continue;
                const int height = 2 + random.NextInt(random.NextInt(3) + 1);
                // Only the starting cell must be air. Beta checks the supporting
                // material for each further segment, even under an overhang.
                for (int h = 0; h < height; ++h) {
                    const auto floor = Get(i, y + h - 1, k);
                    if (floor == 2 || floor == 3 || floor == 83)
                        Set(i, y + h, k, 83);
                }
            }
        }

        // The immediate spring update follows drops before spreading across
        // a flat floor. At the edge of this view leave the flowing front to
        // the live scheduler, which has access to the adjacent chunks.
        int DropCost(int x, int y, int z, int distance, int back, bool lava) {
            if (const auto under = Get(x, y - 1, z); !under || Liquid(under) || Plant(under))
                return distance;
            int best = 1000;
            if (distance < 4)
                for (int side = 0; side < 4; ++side) {
                    const int u = x + sides[side][0], v = z + sides[side][1];
                    if (side != back && Passable(u, y, v, lava))
                        best = std::min(best, DropCost(u, y, v, distance + 1, side ^ 1, lava));
                }
            return best;
        }

        void FillSpring(int x, int y, int z, bool lava, int depth) {
            if (!levels)
                levels = std::make_unique<uint8_t[]>(32 * 32 * 128);
            enum Action { Place, Resume, Notify, Side };
            bool notifying = false;
            struct Task {
                Action action;
                int x, y, z, level, side;
                bool lava;
            };
            std::vector<Task> tasks{{Place, x, y, z, depth, 0, lava}};
            constexpr int neighbors[6][3] = {{-1, 0, 0}, {1, 0, 0},  {0, -1, 0},
                                             {0, 1, 0},  {0, 0, -1}, {0, 0, 1}};
            while (!tasks.empty()) {
                auto [action, u, h, v, level, side, hot] = tasks.back();
                tasks.pop_back();
                if (!InFlowRange(u, h, v))
                    continue;
                if (action == Resume) {
                    notifying = false;
                    continue;
                }
                if (action == Side) {
                    if (directions[hot][side])
                        tasks.push_back({Place, u + sides[side][0], h, v + sides[side][1], level, 0, hot});
                    continue;
                }
                const auto id = Get(u, h, v);
                const auto notify = [&] {
                    if (!notifying)
                        for (int n = 5; n >= 0; --n)
                            tasks.push_back({Notify, u + neighbors[n][0], h + neighbors[n][1],
                                             v + neighbors[n][2], 0, 0, false});
                };
                if (action == Notify && (notifying || !Liquid(id)))
                    continue;
                if (action == Notify) {
                    hot = id >= 10;
                    level = Depth(u, h, v);
                } else if (id && !Plant(id) && !(hot && (id == 8 || id == 9))) {
                    continue;
                }
                if (hot && level <= 4) {
                    const auto water = [](int id) {
                        return id == 8 || id == 9;
                    };
                    if (water(Get(u - 1, h, v)) || water(Get(u + 1, h, v)) || water(Get(u, h, v - 1)) ||
                        water(Get(u, h, v + 1)) || water(Get(u, h + 1, v))) {
                        Set(u, h, v, level ? 4 : 49);
                        notify();
                        continue;
                    }
                }
                if (action == Notify) {
                    if (id == 8 || id == 10)
                        continue;
                    notifying = true;
                    tasks.push_back({Resume, u, h, v, level, 0, hot});
                }
                const uint8_t still = hot ? 11 : 9;
                if (action == Place)
                    notify();
                if (!InFlowRange(u - 1, h, v - 1) || !InFlowRange(u + 1, h, v + 1) || !Ready(u, v)) {
                    Depth(u, h, v) = level;
                    Set(u, h, v, still - 1, level);
                    continue;
                }
                bool moving = false;
                if (level) {
                    int adjacent = 8, sources = 0;
                    for (const auto& [dx, dz] : sides) {
                        const auto neighbor = Get(u + dx, h, v + dz);
                        if (neighbor == still || neighbor == still - 1) {
                            const int depth = Depth(u + dx, h, v + dz);
                            sources += depth == 0;
                            adjacent = std::min(adjacent, depth >= 8 ? 0 : depth);
                        }
                    }
                    int updated = adjacent + (hot ? 2 : 1);
                    const auto above = Get(u, h + 1, v);
                    if (above == still || above == still - 1)
                        updated = Depth(u, h + 1, v) | 8;
                    else if (updated >= 8) {
                        // An incoming flow can originate outside this pass. Preserve the
                        // depth until the loaded world's scheduler can resolve the source.
                        updated = level;
                    }
                    const auto support = Get(u, h - 1, v);
                    if (!hot && sources >= 2 && support && !Liquid(support) && !Plant(support))
                        updated = 0;
                    // The world tick RNG is independent of the feature placement stream.
                    if (hot && updated < 8 && updated > level && fluidRandom.NextInt(4) != 0)
                        moving = true;
                    else if (updated < level || updated >= 8)
                        level = updated;
                }
                if (moving || id != still || level != Depth(u, h, v))
                    Set(u, h, v, moving ? still - 1 : still, level);
                Depth(u, h, v) = level;
                if (h == 0)
                    continue;
                const auto below = Get(u, h - 1, v);
                if (!below || Plant(below) || (hot && (below == 8 || below == 9))) {
                    tasks.push_back({Place, u, h - 1, v, level | 8, 0, hot});
                    continue;
                }
                if (Liquid(below) && level)
                    continue;
                std::array<int, 4> costs{};
                int best = 1000;
                for (int i = 0; i < 4; ++i) {
                    const int a = u + sides[i][0], b = v + sides[i][1];
                    costs[i] = Passable(a, h, b, hot) ? DropCost(a, h, b, 0, i ^ 1, hot) : 1000;
                    best = std::min(best, costs[i]);
                }
                const int next = level >= 8 ? 1 : level + (hot ? 2 : 1);
                for (int i = 3; i >= 0; --i) {
                    directions[hot][i] = costs[i] == best;
                    if (next < 8)
                        tasks.push_back({Side, u, h, v, next, i, hot});
                }
            }
        }

        void Spring(bool lava, bool propagate) {
            const int x = Offset();
            const int cap = lava ? random.NextInt(112) + 8 : 120;
            const int y = random.NextInt(random.NextInt(cap) + 8), z = Offset();
            if (Get(x, y + 1, z) != 1 || Get(x, y - 1, z) != 1 || Get(x, y, z) > 1)
                return;
            int air = 0, stone = 0;
            for (auto id : {Get(x - 1, y, z), Get(x + 1, y, z), Get(x, y, z - 1), Get(x, y, z + 1)}) {
                air += id == 0;
                stone += id == 1;
            }
            if (air != 1 || stone != 3)
                return;
            // The isolated reference harness stops after the outlet is placed.
            Set(x, y, z, lava ? 11 : 9);
            for (const auto& [dx, dz] : sides)
                if (!Get(x + dx, y, z + dz)) {
                    if (propagate) {
                        updating = extend;
                        FillSpring(x + dx, y, z + dz, lava, lava ? 2 : 1);
                        updating = false;
                    } else
                        Set(x + dx, y, z + dz, lava ? 10 : 8, lava ? 2 : 1);
                }
        }

    public:
        Decorator(Sample sample, int64_t seed, int x, int z, bool flowHalo = false)
            : sample(sample), random(seed), fluidRandom(seed), baseX(x), baseZ(z), extend(flowHalo) {
            std::fill_n(overlay.get(), 32 * 32 * 128, 255);
        }

        void Missing(int x, int z) {
            missing.at((x + 2) * 6 + z + 2) = true;
        }

        // Apply writes that predate this pass without publishing them twice.
        void Inherit(int quadrant, const std::vector<Change>& prior) {
            const int x = (quadrant & 1) * 16, z = (quadrant >> 1) * 16;
            for (const auto& c : prior) {
                const auto index = Cell(x + c.x, c.y, z + c.z);
                overlay[index] = c.block;
                if (c.depth && !levels)
                    levels = std::make_unique<uint8_t[]>(32 * 32 * 128);
                if (levels)
                    levels[index] = c.depth;
            }
        }

        void Vein(int x, int y, int z, int size, uint8_t block) {
            constexpr float pi = std::numbers::pi_v<float>;
            const float angle = random.NextFloat() * pi;
            const float vx = Trig(angle) * size / 8, vz = Trig(angle, true) * size / 8;
            const double x0 = float(baseX + x + 8) + vx, x1 = float(baseX + x + 8) - vx;
            const double z0 = float(baseZ + z + 8) + vz, z1 = float(baseZ + z + 8) - vz;
            const double y0 = y + random.NextInt(3) + 2, y1 = y + random.NextInt(3) + 2;
            for (int n = 0; n <= size; ++n) {
                const double cx = x0 + (x1 - x0) * n / size - baseX;
                const double cy = y0 + (y1 - y0) * n / size;
                const double cz = z0 + (z1 - z0) * n / size - baseZ;
                const double radius = 0.5 + (Trig(n * pi / size) + 1) * random.NextDouble() * size / 32;
                for (int i = int(std::floor(cx - radius)); i <= cx + radius; ++i) {
                    const double u = (i + 0.5 - cx) / radius;
                    if (u * u >= 1)
                        continue;
                    for (int j = int(std::floor(cy - radius)); j <= cy + radius; ++j) {
                        const double v = (j + 0.5 - cy) / radius, uv = u * u + v * v;
                        if (uv >= 1)
                            continue;
                        for (int k = int(std::floor(cz - radius)); k <= cz + radius; ++k) {
                            const double w = (k + 0.5 - cz) / radius;
                            if (uv + w * w < 1 && Get(i, j, k) == (block == 82 ? 12 : 1))
                                Set(i, j, k, block);
                        }
                    }
                }
            }
        }

        Population Finish() {
            return std::move(changes);
        }

        Population Run(Habitat biome, double noise, bool propagate = true,
                       const BetaClimate* climate = nullptr) {
            serverLighting = propagate;
            if (random.NextInt(4) == 0) {
                const int x = random.NextInt(16), y = random.NextInt(128), z = random.NextInt(16);
                Lake(x, y, z, 9);
            }
            if (random.NextInt(8) == 0) {
                const int x = random.NextInt(16), y = random.NextInt(random.NextInt(120) + 8);
                const int z = random.NextInt(16);
                if (y < 64 || random.NextInt(10) == 0)
                    Lake(x, y, z, 11);
            }
            for (int i = 0; i < 8; ++i)
                PlaceDungeon();
            struct Deposit {
                int attempts, height, size;
                uint8_t id;
            };
            constexpr Deposit deposits[] = {{10, 128, 32, 82}, {20, 128, 32, 3}, {10, 128, 32, 13},
                                            {20, 128, 16, 16}, {20, 64, 8, 15},  {2, 32, 8, 14},
                                            {8, 16, 7, 73},    {1, 16, 7, 56},   {1, 16, 6, 21}};
            for (auto [attempts, height, size, id] : deposits)
                for (int n = 0; n < attempts; ++n) {
                    const int x = random.NextInt(16);
                    int y = random.NextInt(height);
                    if (id == 21)
                        y += random.NextInt(16);
                    const int z = random.NextInt(16);
                    if (id != 82 || Get(x, y, z) == 9)
                        Vein(x, y, z, size, id);
                }
            const int density = int((noise / 8 + random.NextDouble() * 4 + 4) / 3);
            int trees = random.NextInt(10) == 0;
            if (biome == Habitat::Forest || biome == Habitat::Taiga || biome == Habitat::Rainforest)
                trees += density + 5;
            else if (biome == Habitat::Seasonal)
                trees += density + 2;
            else if (biome == Habitat::Desert || biome == Habitat::Tundra || biome == Habitat::Plains)
                trees -= 20;
            for (int n = 0; n < trees; ++n)
                Tree(biome);
            const int flowers = biome == Habitat::Forest || biome == Habitat::Taiga ? 2
                                : biome == Habitat::Seasonal                        ? 4
                                : biome == Habitat::Plains                          ? 3
                                                                                    : 0;
            for (int n = 0; n < flowers; ++n)
                Patch(37);
            const int grass = biome == Habitat::Rainforest || biome == Habitat::Plains ? 10
                              : biome == Habitat::Forest || biome == Habitat::Seasonal ? 2
                              : biome == Habitat::Taiga                                ? 1
                                                                                       : 0;
            for (int n = 0; n < grass; ++n) {
                const bool fern = biome == Habitat::Rainforest && random.NextInt(3) != 0;
                Patch(fern ? 104 : 31, 128);
            }
            if (biome == Habitat::Desert)
                for (int n = 0; n < 2; ++n)
                    Patch(32, 4);
            if (!random.NextInt(2))
                Patch(38);
            if (!random.NextInt(4))
                Patch(39);
            if (!random.NextInt(8))
                Patch(40);
            for (int n = 0; n < 10; ++n)
                Reeds();
            if (!random.NextInt(32))
                Patch(86);
            if (biome == Habitat::Desert)
                for (int n = 0; n < 10; ++n)
                    Patch(81, 10);
            for (int n = 0; n < 50; ++n)
                Spring(false, propagate);
            for (int n = 0; n < 20; ++n)
                Spring(true, propagate);
            // Beta places snow in the offset decoration square, before the
            // next origin probes the resulting tree and plant heights.
            if (climate)
                for (int x = 8; x < 24; ++x)
                    for (int z = 8; z < 24; ++z) {
                        const auto point = climate->ClimateAtPoint(baseX + x, baseZ + z);
                        SnowColumn(
                            point.temperature,
                            [&](int y) {
                                return Get(x, y, z);
                            },
                            [&](int y, uint8_t id) {
                                Set(x, y, z, id);
                            });
                    }
            return Finish();
        }
    };
}
