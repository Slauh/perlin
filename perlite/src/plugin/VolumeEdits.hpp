#pragma once
#include "plugin/ApiTypes.hpp"
#include "server/blocks/LevelBlocks.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace perlin::server {
    class Dimensions;

    // Fills, copies and pastes whole boxes of blocks for plugins, and takes such edits back. An edit is
    // made at once or refused as a whole. What all plugins together may touch in a tick is limited.
    class VolumeEdits {
    public:
        static constexpr int64_t kMostCells = 32768;         // in one call
        static constexpr int64_t kCellsPerTick = kMostCells; // about a quarter of a tick
        static constexpr size_t kMostKept = 1u << 20;        // cells to undo, and to paste, of one plugin
        static constexpr size_t kMostHandles = 256;          // of either kind, of one plugin

        struct Edit {
            uint32_t changed = 0;
            uint64_t undo = 0;
        };
        struct Copied {
            uint64_t blueprint = 0;
            uint32_t blocks = 0;
        };

        VolumeEdits(Dimensions& dimensions, LevelBlocks& blocks) : dimensions(dimensions), blocks(blocks) {}

        // A new tick: plugins may edit again.
        void Refill() {
            left = kCellsPerTick;
        }
        // `only` leaves blocks with another name alone; empty takes every block.
        api::Result<Edit> Fill(const std::string& plugin, const abi::BlockVolume& volume, uint16_t block,
                               const std::string& only);
        api::Result<Copied> Copy(const std::string& plugin, const abi::BlockVolume& volume);
        // The lowest corner of the turned blueprint comes to `at`.
        api::Result<Edit> Paste(const std::string& plugin, uint64_t blueprint, const BlockPos& at,
                                int quarters, bool skipAir);
        api::Result<uint32_t> Undo(const std::string& plugin, uint64_t undo);
        void Drop(const std::string& plugin) {
            owners.erase(plugin);
        }
        void Clear() {
            owners.clear();
        }

    private:
        struct Cell {
            uint16_t block = 0, liquid = 0;
            bool operator==(const Cell&) const = default;
        };
        struct Placed {
            int x = 0, y = 0, z = 0;
            Cell cell;
        };
        struct Box {
            int dimension = 0, x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
            int64_t Cells() const {
                return (int64_t{x1} - x0 + 1) * (int64_t{y1} - y0 + 1) * (int64_t{z1} - z0 + 1);
            }
        };
        struct Blueprint {
            int width = 0, height = 0, depth = 0;
            std::vector<Cell> cells; // x changes fastest, then z, then y
        };
        struct Change {
            int dimension = 0;
            std::vector<Placed> before;
        };
        // The oldest is forgotten when a plugin keeps too much.
        template <class Kept> struct Shelf {
            std::map<uint64_t, Kept> kept;
            size_t cells = 0;
        };
        struct Owner {
            Shelf<std::shared_ptr<const Blueprint>> blueprints;
            Shelf<Change> changes;
        };

        // Whether the box is inside the world, small enough, loaded, and still fits into this tick.
        api::Result<void> Admit(const Box& box);
        api::Result<Box> BoxOf(const abi::BlockVolume& volume) const;
        Cell Read(const BlockPos& at) const;
        void Write(const BlockPos& at, const Cell& cell);
        Edit Make(const std::string& plugin, int dimension, const std::vector<Placed>& wanted);

        Dimensions& dimensions;
        LevelBlocks& blocks;
        std::map<std::string, Owner> owners;
        uint64_t nextHandle = 1;
        int64_t left = kCellsPerTick;
    };
}
