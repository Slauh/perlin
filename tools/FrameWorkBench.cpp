#include "client/systems/gfx/QuadIndices.hpp"
#include "client/systems/renderer/gpu/terrain/TerrainDistanceSort.hpp"
#include "client/systems/renderer/gpu/terrain/TerrainGather.hpp"
#include "client/systems/renderer/gpu/terrain/TranslucentSort.hpp"
#include "client/systems/renderer/gpu/pack/PackVisibilityPolicy.hpp"
#include "world/level/Level.hpp"
#include "world/level/chunk/ChunkCodec.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <numeric>
#include <random>

using namespace perlin;

namespace {
    struct Run {
        uint32_t page, first, count;
        bool operator==(const Run&) const = default;
    };

    void Check(bool valid) {
        if (!valid)
            std::abort();
    }

    template <class Work> void Measure(const char* label, int repetitions, Work work) {
        const auto now = []() -> std::chrono::nanoseconds {
#if defined(CLOCK_THREAD_CPUTIME_ID)
            static const bool threadTime = std::getenv("PERLIN_BENCH_THREAD_TIME") != nullptr;
            if (threadTime) {
                timespec time{};
                Check(clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time) == 0);
                return std::chrono::seconds(time.tv_sec) + std::chrono::nanoseconds(time.tv_nsec);
            }
#endif
            using namespace std::chrono;
            return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch());
        };
        std::array<double, 301> samples;
        uint64_t sum = 0;
        for (auto& sample : samples) {
            const auto start = now();
            for (int i = 0; i < repetitions; ++i)
                sum += work(i);
            sample = std::chrono::duration<double, std::nano>(now() - start).count() / repetitions;
        }
        std::ranges::sort(samples);
        std::printf("%s %.1f %.1f %llu\n", label, samples[150], samples[297], (unsigned long long)sum);
    }
}

int main() {
    std::mt19937 rng(4381);
    for (unsigned bits : {1u, 2u, 3u, 4u, 5u, 6u, 8u, 16u}) {
        ChunkCodec::CellIndices ids;
        for (auto& id : ids)
            id = static_cast<uint16_t>(rng() & ((1u << bits) - 1));
        std::vector<uint8_t> packed{91};
        const auto label = "pack_" + std::to_string(bits);
        Measure(label.c_str(), 32, [&](int i) {
            packed.resize(1);
            ChunkCodec::PackIndices(packed, ids, bits);
            return packed[i + 1];
        });
        Check(packed[0] == 91);
        size_t cursor = 1;
        for (size_t i = 0; i < ids.size();) {
            uint32_t word = 0;
            for (unsigned slot = 0; slot < 32 / bits && i < ids.size(); ++slot)
                word |= uint32_t(ids[i++]) << (bits * slot);
            for (int b = 0; b < 4; ++b)
                Check(packed.at(cursor++) == uint8_t(word >> (8 * b)));
        }
        Check(cursor == packed.size());
        PaletteStorage storage;
        storage.bitsPerBlock = bits;
        storage.palette.resize(1u << bits);
        storage.words.resize((packed.size() - 1) / 4);
        std::memcpy(storage.words.data(), packed.data() + 1, packed.size() - 1);
        ChunkCodec::CellIndices decoded;
        Measure(("unpack_" + std::to_string(bits)).c_str(), 32, [&](int i) {
            Check(ChunkCodec::ExpandIndices(storage, decoded));
            return decoded[i];
        });
        Check(decoded == ids);
        storage.palette.resize(1);
        Check(!ChunkCodec::ExpandIndices(storage, decoded));
        storage.words.pop_back();
        Check(!ChunkCodec::ExpandIndices(storage, decoded));
    }
    std::array<uint8_t, kCells> cells;
    Level level;
    auto& chunk = level.chunks[{0, 0}];
    for (int i = 0; i < kCells; ++i)
        cells[i] = uint8_t((i >> 10) + 4 * ((i >> 6) & 3) + 16 * ((i >> 2) & 3));
    chunk.SetBiomeSection(4, cells.data());
    std::printf("section_bytes %zu\n", chunk.Section(4)->Bytes());
    Measure("biome_store", 40, [&](int) {
        chunk.SetBiomeSection(4, cells.data());
        return chunk.GetBiome(3, 5, 6);
    });
    Measure("biome_match", 40, [&](int) { return chunk.BiomeSectionEquals(4, cells.data()); });
    std::vector<uint8_t> encoded;
    Measure("biome_write", 16, [&](int) {
        encoded.clear();
        ChunkCodec::WriteBiomes(encoded, *chunk.Section(4));
        return encoded.size();
    });
    for (int i = 0; i < kCells; ++i)
        cells[i] = uint8_t(i / 16);
    chunk.SetBiomeSection(4, cells.data());
    std::printf("plane_bytes %zu\n", chunk.Section(4)->Bytes());
    Measure("plane_store", 40, [&](int) {
        chunk.SetBiomeSection(4, cells.data());
        return chunk.GetBiome(3, 5, 6);
    });
    for (auto& value : cells)
        value = uint8_t(rng());
    chunk.SetBiomeSection(4, cells.data());
    std::printf("dense_bytes %zu\n", chunk.Section(4)->Bytes());
    Measure("dense_store", 40, [&](int) {
        chunk.SetBiomeSection(4, cells.data());
        return chunk.GetBiome(3, 5, 6);
    });
    Measure("dense_match", 40, [&](int) { return chunk.BiomeSectionEquals(4, cells.data()); });
    Measure("biome_neighbors", 256, [&](int i) {
        return level.BiomeNeighborhood(i % 16, 5, i / 16)[12];
    });
    for (int test = 0; test < 100; ++test) {
        std::array<uint8_t, 64> values;
        for (auto& value : values)
            value = uint8_t(rng());
        for (int i = 0; i < kCells; ++i)
            cells[i] = values[(i >> 10) + 4 * ((i >> 6) & 3) + 16 * ((i >> 2) & 3)];
        if (test % 3 == 0)
            for (int i = 0; i < kCells; ++i)
                cells[i] = uint8_t(i / 16 + test);
        if (test % 2)
            cells.back() ^= 1;
        chunk.SetBiomeSection(4, cells.data());
        Check(chunk.BiomeSectionEquals(4, cells.data()));
        for (int center = -2; center < 18; ++center) {
            const auto samples = level.BiomeNeighborhood(center, 7, center);
            size_t index = 0;
            for (int z = center - 2; z <= center + 2; ++z)
                for (int x = center - 2; x <= center + 2; ++x)
                    Check(samples[index++] == level.GetBiome(x, 7, z));
        }
        std::array<uint8_t, kCells> local;
        for (int i = 0; i < kCells; ++i)
            local[SwapOrder(i)] = cells[i];
        ChunkSection rebuilt;
        rebuilt.SetBiomes(local.data());
        Check(rebuilt.EqualsWithBiomes(*chunk.Section(4)));
        chunk.SetBiomeSection(5, cells.data());
        Check(chunk.Section(4)->biomes == chunk.Section(5)->biomes);
#ifndef PERLIN_BENCH_BASELINE
        std::array<uint8_t, 16> row;
        for (int i = 0; i < kCells; i += 16) {
            rebuilt.CopyBiomeRow(i, 16, row.data());
            Check(!std::memcmp(row.data(), local.data() + i, 16));
            for (int offset = 0; offset < 15; ++offset) {
                rebuilt.CopyBiomeRow(i + offset, 2, row.data());
                Check(!std::memcmp(row.data(), local.data() + i + offset, 2));
            }
        }
#endif
        const auto wire = ChunkCodec::BiomesToWire(*chunk.Section(4));
        for (int i = 0; i < kCells; ++i) {
            Check(wire.palette[wire.indices[i]] == cells[i]);
            Check(chunk.Section(4)->Biome(SwapOrder(i)) == cells[i]);
        }
    }
    std::array<uint16_t, kCells> blocks;
    for (int first : {0, 1741, kCells}) {
        blocks.fill(0);
        if (first < kCells)
            blocks[first] = 65535;
        const auto label = "liquid_" + std::to_string(first);
        Measure(label.c_str(), 64, [&](int i) {
            return AnyNonZeroId(blocks.data(), kCells - i);
        });
    }
    blocks.fill(32);
    chunk.SetSection(4, blocks.data());
    Measure("uniform_match", 40, [&](int) { return chunk.SectionEquals(4, blocks.data(), nullptr); });
    for (auto& block : blocks)
        block = uint16_t(rng() % 17);
    chunk.SetSection(4, blocks.data());
    Measure("snapshot", 4, [&](int i) {
        const auto result = level.SnapshotRegion(0, 0, 0, 16, 16, 16);
        return result[i].primary;
    });
    for (int offset = -17; offset <= 17; ++offset) {
        const auto result = level.SnapshotRegion(offset, -2, -3, 32, 6, 20);
        size_t at = 0;
        for (int y = -2; y < 4; ++y)
            for (int z = -3; z < 17; ++z)
                for (int x = offset; x < offset + 32; ++x) {
                    const auto& cell = result.at(at++);
                    const bool loaded = x >= 0 && x < 16 && z >= 0 && z < 16;
                    Check(cell.loaded == loaded);
                    Check(cell.primary == (loaded ? chunk.Get(x, y, z) : 0));
                    Check(cell.biome == (loaded ? chunk.GetBiome(x, y, z) : 0));
                }
    }
    for (int pattern : {0, 1, 2}) {
        Cells16 section;
        for (int i = 0; i < kCells; ++i)
            blocks[i] = pattern == 0 ? i / 256 : pattern == 1 ? i % 13 : i;
        section.LoadPlain(blocks.data());
        section.Pack();
        const std::string kind = pattern == 0 ? "flat" : pattern == 1 ? "mixed" : "wide";
        Measure(("load_" + kind).c_str(), 16, [&](int i) {
            section.Load(blocks.data());
            return section.Get(i);
        });
        Measure(("wire_" + kind).c_str(), 16, [&](int i) {
            auto wire = ChunkCodec::ToWire(section, 0);
            return wire.palette[wire.indices[i]];
        });
        const auto wire = ChunkCodec::ToWire(section, 0);
        for (int i = 0; i < kCells; ++i)
            Check(wire.palette.at(wire.indices[i]) == blocks[SwapOrder(i)]);
        chunk.SetSection(4, blocks.data());
        Measure(("match_" + kind).c_str(), 16, [&](int) {
            return chunk.SectionEquals(4, blocks.data(), nullptr);
        });
        Check(chunk.SectionEquals(4, blocks.data(), nullptr));
        for (int pos : {0, 16, 1107, kCells - 1}) {
            ++blocks[pos];
            Check(!chunk.SectionEquals(4, blocks.data(), nullptr));
            --blocks[pos];
        }
        std::array<uint16_t, kCells> copied;
        Measure(pattern == 0 ? "mesh_flat" : pattern == 1 ? "mesh_mixed" : "mesh_wide", 32, [&](int i) {
            for (int cell = 0; cell < kCells; cell += 16) {
#ifdef PERLIN_BENCH_BASELINE
                section.CopyOut(cell, 16, copied.data() + cell);
#else
                section.CopyMeshRow(cell, 16, copied.data() + cell);
#endif
            }
            return copied[i];
        });
        Check(copied == blocks);
        for (int i = 0; i < kCells; ++i) {
#ifdef PERLIN_BENCH_BASELINE
            section.CopyOut(i, 1, &copied[i]);
#else
            section.CopyMeshRow(i, 1, &copied[i]);
#endif
            Check(copied[i] == blocks[i]);
        }
    }
    struct Visible {
        uint64_t index;
        float distance;
        uint32_t mask, first, last;
    };
    std::vector<Visible> source, visible, scratch;
    for (unsigned i = 0; i < 8192; ++i)
        source.push_back({i, float(rng() % 1000000), 0, 0, 0});
    Measure("terrain_distance", 2, [&](int i) {
        visible = source;
        gpu::SortTerrainDistances(visible, scratch);
        return unsigned(visible[i].distance);
    });
    Check(std::ranges::is_sorted(visible, {}, &Visible::distance));
    std::vector<gpu::QuadSortKey> keys, sorted;
    for (uint32_t i = 0; i < 4096; ++i)
        keys.emplace_back(float(rng() % 3000), i);
    Measure("translucent", 4, [&](int i) {
        sorted = keys;
        gpu::SortQuadKeys(sorted);
        return sorted[i].second;
    });
    std::ranges::stable_sort(keys, std::greater<>(), &gpu::QuadSortKey::first);
    Check(sorted == keys);
    // Rotate through distinct sub-block eye positions without charging
    // distance calculation or reference sorting to the measured region.
    std::array<std::vector<gpu::QuadSortKey>, 16> cameras;
    for (size_t frame = 0; frame < cameras.size(); ++frame) {
        auto& batch = cameras[frame];
        for (uint32_t i = 0; i < 4096; ++i) {
            const float dx = float(i % 16) - (8.675f + float(frame) * 0.13f);
            const float dy = float(i / 16 % 16) - 3.554f;
            const float dz = float(i / 256) - (10.125f - float(frame) * 0.07f);
            batch.emplace_back(dx * dx + dy * dy + dz * dz, i);
        }
        sorted = batch;
        gpu::SortQuadKeys(sorted);
        auto reference = batch;
        std::ranges::stable_sort(reference, std::greater<>(), &gpu::QuadSortKey::first);
        Check(sorted == reference);
    }
    size_t camera = 0;
    Measure("translucent_camera", 4, [&](int i) {
        sorted = cameras[camera++ % cameras.size()];
        gpu::SortQuadKeys(sorted);
        return sorted[i].second;
    });
    std::vector<Run> input, previous, runs;
    for (uint32_t i = 0; i < 8192; ++i)
        input.push_back({i % 23, i * 120, 60});
    std::ranges::shuffle(input, rng);
    Measure("shadow_8192", 2, [&](int) {
        std::swap(input[0], input[1]);
        gpu::UpdateShadowRuns(input, previous, runs);
        return runs.back().first;
    });
    std::ranges::sort(input, [](Run a, Run b) {
        return a.page != b.page ? a.page < b.page : a.first < b.first;
    });
    Check(input == runs);
    for (uint32_t count : {1u, 32u, 1023u, 1024u, 4097u}) {
        input.clear();
        for (uint32_t i = 0; i < count; ++i)
            input.push_back({uint32_t(rng() % 31) << 19, i * 6, 6});
        std::ranges::shuffle(input, rng);
        gpu::UpdateShadowRuns(input, previous, runs);
        Check(previous == input && !gpu::UpdateShadowRuns(input, previous, runs));
        std::ranges::sort(input, [](Run a, Run b) {
            return a.page != b.page ? a.page < b.page : a.first < b.first;
        });
        std::vector<Run> expected;
        for (auto r : input)
            if (!expected.empty() && expected.back().page == r.page &&
                expected.back().first + expected.back().count == r.first)
                expected.back().count += r.count;
            else
                expected.push_back(r);
        Check(runs == expected);
    }
    for (unsigned n = 0; n < 128; ++n) {
        std::vector<uint8_t> data(n * 24 + 2, 0xab);
        WriteQuadSuffix(data.data() + 1, n, 2 * n);
        Check(data.front() == 0xab && data.back() == 0xab);
        for (unsigned q = 0; q < n; ++q) {
            const unsigned v = (n + q) * 4;
            const unsigned ref[] = {v, v + 1, v + 2, v, v + 2, v + 3};
            Check(!std::memcmp(data.data() + 1 + q * 24, ref, 24));
        }
    }
    std::vector<Vertex> vertices(128);
    for (unsigned i = 0; i < vertices.size(); ++i) {
        auto& vertex = vertices[i];
        vertex.x = float(i);
        vertex.rgba = rng();
        vertex.light = rng();
    }
    std::vector<uint32_t> faces;
    for (unsigned i = 0; i < 128; i += 4) {
        const unsigned a = (i % 8) ? i : i + 1;
        const unsigned b = (i % 8) ? i + 1 : i;
        faces.insert(faces.end(), {a, b, i + 2, a, i + 2, i + 3});
    }
    for (unsigned stride : {20u, 24u, 28u, 48u}) {
        std::vector<uint8_t> data(128 * stride, 0x88), check(128 * stride, 0x77);
        for (auto* buffer : {&data, &check})
            gpu::GatherTerrainVertices(buffer->data(), vertices, faces, stride, stride == 24, stride == 20);
        Check(data == check);
        std::vector<uint32_t> order(32);
        std::iota(order.begin(), order.end(), 0u);
        gpu::StageQuadOrder(check.data(), data.data(), stride * 4, order);
        Check(data == check);
        std::ranges::shuffle(order, rng);
        gpu::StageQuadOrder(check.data(), data.data(), stride * 4, order);
        for (size_t q = 0; q < order.size(); ++q)
            Check(!std::memcmp(check.data() + q * stride * 4, data.data() + order[q] * stride * 4,
                               stride * 4));
    }
    std::vector<uint8_t> indices(8192 * 24 + 2, 0xcd);
    Measure("quad_8192", 32, [&](int i) {
        WriteQuadSuffix(indices.data() + 1, i, 8192 + i);
        return indices[1];
    });
    Check(indices.front() == 0xcd && indices.back() == 0xcd);
    for (int q = 0; q < 8192; ++q) {
        const unsigned base = (q + 31) * 4;
        const unsigned expected[] = {base, base + 1, base + 2, base, base + 2, base + 3};
        Check(!std::memcmp(indices.data() + 1 + q * 24, expected, 24));
    }
}
