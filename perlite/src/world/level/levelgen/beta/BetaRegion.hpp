#pragma once
#include "BetaPopulation.hpp"
#include <mutex>

namespace perlin::server::beta {
    // Keep a single owner for every population origin, including origins that
    // straddle a tile. The halo lets the first row see features from its west
    // and north. Only the inner passes publish changes to destination chunks.
    class BetaRegion {
    public:
        struct Column {
            Blocks blocks;
            Climate climate;
        };

    private:
        static constexpr int width = 8;
        static constexpr int halo = 1;
        static constexpr int span = width + halo;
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

            template <class Make>
            std::shared_ptr<const T> Get(int cx, int cz, Make make) {
                std::lock_guard guard(lock);
                if (!data || x != cx || z != cz) {
                    data = make();
                    x = cx;
                    z = cz;
                }
                return data;
            }
        };

        int64_t seed, saltX, saltZ;
        BetaTerrain terrain;
        mutable std::array<Entry<Column>, cacheSide * cacheSide> raw;
        mutable std::array<Tile, 4> tiles;

        // All dependencies precede (i,j) in x-major order. The caller
        // owns this tile's lock. No other tile or mutable chunk is consulted.
        const Population& Compute(Tile& tile, int i, int j) const {
            auto& slot = tile.passes[i * span + j];
            if (slot)
                return *slot;
            const int cx = tile.x * width + i - halo, cz = tile.z * width + j - halo;
            const Population* west = i ? &Compute(tile, i - 1, j) : nullptr;
            const Population* north = j ? &Compute(tile, i, j - 1) : nullptr;
            const Population* northwest = i && j ? &Compute(tile, i - 1, j - 1) : nullptr;
            const Population* southwest = i && j + 1 < span ? &Compute(tile, i - 1, j + 1) : nullptr;

            const std::array columns{Base(cx, cz), Base(cx + 1, cz), Base(cx, cz + 1), Base(cx + 1, cz + 1)};
            const auto sample = [&](int u, int h, int v) {
                return columns[u / 16 + 2 * (v / 16)]->blocks[Index(u & 15, h, v & 15)];
            };
            const auto mixed = bedrock::WrapAdd(bedrock::WrapMul(cx, saltX), bedrock::WrapMul(cz, saltZ));
            Decorator pass(sample, seed ^ mixed, cx * 16, cz * 16);
            if (northwest)
                pass.Inherit(0, (*northwest)[3]);
            if (west) {
                pass.Inherit(0, (*west)[1]);
                pass.Inherit(2, (*west)[3]);
            }
            if (southwest)
                pass.Inherit(2, (*southwest)[1]);
            if (north) {
                pass.Inherit(0, (*north)[2]);
                pass.Inherit(1, (*north)[3]);
            }
            const auto biome = terrain.ClimateAtPoint(cx * 16 + 16, cz * 16 + 16).Vegetation();
            slot = std::make_shared<Population>(pass.Run(biome, terrain.TreeNoise(cx * 16, cz * 16)));
            return *slot;
        }

    public:
        explicit BetaRegion(int64_t worldSeed) : seed(worldSeed), terrain(seed) {
            Random world(seed);
            saltX = world.NextLong() / 2 * 2 + 1;
            saltZ = world.NextLong() / 2 * 2 + 1;
        }

        const BetaTerrain& Terrain() const { return terrain; }

        std::shared_ptr<const Column> Base(int x, int z) const {
            const auto wrap = [](int n) { return (n % cacheSide + cacheSide) % cacheSide; };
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
        template <class Write, class Rooms>
        Blocks Compose(int cx, int cz, Write write, Rooms rooms) const {
            const auto base = Base(cx, cz);
            Blocks result = base->blocks;
            for (int dx = -1; dx <= 0; ++dx)
                for (int dz = -1; dz <= 0; ++dz) {
                    const auto pass = At(cx + dx, cz + dz);
                    for (const auto& change : (*pass)[-dx - 2 * dz]) {
                        auto& id = result[Index(change.x, change.y, change.z)];
                        if (id == change.block && (id < 8 || id > 11))
                            continue;
                        id = change.block;
                        write(change);
                    }
                    if (!pass->rooms.empty())
                        rooms(dx, dz, pass->rooms);
                }
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z) {
                    auto* column = &result[Index(x, 0, z)];
                    const auto put = [&](int y, uint8_t id) {
                        column[y] = id;
                        write(Change{uint8_t(x), uint8_t(y), uint8_t(z), id});
                    };
                    FinishColumn(base->climate.temperature[x * 16 + z],
                                 [&](int y) { return column[y]; }, put);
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
