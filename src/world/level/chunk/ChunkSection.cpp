#include "world/level/chunk/ChunkSection.hpp"
#include "world/level/chunk/CellPaletteScratch.hpp"

#include <algorithm>
#include <cstring>
#include <utility>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace perlin {
    // Transpose 8x8 tiles at a fixed z, so that both sides use contiguous loads.
    void SwapOrder(const uint16_t* src, uint16_t* dst) {
#if defined(__SSE2__) || defined(_M_X64)
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; x += 8)
                for (int y = 0; y < 16; y += 8) {
                    const auto row = [&](int i) {
                        return _mm_loadu_si128(
                            reinterpret_cast<const __m128i*>(src + (x + i) * 256 + z * 16 + y));
                    };
                    const auto store = [&](int i, __m128i v) {
                        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + (y + i) * 256 + z * 16 + x), v);
                    };
                    const auto half = [&](int offset, __m128i a, __m128i b, __m128i c, __m128i d) {
                        const auto ab0 = _mm_unpacklo_epi32(a, b), ab1 = _mm_unpackhi_epi32(a, b);
                        const auto cd0 = _mm_unpacklo_epi32(c, d), cd1 = _mm_unpackhi_epi32(c, d);
                        store(offset, _mm_unpacklo_epi64(ab0, cd0));
                        store(offset + 1, _mm_unpackhi_epi64(ab0, cd0));
                        store(offset + 2, _mm_unpacklo_epi64(ab1, cd1));
                        store(offset + 3, _mm_unpackhi_epi64(ab1, cd1));
                    };
                    half(0, _mm_unpacklo_epi16(row(0), row(1)), _mm_unpacklo_epi16(row(2), row(3)),
                         _mm_unpacklo_epi16(row(4), row(5)), _mm_unpacklo_epi16(row(6), row(7)));
                    half(4, _mm_unpackhi_epi16(row(0), row(1)), _mm_unpackhi_epi16(row(2), row(3)),
                         _mm_unpackhi_epi16(row(4), row(5)), _mm_unpackhi_epi16(row(6), row(7)));
                }
#elif defined(__ARM_NEON)
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; x += 8)
                for (int y = 0; y < 16; y += 8) {
                    const auto rows = [&](int i) {
                        const uint16_t* row = src + (x + i) * 256 + z * 16 + y;
                        return vzipq_u16(vld1q_u16(row), vld1q_u16(row + 4 * 256));
                    };
                    const auto store = [&](int i, uint16x8_t v) {
                        vst1q_u16(dst + (y + i) * 256 + z * 16 + x, v);
                    };
                    const uint16x8x2_t r04 = rows(0), r15 = rows(1), r26 = rows(2), r37 = rows(3);
                    for (int half = 0; half < 2; ++half) {
                        const uint16x8x2_t even = vzipq_u16(r04.val[half], r26.val[half]);
                        const uint16x8x2_t odd = vzipq_u16(r15.val[half], r37.val[half]);
                        for (int pair = 0; pair < 2; ++pair) {
                            const uint16x8x2_t out = vzipq_u16(even.val[pair], odd.val[pair]);
                            store(half * 4 + pair * 2, out.val[0]);
                            store(half * 4 + pair * 2 + 1, out.val[1]);
                        }
                    }
                }
#else
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x)
                for (int y = 0; y < 16; ++y)
                    dst[y * 256 + z * 16 + x] = src[x * 256 + z * 16 + y];
#endif
    }

    void Cells16::Reset() {
        narrow.reset();
        wide.reset();
        palette.clear();
        palette.shrink_to_fit();
    }

    void Cells16::Fill(uint16_t value) {
        wide.reset();
        narrow = std::make_unique<uint8_t[]>(4096);
        palette.assign(1, value);
    }

    void Cells16::Widen() {
        auto out = std::make_unique_for_overwrite<uint16_t[]>(4096);
        for (size_t i = 0; i < 4096; i++)
            out[i] = palette[narrow[i]];
        wide = std::move(out);
        narrow.reset();
        palette.clear();
        palette.shrink_to_fit();
    }

    void Cells16::Set(int cell, uint16_t value) {
        if (Empty())
            Fill(0);
        if (wide) {
            wide[static_cast<size_t>(cell)] = value;
            return;
        }
        const auto it = std::ranges::find(palette, value);
        if (it != palette.end()) {
            narrow[static_cast<size_t>(cell)] = static_cast<uint8_t>(it - palette.begin());
            return;
        }
        if (palette.size() < 256) {
            palette.push_back(value);
            narrow[static_cast<size_t>(cell)] = static_cast<uint8_t>(palette.size() - 1);
            return;
        }
        Widen();
        wide[static_cast<size_t>(cell)] = value;
    }

    void Cells16::LoadLayers(const uint16_t* column) {
        uint16_t ids[16];
        size_t used = 0;
        if (!narrow)
            narrow = std::make_unique_for_overwrite<uint8_t[]>(kCells);
        for (int y = 0; y < 16; ++y) {
            const auto slot = std::find(ids, ids + used, column[y]) - ids;
            if (static_cast<size_t>(slot) == used)
                ids[used++] = column[y];
            std::memset(narrow.get() + y * 256, static_cast<int>(slot), 256);
        }
        palette.assign(ids, ids + used);
        wide.reset();
    }

    void Cells16::Load(const uint16_t* cells) {
        // Flat terrain and uniform sections need at most sixteen palette entries.
        if (cells[0] == cells[1] && cells[0] == cells[255]) {
            uint16_t column[16];
            size_t y = 0;
            for (; y < 16; ++y) {
                const auto* layer = cells + y * 256;
                if (std::memcmp(layer, layer + 1, 255 * sizeof(*layer)))
                    break;
                column[y] = layer[0];
            }
            if (y == 16) {
                LoadLayers(column);
                return;
            }
        }
        auto* slotOf = detail::CellPaletteScratch();
        // A narrow palette cannot grow past 256 entries. Build it on
        // the stack, then allocate the exact final size just once.
        uint16_t pal[256];
        size_t used = 0;
        // Avoid allocating an index array for sections that turn out wide.
        uint8_t idx[kCells];
        bool fits = true;
        // Most groups use only IDs already in the palette. A missing slot is -1, so a
        // single sign check covers the group. Replay misses in first-occurrence order.
        constexpr size_t group = 8;
        for (size_t i = 0; i < 4096 && fits; i += group) {
            // Long runs of air, stone and water use one table lookup
            // and one eight-byte store. Misses still use the ordered path.
            uint64_t halves[2];
            std::memcpy(halves, cells + i, sizeof(halves));
            if (halves[0] == halves[1] && halves[0] == cells[i] * uint64_t{0x0001000100010001}) {
                const int slot = slotOf[cells[i]];
                if (slot >= 0) {
                    std::memset(idx + i, slot, group);
                    continue;
                }
            }
            int combined = 0;
            for (size_t j = i; j < i + group; ++j) {
                const int slot = slotOf[cells[j]];
                combined |= slot;
                idx[j] = static_cast<uint8_t>(slot);
            }
            if (combined >= 0)
                continue;
            for (size_t j = i; j < i + group; ++j) {
                int16_t& slot = slotOf[cells[j]];
                if (slot < 0) {
                    if (used == 256) {
                        fits = false;
                        break;
                    }
                    slot = static_cast<int16_t>(used);
                    pal[used++] = cells[j];
                }
                idx[j] = static_cast<uint8_t>(slot);
            }
        }
        for (size_t i = 0; i < used; ++i)
            slotOf[pal[i]] = -1;
        if (fits) {
            if (!narrow)
                narrow = std::make_unique_for_overwrite<uint8_t[]>(kCells);
            std::memcpy(narrow.get(), idx, kCells);
            wide.reset();
            palette.assign(pal, pal + used);
            return;
        }
        narrow.reset();
        palette.clear();
        // Pack can discover a 257th ID. Keep the existing plain buffer
        // intact in that case, without allocating a replacement.
        if (cells == wide.get())
            return;
        auto plain = std::make_unique_for_overwrite<uint16_t[]>(kCells);
        std::memcpy(plain.get(), cells, kCells * sizeof(uint16_t));
        wide = std::move(plain);
    }

    void Cells16::CopyOut(int cell, int n, uint16_t* out) const {
        if (wide) {
            std::memcpy(out, wide.get() + cell, static_cast<size_t>(n) * sizeof(uint16_t));
            return;
        }
        const uint8_t* src = narrow.get() + cell;
        const uint16_t* pal = palette.data();
        for (int i = 0; i < n; i++)
            out[i] = pal[src[i]];
    }

    bool Cells16::AllZero(int cell, int n) const {
        if (narrow && n > 0) {
            const auto* start = narrow.get() + cell;
            // Each palette value has a unique index, including air.
            return palette[*start] == 0 && std::memcmp(start, start + 1, n - 1) == 0;
        }
        for (int i = 0; i < n; i++)
            if (Get(cell + i) != 0)
                return false;
        return true;
    }

    bool Cells16::Equals(const Cells16& other) const {
        if (Empty() || other.Empty())
            return Empty() && other.Empty();
        if (wide && other.wide)
            return std::memcmp(wide.get(), other.wide.get(), 4096 * sizeof(uint16_t)) == 0;
        if (narrow && other.narrow && palette == other.palette)
            return std::memcmp(narrow.get(), other.narrow.get(), 4096) == 0;
        for (int cell = 0; cell < 4096; ++cell)
            if (Get(cell) != other.Get(cell))
                return false;
        return true;
    }

    size_t Cells16::Bytes() const {
        return (narrow ? 4096 + palette.capacity() * sizeof(uint16_t) : 0) + (wide ? 8192 : 0);
    }

    Cells16 Cells16::Clone() const {
        Cells16 c;
        if (narrow) {
            c.narrow = std::make_unique_for_overwrite<uint8_t[]>(4096);
            std::memcpy(c.narrow.get(), narrow.get(), 4096);
            c.palette = palette;
        }
        if (wide) {
            c.wide = std::make_unique_for_overwrite<uint16_t[]>(4096);
            std::memcpy(c.wide.get(), wide.get(), 4096 * sizeof(uint16_t));
        }
        return c;
    }

    void Cells16::FillPlain(uint16_t value) {
        Reset();
        wide = std::make_unique_for_overwrite<uint16_t[]>(kCells);
        std::fill_n(wide.get(), kCells, value);
    }

    void Cells16::LoadPlain(const uint16_t* cells) {
        Reset();
        wide = std::make_unique_for_overwrite<uint16_t[]>(kCells);
        std::memcpy(wide.get(), cells, kCells * sizeof(uint16_t));
    }

    void Cells16::Pack() {
        if (wide)
            Load(wide.get());
    }

    SectionBlocks SectionBlocks::FromWire(const uint16_t* cells, const uint16_t* liquidCells) {
        SectionBlocks out;
        uint16_t local[kCells];
        // A uniform wire section is also a repeated column. Prove the
        // repetition once, then inspect just the first column for uniformity.
        if (!cells) {
            out.uniform = 0;
        } else if (std::memcmp(cells, cells + 16, (kCells - 16) * sizeof(*cells)) == 0) {
            if (std::memcmp(cells, cells + 1, 15 * sizeof(*cells)) == 0)
                out.uniform = cells[0];
            else
                out.blocks.LoadLayers(cells);
        } else {
            SwapOrder(cells, local);
            out.blocks.Load(local);
        }
        if (liquidCells && AnyNonZeroId(liquidCells, kCells)) {
            SwapOrder(liquidCells, local);
            out.liquid.Load(local);
        }
        return out;
    }

    SectionBlocks SectionBlocks::FromCells(const uint16_t* cells) {
        SectionBlocks out;
        if (std::memcmp(cells, cells + 1, (kCells - 1) * sizeof(*cells)) == 0)
            out.uniform = cells[0];
        else
            out.blocks.Load(cells);
        return out;
    }

    SectionBlocks SectionBlocks::Clone() const {
        return {blocks.Clone(), liquid.Clone(), uniform};
    }

    bool SectionBlocks::Equals(const SectionBlocks& other) const {
        if (!liquid.Equals(other.liquid))
            return false;
        if (blocks.Empty() && other.blocks.Empty())
            return uniform == other.uniform;
        if (!blocks.Empty() && !other.blocks.Empty())
            return blocks.Equals(other.blocks);
        for (int cell = 0; cell < kCells; ++cell)
            if (Block(cell) != other.Block(cell))
                return false;
        return true;
    }

    namespace {
        // Both layouts are 16 contiguous rows per slice. Compare every byte
        // before compressing, including the final row of each group.
        template <bool Wire> bool CompactBiomes(const uint8_t* cells, uint8_t* samples) {
            for (int a = 0; a < 16; a += 4) {
                const auto* slice = cells + a * 256;
                if (std::memcmp(slice, slice + 256, 3 * 256))
                    return false;
                for (int z = 0; z < 16; z += 4) {
                    const auto* row = slice + z * 16;
                    if (std::memcmp(row, row + 16, 48))
                        return false;
                    for (int b = 0; b < 16; b += 4) {
                        uint32_t group;
                        std::memcpy(&group, row + b, 4);
                        if (group != row[b] * 0x01010101u)
                            return false;
                        const int cell = Wire ? CellIndex(a, b, z) : CellIndex(b, a, z);
                        samples[ChunkSection::BiomeIndex(cell)] = row[b];
                    }
                }
            }
            return true;
        }

        void TransposeBiomes(const uint8_t* src, uint8_t* dst) {
#if defined(__SSE2__) || defined(_M_X64)
            // Transpose 8x8 bytes at a time. Each packed register holds
            // two adjacent output rows, separated by 256 bytes in memory.
            for (int z = 0; z < 16; ++z)
                for (int x = 0; x < 16; x += 8)
                    for (int y = 0; y < 16; y += 8) {
                        const auto row = [&](int i) {
                            const auto* p = src + WireIndex(x + i, y, z);
                            return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(p));
                        };
                        const auto store = [&](int i, __m128i pair) {
                            auto* p = dst + CellIndex(x, y + i, z);
                            _mm_storel_epi64(reinterpret_cast<__m128i*>(p), pair);
                            _mm_storel_epi64(reinterpret_cast<__m128i*>(p + 256), _mm_srli_si128(pair, 8));
                        };
                        const auto ab = _mm_unpacklo_epi8(row(0), row(1));
                        const auto cd = _mm_unpacklo_epi8(row(2), row(3));
                        const auto ef = _mm_unpacklo_epi8(row(4), row(5));
                        const auto gh = _mm_unpacklo_epi8(row(6), row(7));
                        const auto lo = _mm_unpacklo_epi16(ab, cd);
                        const auto hi = _mm_unpackhi_epi16(ab, cd);
                        const auto lo2 = _mm_unpacklo_epi16(ef, gh);
                        const auto hi2 = _mm_unpackhi_epi16(ef, gh);
                        store(0, _mm_unpacklo_epi32(lo, lo2));
                        store(2, _mm_unpackhi_epi32(lo, lo2));
                        store(4, _mm_unpacklo_epi32(hi, hi2));
                        store(6, _mm_unpackhi_epi32(hi, hi2));
                    }
#else
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z)
                    for (int y = 0; y < 16; ++y)
                        dst[CellIndex(x, y, z)] = *src++;
#endif
        }

        bool ColumnBiomes(const uint8_t* cells, uint8_t* plane) {
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z) {
                    const auto* column = cells + WireIndex(x, 0, z);
                    if (std::memcmp(column, column + 1, 15))
                        return false;
                    plane[CellIndex(x, 0, z)] = column[0];
                }
            return true;
        }

        template <bool Wire>
        void StoreBiomes(ChunkSection& section, const uint8_t* cells, const ChunkSection* below) {
            if (std::memcmp(cells, cells + 1, kCells - 1) == 0) {
                section.FillBiomes(cells[0]);
                return;
            }
            uint8_t local[kCells];
            size_t size = kCells;
            const auto* data = cells;
            if (CompactBiomes<Wire>(cells, local)) {
                size = 64;
                data = local;
            } else if constexpr (Wire) {
                if (ColumnBiomes(cells, local))
                    size = 256;
                else
                    TransposeBiomes(cells, local);
                data = local;
            } else if (!std::memcmp(cells, cells + 256, kCells - 256)) {
                size = 256;
            }
            if (below && below->biomes && below->biomeSize == size &&
                !std::memcmp(below->biomes.get(), data, size))
                section.biomes = below->biomes;
            else {
                auto grid = std::make_shared_for_overwrite<uint8_t[]>(size);
                std::memcpy(grid.get(), data, size);
                section.biomes = std::move(grid);
            }
            section.biomeSize = static_cast<uint16_t>(size);
        }
    }

    void ChunkSection::SetBiomes(const uint8_t* cells) {
        StoreBiomes<false>(*this, cells, nullptr);
    }

    void ChunkSection::SetWireBiomes(const uint8_t* cells, const ChunkSection* below) {
        StoreBiomes<true>(*this, cells, below);
    }

    bool ChunkSection::MatchesWireBiomes(const uint8_t* cells) const {
        if (!biomes)
            return cells[0] == uniformBiome && std::memcmp(cells, cells + 1, kCells - 1) == 0;
        if (biomeSize == 64) {
            uint8_t samples[64];
            return CompactBiomes<true>(cells, samples) && !std::memcmp(samples, biomes.get(), 64);
        }
        if (biomeSize == 256) {
            uint8_t plane[256];
            return ColumnBiomes(cells, plane) && !std::memcmp(plane, biomes.get(), 256);
        }
        if (biomes[0] != cells[0] || biomes[kCells - 1] != cells[kCells - 1])
            return false;
        uint8_t local[kCells];
        TransposeBiomes(cells, local);
        return !std::memcmp(local, biomes.get(), kCells);
    }

    bool ChunkSection::EqualsWithBiomes(const ChunkSection& other) const {
        if (biomeSize != other.biomeSize)
            return false;
        if (!biomes)
            return uniformBiome == other.uniformBiome && Equals(other);
        return (biomes == other.biomes || !std::memcmp(biomes.get(), other.biomes.get(), biomeSize)) &&
               Equals(other);
    }

    ChunkSection& OwnSection(SectionPtr& section) {
        if (!section) {
            section = std::make_shared<ChunkSection>();
        } else if (section.use_count() != 1) {
            auto own = std::make_shared<ChunkSection>();
            static_cast<SectionBlocks&>(*own) = section->Clone();
            own->ShareBiomes(*section);
            section = std::move(own);
        }
        return *section;
    }

    void PackSection(SectionPtr& section) {
        if (!section || (!section->blocks.Plain() && !section->liquid.Plain()))
            return;
        if (section.use_count() == 1) {
            section->blocks.Pack();
            section->liquid.Pack();
            return;
        }
        const auto packed = [](const Cells16& cells) {
            Cells16 out;
            if (const uint16_t* plain = cells.Plain())
                out.Load(plain);
            else
                out = cells.Clone();
            return out;
        };
        auto own = std::make_shared<ChunkSection>();
        own->blocks = packed(section->blocks);
        own->liquid = packed(section->liquid);
        own->uniform = section->uniform;
        own->ShareBiomes(*section);
        section = std::move(own);
    }
}
