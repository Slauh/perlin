#pragma once
#include "client/systems/blocks/BlockLibrary.hpp"
#include "client/systems/renderer/chunk/ChunkMesher.hpp"
#include "world/level/Level.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <memory>
#include <shared_mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace perlin::mods::cull {
    // Tells which blocks hide what is behind them, fast enough for thousands of lines a frame. A
    // section keeps one bit per block until the level replaces it.
    class Blocks {
    public:
        // Call before each batch of questions. `skipped` names sections that are not drawn.
        void Begin(const Level& from, std::shared_ptr<BlockLibrary> look,
                   std::function<bool(const glm::ivec3&)> skipped) {
            const uint64_t looks = look->CacheIdentity(), remap = MesherBlockRemapEpoch();
            if (level != &from || library != look || looksSeen != looks || remapSeen != remap) {
                Clear();
                level = &from;
                library = std::move(look);
                looksSeen = looks;
                remapSeen = remap;
            }
            skip = std::move(skipped);
            last = nullptr;
            ++batch;
            // Sections that nothing asked for in a while would only cost memory.
            if (batch % 256 == 0)
                std::erase_if(sections, [&](const auto& entry) {
                    return batch - entry.second.batch > 256;
                });
        }

        void Clear() {
            sections.clear();
            hides.clear();
            library.reset();
            level = nullptr;
            last = nullptr;
        }

        bool Empty() const {
            return !level;
        }

        bool operator()(int x, int y, int z) {
            const glm::ivec3 cell(x >> 4, y >> 4, z >> 4);
            if (!last || cell != lastCell) {
                lastCell = cell;
                last = &Find(cell);
            }
            if (last->same)
                return last->all;
            const int bit = (x & 15) | (z & 15) << 4 | (y & 15) << 8;
            return (last->bits[static_cast<size_t>(bit >> 6)] >> (bit & 63)) & 1;
        }

    private:
        struct Section {
            // Held, so the level writes to a copy and the bits stay right for this one.
            std::shared_ptr<const ChunkSection> source;
            uint64_t batch = 0;
            bool same = true, all = false;
            std::array<uint64_t, 64> bits{};
        };
        struct CellHash {
            size_t operator()(const glm::ivec3& cell) const {
                return static_cast<size_t>(static_cast<uint32_t>(cell.x)) * 73856093u ^
                       static_cast<size_t>(static_cast<uint32_t>(cell.y)) * 19349663u ^
                       static_cast<size_t>(static_cast<uint32_t>(cell.z)) * 83492791u;
            }
        };

        const Section& Find(const glm::ivec3& cell) {
            Section& section = sections[cell];
            if (section.batch == batch)
                return section;
            section.batch = batch;
            std::shared_ptr<const ChunkSection> source;
            if (!skip || !skip(cell)) {
                std::shared_lock lock(level->mutex);
                const auto chunk = level->chunks.find({cell.x, cell.z});
                if (chunk != level->chunks.end() && !chunk->second.lodOnly)
                    source = chunk->second.SharedSection(cell.y * 16);
            }
            if (source == section.source)
                return section;
            section.source = std::move(source);
            section.same = true;
            section.all = false;
            if (!section.source)
                return section;
            const ChunkSection& blocks = *section.source;
            if (blocks.Uniform()) {
                section.all = Hides(blocks.uniform);
                return section;
            }
            section.bits.fill(0);
            uint64_t any = 0;
            for (int z = 0; z < 16; ++z)
                for (int x = 0; x < 16; ++x)
                    for (int y = 0; y < 16; ++y)
                        if (Hides(blocks.Block(CellIndex(x, y + cell.y * 16, z)))) {
                            const int bit = x | z << 4 | y << 8;
                            any |= section.bits[static_cast<size_t>(bit >> 6)] |= uint64_t{1} << (bit & 63);
                        }
            section.same = !any;
            return section;
        }

        bool Hides(uint16_t id) {
            if (id >= hides.size())
                hides.resize(size_t{id} + 256, -1);
            int8_t& known = hides[id];
            if (known < 0)
                known = BlockHidesView(*library, id) ? 1 : 0;
            return known == 1;
        }

        const Level* level = nullptr;
        std::shared_ptr<BlockLibrary> library;
        uint64_t looksSeen = 0, remapSeen = 0, batch = 0;
        std::function<bool(const glm::ivec3&)> skip;
        std::vector<int8_t> hides;
        std::unordered_map<glm::ivec3, Section, CellHash> sections;
        const Section* last = nullptr;
        glm::ivec3 lastCell{0};
    };
}
