#include "world/level/Level.hpp"

#include <algorithm>
#include <cstring>

namespace perlin {
    Chunk Chunk::Clone() const {
        Chunk c;
        c.javaLight = javaLight;
        c.javaStates = javaStates;
        c.version = version;
        c.borderVersion = borderVersion;
        c.borderLightVersion = borderLightVersion;
        c.incarnation = incarnation;
        c.streaming = streaming;
        c.readyAt = readyAt;
        c.firstSeen = firstSeen;
        c.queued = false;
        c.lodOnly = lodOnly;
        c.sections = sections;
        return c;
    }

    bool Chunk::SectionEquals(int section, const uint16_t* cells, const uint16_t* liquidCells) const {
        const auto& s = sections[static_cast<size_t>(section)];
        if (!s)
            return false;
        if (s->Uniform() && s->liquid.Empty())
            return cells[0] == s->uniform &&
                   std::memcmp(cells, cells + 1, (kCells - 1) * sizeof(*cells)) == 0 &&
                   (!liquidCells || !AnyNonZeroId(liquidCells, kCells));
        const bool anyLiquid = liquidCells && AnyNonZeroId(liquidCells, 4096);
        if (anyLiquid != !s->liquid.Empty())
            return false;
        // Reject changed endpoints before converting a complete section.
        if (s->Block(0) != cells[0] || s->Block(kCells - 1) != cells[kCells - 1])
            return false;
        const auto matches = [](const Cells16& stored, const uint16_t* input) {
            if (const auto* plain = stored.Plain()) {
                uint16_t ordered[kCells];
                SwapOrder(input, ordered);
                return std::memcmp(plain, ordered, sizeof(ordered)) == 0;
            }
            const auto* palette = stored.Palette().data();
            const auto* indices = stored.Indices();
            if (indices[0] == indices[255] && input[0] == input[16] &&
                !std::memcmp(input, input + 16, (kCells - 16) * sizeof(*input))) {
                for (int y = 0; y < 16; ++y) {
                    const auto* row = indices + y * 256;
                    if (palette[*row] != input[y] || std::memcmp(row, row + 1, 255))
                        return false;
                }
                return true;
            }
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z) {
                    const auto* column = indices + CellIndex(x, 0, z);
                    const auto* wire = input + WireIndex(x, 0, z);
                    for (int y = 0; y < 16; ++y)
                        if (palette[column[y * 256]] != wire[y])
                            return false;
                }
            return true;
        };
        if (s->Uniform()) {
            if (std::memcmp(cells, cells + 1, (kCells - 1) * sizeof(*cells)))
                return false;
        } else if (!matches(s->blocks, cells)) {
            return false;
        }
        if (anyLiquid && !matches(s->liquid, liquidCells))
            return false;
        return true;
    }

    bool Chunk::BiomeSectionEquals(int section, const uint8_t* cells) const {
        const auto& s = sections[static_cast<size_t>(section)];
        return s && s->MatchesWireBiomes(cells);
    }

    size_t Chunk::ApproxBytes() const {
        size_t n = sizeof(Chunk);
        if (javaStates) {
            n += sizeof(JavaChunkStates);
            for (const auto& section : javaStates->wireSections)
                if (section)
                    n += sizeof(JavaChunkStates::Section);
            for (const auto& section : javaStates->sections)
                if (section)
                    n += sizeof(JavaChunkStates::Section);
        }
        for (const auto& s : sections)
            if (s)
                n += s->Bytes();
        return n;
    }

    uint16_t Chunk::Get(int x, int y, int z) const {
        if (!InBounds(x, y, z))
            return 0;
        const auto& s = sections[(y - MIN_Y) >> 4];
        return s ? s->Block(CellIndex(x, y, z)) : 0;
    }

    int Chunk::FindBlockBelowPure(int x, int z, int fromY, const std::function<bool(uint16_t)>& accept,
                                  bool includeLiquid) const {
        // Level supplies local x/z. Retain Get() semantics for other callers.
        int y = std::min(fromY, MIN_Y + HEIGHT - 1);
        if (x < 0 || x >= SIZE || z < 0 || z >= SIZE)
            return y >= MIN_Y && accept(0) ? y : MIN_Y - 1;
        while (y >= MIN_Y) {
            const int section = (y - MIN_Y) >> 4;
            const int bottom = MIN_Y + section * 16;
            const auto& s = sections[section];
            // Rain also stops at the secondary liquid layer, even in uniform air.
            if (includeLiquid && s && !s->liquid.Empty()) {
                int cell = CellIndex(x, y, z);
                for (; y >= bottom; --y, cell -= 256)
                    if (s->liquid.Get(cell) || accept(s->Block(cell)))
                        return y;
                continue;
            }
            if (!s || s->blocks.Empty()) {
                if (accept(s ? s->uniform : 0))
                    return y;
                y = bottom - 1;
                continue;
            }
            // Read only this column, stepping directly between its cells.
            int cell = CellIndex(x, y, z);
            for (; y >= bottom; --y, cell -= 256)
                if (accept(s->blocks.Get(cell)))
                    return y;
        }
        return MIN_Y - 1;
    }

    void Chunk::Set(int x, int y, int z, uint16_t id) {
        if (!InBounds(x, y, z))
            return;
        const int index = (y - MIN_Y) >> 4;
        if (!sections[index] && id == 0)
            return;
        OwnSection(sections[index]).SetBlock(CellIndex(x, y, z), id);
    }

    uint16_t Chunk::GetLiquid(int x, int y, int z) const {
        if (!InBounds(x, y, z))
            return 0;
        const auto& s = sections[(y - MIN_Y) >> 4];
        return s ? s->Liquid(CellIndex(x, y, z)) : 0;
    }

    void Chunk::SetLiquid(int x, int y, int z, uint16_t id) {
        if (!InBounds(x, y, z))
            return;
        const int index = (y - MIN_Y) >> 4;
        if (!sections[index] && id == 0)
            return;
        OwnSection(sections[index]).SetLiquid(CellIndex(x, y, z), id);
    }

    uint8_t Chunk::GetBiome(int x, int y, int z) const {
        if (!InBounds(x, y, z))
            return kDefaultBiome;
        const auto& s = sections[(y - MIN_Y) >> 4];
        return s ? s->Biome(CellIndex(x, y, z)) : kDefaultBiome;
    }

    bool Chunk::YRange(int& lo, int& hi) const {
        // Interior layers cannot affect either bound. Search from each end,
        // stopping the reverse scan at the first occupied layer already found.
        const auto boundary = [&](int start, int step, int fallback) {
            for (int i = start; i >= 0 && i < SECTION_COUNT; i += step) {
                const auto& s = sections[i];
                if (!s)
                    continue;
                const int base = MIN_Y + i * 16;
                const int first = step > 0 ? 0 : 15;
                if (s->blocks.Empty()) {
                    if (s->uniform != 0)
                        return base + first;
                    continue;
                }
                for (int layer = first; layer >= 0 && layer < 16; layer += step) {
                    const int y = base + layer;
                    if (y == fallback || !s->blocks.AllZero(layer * 256, 256))
                        return y;
                }
            }
            return fallback;
        };
        const int bottom = boundary(0, 1, MIN_Y - 1);
        if (bottom < MIN_Y)
            return false;
        lo = bottom;
        hi = boundary(SECTION_COUNT - 1, -1, bottom);
        return true;
    }

    void Chunk::CopyRows(int y, int z0, int zn, int x0, int n, uint16_t* blocks, size_t zStride) const {
        const auto* s = y >= MIN_Y && y < MIN_Y + HEIGHT ? sections[(y - MIN_Y) >> 4].get() : nullptr;
        if (!s || s->blocks.Empty()) {
            const uint16_t fill = s ? s->uniform : uint16_t(0);
            for (int i = 0; i < zn; i++)
                std::fill_n(blocks + static_cast<size_t>(i) * zStride, n, fill);
            return;
        }
        if (x0 == 0 && n == 16 && zStride == 16 && zn > 0) {
            s->blocks.CopyOut(CellIndex(0, y, z0), zn * 16, blocks);
            return;
        }
        for (int i = 0; i < zn; i++)
            s->blocks.CopyOut(CellIndex(x0, y, z0 + i), n, blocks + static_cast<size_t>(i) * zStride);
    }

    void Chunk::SetSection(int section, const uint16_t* cells, const uint16_t* liquidCells) {
        SetSection(section, SectionBlocks::FromWire(cells, liquidCells));
    }

    void Chunk::SetSection(int section, SectionBlocks&& prepared) {
        auto& slot = sections[section];
        if (!slot && prepared.uniform == 0 && prepared.blocks.Empty() && prepared.liquid.Empty()) {
            // Received air must remain distinguishable from a missing section.
            // Alias static storage without a control block so snapshots never
            // contend on one reference count. OwnSection detaches on use_count() != 1.
            static ChunkSection air;
            slot = SectionPtr(SectionPtr{}, &air);
            return;
        }
        if (slot.use_count() != 1) {
            auto own = std::make_shared<ChunkSection>();
            if (slot) {
                own->ShareBiomes(*slot);
            }
            slot = std::move(own);
        }
        static_cast<SectionBlocks&>(*slot) = std::move(prepared);
    }

    bool Chunk::SectionEquals(int section, const SectionBlocks& blocks) const {
        const auto& stored = sections[static_cast<size_t>(section)];
        return stored && stored->Equals(blocks);
    }

    void Chunk::ShareSections(SharedSections& latest) {
        for (size_t i = 0; i < sections.size(); i++) {
            SectionPtr& section = sections[i];
            // Empty air is not counted, all chunks share one already.
            if (section.use_count() == 0)
                continue;
            const SectionPtr other = latest[i].lock();
            if (other && other != section && other->EqualsWithBiomes(*section))
                section = other;
            else
                latest[i] = section;
        }
    }

    void Chunk::SetBiomeSection(int section, const uint8_t* cells) {
        const ChunkSection* below = section > 0 ? sections[section - 1].get() : nullptr;
        OwnSection(sections[section]).SetWireBiomes(cells, below);
    }
}
