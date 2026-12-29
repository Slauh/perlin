#include "world/level/levelgen/end/EndCity.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"

namespace perlin::server::theend {
    CityPoint CityPoint::Rotate(int turn) const {
        switch (turn & 3) {
        case 1:
            return {-z, y, x};
        case 2:
            return {-x, y, -z};
        case 3:
            return {z, y, -x};
        default:
            return *this;
        }
    }
    bool CityPiece::Intersects(const CityPiece& b) const {
        return high.x >= b.low.x && low.x <= b.high.x && high.y >= b.low.y && low.y <= b.high.y &&
               high.z >= b.low.z && low.z <= b.high.z;
    }
    namespace {
        using bedrock::MersenneTwister;
        constexpr int spacing = 20, salt = 10387313, spread = 9;
        int Region(int v) {
            return v / spacing - (v % spacing < 0);
        }
        int Rotation(int x, int z) {
            return static_cast<int>(MersenneTwister(uint32_t(x) + salt * uint32_t(z)).NextU32() & 3);
        }
        MersenneTwister RegionRandom(int64_t seed, int rx, int rz) {
            return MersenneTwister(bedrock::RegionSeed(static_cast<uint32_t>(seed), rx, rz, salt));
        }
        struct Part {
            std::string_view name;
            CityPoint size;
        };
        constexpr Part base{"base_floor", {10, 4, 10}}, second{"second_floor", {12, 8, 12}},
            third{"third_floor", {14, 8, 14}}, roof{"third_roof", {16, 2, 16}}, cap{"tower_top", {9, 5, 9}},
            shaft{"tower_piece", {7, 4, 7}}, landing{"bridge_end", {5, 6, 2}},
            span{"bridge_piece", {5, 6, 4}}, middle{"fat_tower_middle", {13, 8, 13}};
        enum class Kind { Tower, Wide, Bridge, House };
        struct Door {
            int turn;
            CityPoint offset;
        };
        constexpr Door narrowDoors[] = {{0, {1, -1, 0}}, {1, {6, -1, 1}}, {3, {0, -1, 5}}, {2, {5, -1, 6}}};
        constexpr Door wideDoors[] = {{0, {4, -1, 0}}, {1, {12, -1, 4}}, {3, {0, -1, 8}}, {2, {8, -1, 12}}};
        struct Layout {
            MersenneTwister rng;
            City pieces;
            bool ship = false;
            size_t first = 0;
            CityPiece Put(Part part, CityPoint pos, int rot, bool overwrite = true) {
                const auto v = (part.size + CityPoint{-1, -1, -1}).Rotate(rot);
                CityPoint lo{std::min(0, v.x), 0, std::min(0, v.z)},
                    hi{std::max(0, v.x), v.y, std::max(0, v.z)};
                pieces.push_back({part.name, pos, part.size, pos + lo, pos + hi, rot, overwrite});
                return pieces.back();
            }
            CityPiece Add(CityPiece from, CityPoint offset, Part part, bool replace = true, int turn = 0) {
                return Put(part, from.pos + offset.Rotate(from.rotation), (from.rotation + turn) & 3,
                           replace);
            }
            bool Extend(Kind kind, int depth, CityPiece parent, CityPoint offset = {}) {
                if (depth >= 9)
                    return false;
                const size_t start = pieces.size(), previous = first;
                first = start;
                bool ok = true;
                switch (kind) {
                case Kind::Tower:
                    ok = Tower(parent, depth);
                    break;
                case Kind::Wide:
                    Wide(parent, depth);
                    break;
                case Kind::Bridge:
                    ok = Bridge(parent, depth);
                    break;
                case Kind::House:
                    House(parent, depth, offset);
                    break;
                }
                first = previous;
                if (ok) {
                    const auto id = rng.NextU32();
                    for (size_t i = start; i < pieces.size() && ok; ++i) {
                        pieces[i].branch = id;
                        for (size_t j = first; j < start; ++j) {
                            if (!pieces[i].Intersects(pieces[j]))
                                continue;
                            ok = pieces[j].branch == 0;
                            break;
                        }
                    }
                }
                if (!ok)
                    pieces.resize(start);
                return ok;
            }
            void Doors(CityPiece p, int depth, std::span<const Door> doors) {
                for (const auto& door : doors) {
                    if (rng.NextBoolean())
                        Extend(Kind::Bridge, depth + 1, Add(p, door.offset, landing, true, door.turn));
                }
            }
            bool Tower(CityPiece p, int depth) {
                const CityPoint inset{3 + rng.NextInt(2), -3, 3 + rng.NextInt(2)};
                p = Add(p, inset, {"tower_base", {7, 7, 7}});
                p = Add(p, {0, 7, 0}, shaft);
                std::optional<CityPiece> from;
                if (!rng.NextInt(3))
                    from = p;
                const int n = rng.NextInt(3);
                for (int i = 0; i <= n; ++i) {
                    p = Add(p, {0, 4, 0}, shaft);
                    if (i < n && rng.NextBoolean())
                        from = p;
                }
                if (from)
                    Doors(*from, depth, narrowDoors);
                else if (depth != 7)
                    return Extend(Kind::Wide, depth + 1, p);
                Add(p, {-1, 4, -1}, cap);
                return true;
            }
            void Wide(CityPiece p, int depth) {
                p = Add(p, {-3, 4, -3}, {"fat_tower_base", {13, 4, 13}});
                p = Add(p, {0, 4, 0}, middle);
                for (int i = 0; i < 2 && rng.NextInt(3) != 0; ++i) {
                    p = Add(p, {0, 8, 0}, middle);
                    Doors(p, depth, wideDoors);
                }
                Add(p, {-2, 8, -2}, {"fat_tower_top", {17, 6, 17}});
            }
            bool Bridge(CityPiece p, int depth) {
                const int n = 1 + rng.NextInt(4);
                p = Add(p, {0, 0, -4}, span);
                int y = 0;
                for (int i = 0; i < n; ++i) {
                    if (rng.NextBoolean()) {
                        p = Add(p, {0, y, -4}, span);
                        y = 0;
                    } else {
                        if (rng.NextBoolean())
                            p = Add(p, {0, y, -4}, {"bridge_steep_stairs", {5, 7, 4}});
                        else
                            p = Add(p, {0, y, -8}, {"bridge_gentle_stairs", {5, 7, 8}});
                        y = 4;
                    }
                }
                if (!ship && !rng.NextInt(10 - depth)) {
                    Add(p, {rng.NextInt(8) - 8, y, rng.NextInt(10) - 70}, {"ship", {13, 24, 29}});
                    ship = true;
                } else if (!Extend(Kind::House, depth + 1, p, {-3, y + 1, -11}))
                    return false;
                Add(p, {4, y, 0}, landing, true, 2);
                return true;
            }
            void House(CityPiece p, int depth, CityPoint offset) {
                p = Add(p, offset, base);
                const int shape = rng.NextInt(3);
                if (!shape) {
                    Add(p, {-1, 4, -1}, {"base_roof", {12, 2, 12}});
                    return;
                }
                p = Add(p, {-1, 0, -1}, {"second_floor_2", {12, 8, 12}}, false);
                if (shape == 1)
                    p = Add(p, {-1, 8, -1}, {"second_roof", {14, 2, 14}}, false);
                else {
                    p = Add(p, {-1, 4, -1}, {"third_floor_c", {14, 8, 14}}, false);
                    p = Add(p, {-1, 8, -1}, roof);
                }
                Extend(Kind::Tower, depth + 1, p);
            }
        };
    }
    ChunkPos CityCandidate(int64_t seed, int rx, int rz) {
        auto rng = RegionRandom(seed, rx, rz);
        const auto offset = [&] {
            int first = rng.NextInt(spread);
            return (first + rng.NextInt(spread)) / 2;
        };
        return {rx * spacing + offset(), rz * spacing + offset()};
    }
    City PlanCity(int64_t seed, int cx, int cz, int y) {
        Layout layout{RegionRandom(seed, Region(cx), Region(cz)), {}};
        for (int i = 0; i < 4; ++i)
            layout.rng.NextInt(spread);
        auto p = layout.Put(base, {cx * 16 + 8, y, cz * 16 + 8}, Rotation(cx, cz));
        p = layout.Add(p, {-1, 0, -1}, second, false);
        p = layout.Add(p, {-1, 4, -1}, third, false);
        p = layout.Add(p, {-1, 8, -1}, roof);
        layout.Extend(Kind::Tower, 1, p);
        return std::move(layout.pieces);
    }
    std::shared_ptr<const City> EndCities::At(ChunkPos start) const {
        const auto [x, z] = start;
        return cache.Get(x, z, [&]() -> City {
            if (int64_t(x) * x + int64_t(z) * z <= 4096 || CityCandidate(seed, Region(x), Region(z)) != start)
                return {};
            auto grid = std::make_unique<std::array<float, 256 * kTerrainHeight>>();
            density.Fill(x, z, density.Islands(x, z, x + 1, z + 1), *grid);
            const int turn = Rotation(x, z);
            int low = kTerrainHeight;
            for (int px : {7, turn == 1 || turn == 2 ? 2 : 12}) {
                for (int pz : {7, turn >= 2 ? 2 : 12}) {
                    int y = kTerrainHeight;
                    while (y > 0 && (*grid)[(px * 16 + pz) * kTerrainHeight + y - 1] <= 0)
                        --y;
                    low = std::min(low, y);
                }
            }
            if (low < 60)
                return {};
            return PlanCity(seed, x, z, low);
        });
    }
    bool EndCities::Locate(int x, int z, int radius, int& foundX, int& foundZ) const {
        const int cx = x >> 4, cz = z >> 4;
        for (int r = 0; r <= std::min(100, radius / spacing + 1); ++r) {
            for (int dx = -r; dx <= r; ++dx) {
                for (int dz = -r; dz <= r; dz += std::abs(dx) == r ? 1 : 2 * r) {
                    auto p = CityCandidate(seed, Region(cx) + dx, Region(cz) + dz);
                    if (std::abs(p.x - cx) > radius || std::abs(p.z - cz) > radius || At(p)->empty())
                        continue;
                    foundX = p.x * 16 + 8;
                    foundZ = p.z * 16 + 8;
                    return true;
                }
            }
        }
        return false;
    }
}
