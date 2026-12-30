#include "plugin/VolumeEdits.hpp"

#include "plugin/WorldApiPolicy.hpp"
#include "server/level/Dimensions.hpp"
#include "world/level/block/BlockTurn.hpp"
#include "world/level/block/Waterlog.hpp"
#include "world/level/structure/Blueprint.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace perlin::server {
    using abi::Status;
    using api::Fail;
    using api::Result;

    namespace {
        size_t CellsIn(const auto& kept) {
            if constexpr (requires { kept->cells; })
                return kept->cells.size();
            else
                return kept.before.size();
        }

        void Keep(auto& shelf, uint64_t handle, auto kept) {
            shelf.cells += CellsIn(kept);
            shelf.kept.emplace(handle, std::move(kept));
            while (shelf.kept.size() > 1 &&
                   (shelf.cells > VolumeEdits::kMostKept || shelf.kept.size() > VolumeEdits::kMostHandles)) {
                shelf.cells -= CellsIn(shelf.kept.begin()->second);
                shelf.kept.erase(shelf.kept.begin());
            }
        }
    }

    Result<VolumeEdits::Box> VolumeEdits::BoxOf(const abi::BlockVolume& v) const {
        Box box{static_cast<int>(v.dimension), std::min(v.x1, v.x2), std::min(v.y1, v.y2),
                std::min(v.z1, v.z2),          std::max(v.x1, v.x2), std::max(v.y1, v.y2),
                std::max(v.z1, v.z2)};
        return dimensions.Valid(box.dimension) ? Result<Box>(box) : Fail(Status::BadArguments);
    }

    Result<void> VolumeEdits::Admit(const Box& box) {
        if (!dimensions.Valid(box.dimension))
            return Fail(Status::BadArguments);
        const auto range = RangeOf(box.dimension);
        // Each side first, so that the product cannot overflow.
        if (!worldapi::Cell(box.x0, box.y0, box.z0, range.minY, range.MaxY()) ||
            !worldapi::Cell(box.x1, box.y1, box.z1, range.minY, range.MaxY()) ||
            int64_t{box.x1} - box.x0 >= kMostCells || int64_t{box.z1} - box.z0 >= kMostCells ||
            box.Cells() > kMostCells)
            return Fail(Status::BadArguments);
        const ChunkManager* world = dimensions.Loaded(box.dimension);
        if (!world || box.Cells() > left)
            return Fail(Status::Unavailable);
        for (int x = box.x0 >> 4; x <= box.x1 >> 4; ++x)
            for (int z = box.z0 >> 4; z <= box.z1 >> 4; ++z)
                if (!world->Column(x, z))
                    return Fail(Status::Unavailable);
        left -= box.Cells();
        return {};
    }

    VolumeEdits::Cell VolumeEdits::Read(const BlockPos& at) const {
        return {blocks.Read(at).value_or(BlockRegistry::kAir), blocks.ReadLiquid(at)};
    }

    void VolumeEdits::Write(const BlockPos& at, const Cell& cell) {
        // The water first: a block that is taken away would leave it behind.
        if (blocks.ReadLiquid(at) != cell.liquid)
            blocks.WriteLiquid(at, cell.liquid);
        blocks.Write(at, cell.block);
    }

    VolumeEdits::Edit VolumeEdits::Make(const std::string& plugin, int dimension,
                                        const std::vector<Placed>& wanted) {
        Change change{dimension, {}};
        std::vector<const Placed*> edits;
        for (const Placed& p : wanted) {
            const Cell there = Read({dimension, p.x, p.y, p.z});
            if (there == p.cell)
                continue;
            change.before.push_back({p.x, p.y, p.z, there});
            edits.push_back(&p);
        }
        if (edits.empty())
            return {};
        for (const Placed* p : edits)
            Write({dimension, p->x, p->y, p->z}, p->cell);
        // Only now: plugins that hear of the changes may edit themselves.
        const uint64_t handle = nextHandle++;
        Keep(owners[plugin].changes, handle, std::move(change));
        return {static_cast<uint32_t>(edits.size()), handle};
    }

    Result<VolumeEdits::Edit> VolumeEdits::Fill(const std::string& plugin, const abi::BlockVolume& volume,
                                                uint16_t block, const std::string& only) {
        const auto box = BoxOf(volume);
        if (!box)
            return Fail(box.error());
        if (const auto fits = Admit(*box); !fits)
            return Fail(fits.error());
        const Cell cell{block, waterlog::NeedsWater(block) ? waterlog::Water() : BlockRegistry::kAir};
        const auto& registry = BlockRegistry::Instance();
        std::unordered_map<uint16_t, bool> taken;
        const auto takes = [&](uint16_t there) {
            if (only.empty())
                return true;
            const auto [it, fresh] = taken.try_emplace(there, false);
            if (fresh)
                it->second = registry.Name(there) == only;
            return it->second;
        };
        std::vector<Placed> wanted;
        for (int y = box->y0; y <= box->y1; ++y)
            for (int z = box->z0; z <= box->z1; ++z)
                for (int x = box->x0; x <= box->x1; ++x)
                    if (takes(blocks.Read({box->dimension, x, y, z}).value_or(BlockRegistry::kAir)))
                        wanted.push_back({x, y, z, cell});
        return Make(plugin, box->dimension, wanted);
    }

    Result<VolumeEdits::Copied> VolumeEdits::Copy(const std::string& plugin, const abi::BlockVolume& volume) {
        const auto box = BoxOf(volume);
        if (!box)
            return Fail(box.error());
        if (const auto fits = Admit(*box); !fits)
            return Fail(fits.error());
        auto blueprint = std::make_shared<Blueprint>();
        blueprint->width = box->x1 - box->x0 + 1;
        blueprint->height = box->y1 - box->y0 + 1;
        blueprint->depth = box->z1 - box->z0 + 1;
        blueprint->cells.reserve(static_cast<size_t>(box->Cells()));
        for (int y = box->y0; y <= box->y1; ++y)
            for (int z = box->z0; z <= box->z1; ++z)
                for (int x = box->x0; x <= box->x1; ++x)
                    blueprint->cells.push_back(Read({box->dimension, x, y, z}));
        const uint64_t handle = nextHandle++;
        const auto count = static_cast<uint32_t>(blueprint->cells.size());
        Keep(owners[plugin].blueprints, handle, std::shared_ptr<const Blueprint>(std::move(blueprint)));
        return Copied{handle, count};
    }

    Result<VolumeEdits::Edit> VolumeEdits::Paste(const std::string& plugin, uint64_t id, const BlockPos& at,
                                                 int quarters, bool skipAir) {
        const auto owner = owners.find(plugin);
        if (owner == owners.end() || !owner->second.blueprints.kept.contains(id))
            return Fail(Status::NotFound);
        const auto blueprint = owner->second.blueprints.kept.at(id);
        const int turns = ((quarters % 4) + 4) % 4;
        const int width = turns % 2 ? blueprint->depth : blueprint->width;
        const int depth = turns % 2 ? blueprint->width : blueprint->depth;
        const auto range = RangeOf(at.dimension);
        if (!dimensions.Valid(at.dimension) || !worldapi::Cell(at.x, at.y, at.z, range.minY, range.MaxY()))
            return Fail(Status::BadArguments);
        if (const auto fits = Admit({at.dimension, at.x, at.y, at.z, at.x + width - 1,
                                     at.y + blueprint->height - 1, at.z + depth - 1});
            !fits)
            return Fail(fits.error());
        // What a turn around the origin moved to the negative side comes back.
        const int moveX = turns == 1 || turns == 2 ? width - 1 : 0;
        const int moveZ = turns == 2 || turns == 3 ? depth - 1 : 0;
        std::unordered_map<uint16_t, uint16_t> turned;
        std::vector<Placed> wanted;
        wanted.reserve(blueprint->cells.size());
        size_t next = 0;
        for (int y = 0; y < blueprint->height; ++y)
            for (int z = 0; z < blueprint->depth; ++z)
                for (int x = 0; x < blueprint->width; ++x) {
                    Cell cell = blueprint->cells[next++];
                    if (skipAir && cell.block == BlockRegistry::kAir)
                        continue;
                    const auto [it, fresh] = turned.try_emplace(cell.block, cell.block);
                    if (fresh)
                        it->second = TurnBlock(cell.block, turns);
                    cell.block = it->second;
                    const auto [tx, tz] = structure::Turned(turns, x, z);
                    wanted.push_back({at.x + tx + moveX, at.y + y, at.z + tz + moveZ, cell});
                }
        return Make(plugin, at.dimension, wanted);
    }

    Result<uint32_t> VolumeEdits::Undo(const std::string& plugin, uint64_t id) {
        const auto owner = owners.find(plugin);
        if (owner == owners.end())
            return Fail(Status::NotFound);
        auto& changes = owner->second.changes;
        const auto found = changes.kept.find(id);
        if (found == changes.kept.end())
            return Fail(Status::NotFound);
        const Change& change = found->second;
        const ChunkManager* world = dimensions.Loaded(change.dimension);
        const auto count = static_cast<int64_t>(change.before.size());
        if (!world || count > left)
            return Fail(Status::Unavailable);
        for (const Placed& p : change.before)
            if (!world->Column(p.x >> 4, p.z >> 4))
                return Fail(Status::Unavailable);
        left -= count;
        const Change taken = std::move(found->second);
        changes.cells -= taken.before.size();
        changes.kept.erase(found);
        for (const Placed& p : taken.before)
            Write({taken.dimension, p.x, p.y, p.z}, p.cell);
        // Fences and rails follow their neighbours while these change. They were as recorded.
        for (const Placed& p : taken.before) {
            const BlockPos at{taken.dimension, p.x, p.y, p.z};
            if (blocks.Read(at) != p.cell.block)
                blocks.Write(at, p.cell.block, BlockWrite::Clients);
        }
        return static_cast<uint32_t>(count);
    }
}
