#pragma once
#include "BetaPopulation.hpp"
#include <mutex>
#include <map>
#include <tuple>
#include <algorithm>

namespace perlin::server::beta {
    // Keep a single owner for every population origin, including origins that
    // straddle a tile. The halo lets the first row see features from its west
    // and north. Only the inner passes publish changes to destination chunks.
    class BetaRegion {
    public:
        // An isolated sweep has no spawn probes, scheduled lighting or liquid updates.
        enum class PopulationMode { Live, IsolatedSweep };

        struct Column {
            Blocks blocks;
            Climate climate;
        };

    private:
        static constexpr int width = 8;
        static constexpr int halo = 1;
        static constexpr int span = width + 2 * halo;
        static constexpr int cacheSide = 2 * width + halo + 1;
        struct Tile {
            std::mutex lock;
            int x = 0, z = 0;
            std::array<std::shared_ptr<const Population>, span * span> passes;
        };
        template <class T> struct Entry {
            std::mutex lock;
            int x = 0, z = 0;
            std::shared_ptr<const T> data;

            template <class Make> std::shared_ptr<const T> Get(int cx, int cz, Make make) {
                std::lock_guard guard(lock);
                if (!data || x != cx || z != cz) {
                    data = make();
                    x = cx;
                    z = cz;
                }
                return data;
            }
        };

        PopulationMode mode;
        int64_t seed, saltX, saltZ;
        BetaTerrain terrain;
        mutable std::array<Entry<Column>, cacheSide * cacheSide> raw;
        mutable std::array<Tile, 4> tiles;

        // The original server probes random columns for a sand beach before
        // its x-major spawn sweep. Already loaded chunks can complete a 2x2
        // neighborhood early. Keep this order independent of worker timing.
        using Point = std::pair<int, int>;
        using Time = std::tuple<int, int, int>;
        std::map<Point, int> probes;
        Point spawn{};
        bool beach = false;

        Time Loaded(int x, int z) const {
            const auto it = probes.find({x, z});
            return it == probes.end() ? Time{0, x, z} : Time{-1, it->second, 0};
        }

        auto Order(int x, int z) const {
            // A single load checks self, west, north, then northwest.
            auto last = std::pair{Loaded(x, z), 0};
            for (int q = 1; q < 4; ++q)
                last = std::max(last, std::pair{Loaded(x + q % 2, z + q / 2), q});
            return last;
        }

        void ProbeSpawn(int64_t randomSeed) {
            Random rng(randomSeed);
            auto& [x, z] = spawn;
            for (int attempt = 0; attempt < 256; ++attempt) {
                probes.try_emplace({x >> 4, z >> 4}, attempt);
                const auto column = Base(x >> 4, z >> 4);
                const auto* blocks = &column->blocks[Index(x & 15, 0, z & 15)];
                int y = 63;
                while (y < 127 && blocks[y + 1])
                    ++y;
                if (blocks[y] == 12) {
                    beach = true;
                    break;
                }
                x += rng.NextInt(64);
                x -= rng.NextInt(64);
                z += rng.NextInt(64);
                z -= rng.NextInt(64);
            }
        }

        // Every dependency strictly precedes this pass within the locked tile.
        const Population& Compute(Tile& tile, int i, int j) const {
            auto& slot = tile.passes[i * span + j];
            if (slot)
                return *slot;
            const int cx = tile.x * width + i - halo, cz = tile.z * width + j - halo;
            const auto order = Order(cx, cz);
            std::array<Point, 8> prior;
            int count = 0;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dz = -1; dz <= 1; ++dz)
                    if (unsigned(i + dx) < span && unsigned(j + dz) < span && Order(cx + dx, cz + dz) < order)
                        prior[count++] = {dx, dz};
            std::sort(prior.begin(), prior.begin() + count, [&](Point a, Point b) {
                return Order(cx + a.first, cz + a.second) < Order(cx + b.first, cz + b.second);
            });
            std::array<const Population*, 8> earlier{};
            for (int k = 0; k < count; ++k)
                earlier[k] = &Compute(tile, i + prior[k].first, j + prior[k].second);

            const std::array columns{Base(cx, cz), Base(cx + 1, cz), Base(cx, cz + 1), Base(cx + 1, cz + 1)};
            std::array<std::shared_ptr<const Column>, 16> neighbors;
            const auto sample = [&](int u, int h, int v) {
                if (unsigned(u) >= 32 || unsigned(v) >= 32) {
                    const int x = u >> 4, z = v >> 4;
                    auto& column = neighbors[Population::Slot(x, z)];
                    if (!column)
                        column = Base(cx + x, cz + z);
                    return column->blocks[Index(u & 15, h, v & 15)];
                }
                return columns[u / 16 + 2 * (v / 16)]->blocks[Index(u & 15, h, v & 15)];
            };
            const auto mixed = bedrock::WrapAdd(bedrock::WrapMul(cx, saltX), bedrock::WrapMul(cz, saltZ));
            Decorator pass(sample, seed ^ mixed, cx * 16, cz * 16, true);
            for (int k = 0; k < count; ++k) {
                const auto [dx, dz] = prior[k];
                for (int q = 0; q < 4; ++q) {
                    const int u = q % 2 - dx, v = q / 2 - dz;
                    pass.Inherit(q, earlier[k]->Edits(u, v));
                }
            }
            // Immediate liquid updates require an eight-block loaded margin.
            for (int u = -2; u <= 3; ++u)
                for (int v = -2; v <= 3; ++v)
                    if (Loaded(cx + u, cz + v) > order.first)
                        pass.Missing(u, v);
            const auto biome = terrain.ClimateAtPoint(cx * 16 + 16, cz * 16 + 16).Vegetation();
            slot = std::make_shared<Population>(
                pass.Run(biome, terrain.TreeNoise(cx * 16, cz * 16), mode == PopulationMode::Live, &terrain));
            return *slot;
        }

    public:
        explicit BetaRegion(int64_t worldSeed) : BetaRegion(worldSeed, worldSeed) {}

        BetaRegion(int64_t worldSeed, int64_t spawnSeed, PopulationMode population = PopulationMode::Live)
            : mode(population), seed(worldSeed), terrain(seed) {
            Random world(seed);
            saltX = world.NextLong() / 2 * 2 + 1;
            saltZ = world.NextLong() / 2 * 2 + 1;
            if (mode == PopulationMode::Live)
                ProbeSpawn(spawnSeed);
        }

        bool Spawn(int& x, int& z) const {
            if (!beach)
                return false;
            x = spawn.first;
            z = spawn.second;
            return true;
        }

        const BetaTerrain& Terrain() const {
            return terrain;
        }

        std::shared_ptr<const Column> Base(int x, int z) const {
            const auto wrap = [](int n) {
                return (n % cacheSide + cacheSide) % cacheSide;
            };
            return raw[wrap(x) * cacheSide + wrap(z)].Get(x, z, [&] {
                auto base = std::make_shared_for_overwrite<Column>();
                base->climate = terrain.Weather(x * 16, z * 16);
                terrain.Generate(x, z, base->climate, base->blocks);
                terrain.Surface(x, z, base->climate, base->blocks);
                Carve(seed, x, z, base->blocks);
                return base;
            });
        }

        // Keep finalization in the compact block-ID space. The sink gets
        // sparse edits and never needs to decode compressed output sections.
        template <class Write, class Rooms, class Fall>
        Blocks ComposePending(int cx, int cz, Write write, Rooms rooms, Fall fall) const {
            const auto base = Base(cx, cz);
            Blocks result = base->blocks;
            std::array<Point, 16> origins{};
            int count = 0;
            for (int u = -2; u <= 1; ++u)
                for (int v = -2; v <= 1; ++v)
                    origins[count++] = {u, v};
            std::sort(origins.begin(), origins.end(), [&](Point a, Point b) {
                return Order(cx + a.first, cz + a.second) < Order(cx + b.first, cz + b.second);
            });
            for (const auto& [dx, dz] : origins) {
                const auto pass = At(cx + dx, cz + dz);
                for (const auto& change : pass->Edits(-dx, -dz)) {
                    auto& id = result[Index(change.x, change.y, change.z)];
                    if (id == change.block && (id < 8 || id > 11))
                        continue;
                    id = change.block;
                    write(change);
                }
                if (unsigned(-dx) >= 2 || unsigned(-dz) >= 2)
                    continue;
                for (const auto& change : pass->falls[-dx - 2 * dz])
                    fall(change);
                if (!pass->rooms.empty())
                    rooms(dx, dz, pass->rooms);
            }
            return result;
        }

        // Test and preview callers may request the state after gravity ticks.
        // The live backend schedules the events through its normal tick queue.
        template <class Write, class Rooms>
        Blocks Compose(int cx, int cz, Write write, Rooms rooms, bool settle = true) const {
            std::vector<Change> falls;
            auto result = ComposePending(cx, cz, write, rooms, [&](const Change& c) {
                if (settle)
                    falls.push_back(c);
            });
            for (const auto& c : falls) {
                auto* column = &result[Index(c.x, 0, c.z)];
                int target = c.y;
                while (target &&
                       (!column[target - 1] || (column[target - 1] >= 8 && column[target - 1] <= 11)))
                    --target;
                if (target == c.y)
                    continue;
                for (int h = c.y; h < 128 && (column[h] == 12 || column[h] == 13); ++h) {
                    const auto id = column[h];
                    column[h] = 0;
                    column[target] = id;
                    write(Change{c.x, uint8_t(h), c.z, 0});
                    write(Change{c.x, uint8_t(target++), c.z, id});
                }
            }
            return result;
        }

        std::shared_ptr<const Population> At(int x, int z) const {
            const int u = x & (width - 1), v = z & (width - 1);
            const int tx = (x - u) / width, tz = (z - v) / width;
            auto& tile = tiles[(tx & 1) * 2 + (tz & 1)];
            std::lock_guard guard(tile.lock);
            if (tile.x != tx || tile.z != tz) {
                tile.passes.fill(nullptr);
                tile.x = tx;
                tile.z = tz;
            }
            Compute(tile, u + halo, v + halo);
            return tile.passes[(u + halo) * span + v + halo];
        }
    };
}
