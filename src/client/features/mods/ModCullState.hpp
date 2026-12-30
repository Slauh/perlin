#pragma once
#include "client/features/mods/CullBlocks.hpp"
#include "client/features/mods/CullLists.hpp"
#include "client/features/mods/CullSight.hpp"
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/entity/PluginCull.hpp"

#include <mutex>
#include <set>
#include <unordered_set>

namespace perlin {
    struct ModHost::ModCullState {
        using TimePoint = mods::cull::TimePoint;
        struct CellHash {
            size_t operator()(const glm::ivec3& cell) const {
                return static_cast<size_t>(static_cast<uint32_t>(cell.x)) * 73856093u ^
                       static_cast<size_t>(static_cast<uint32_t>(cell.y)) * 19349663u ^
                       static_cast<size_t>(static_cast<uint32_t>(cell.z)) * 83492791u;
            }
        };
        using Cells = std::unordered_set<glm::ivec3, CellHash>;
        // Built again when a list changes, never changed after that.
        struct Hidden {
            std::unordered_map<uint64_t, bool> actors;
            Cells blocks, sections;
        };

        static constexpr int32_t kMaxLeaseTicks = 72000;
        static TimePoint Until(int32_t ticks) {
            if (ticks == 0)
                return TimePoint::max();
            return mods::OverrideNow() + mods::kHostTick * std::min(ticks, kMaxLeaseTicks);
        }

        std::mutex mutex;
        mods::cull::Leases<mods::cull::ActorList> actors;
        mods::cull::Leases<std::vector<glm::ivec3>> blocks, sections;
        std::shared_ptr<const Hidden> hidden = std::make_shared<Hidden>();
        bool sectionsChanged = false;
        const RenderContext* sectionsOwner = nullptr;
        // Lists name things of one world and mean nothing in the next.
        const GameSession* world = nullptr;
        int dimension = 0;

        mods::cull::View view;
        entity::PluginCull frame;
        mods::cull::Blocks sight;
        TimePoint sightUsed{}, nextSweep{};
        std::optional<abi::CullStats> stats;

        void Merge();
        void Register(ModHost& host);
        abi::Status TestBoxes(ModHost& host, const abi::CullBoxesTestRequest& in,
                              abi::CullBoxesTestResponse& out);
        void PublishSections(RenderContext* renderer);
        void Pump(ModHost& host, GameSession* live);
        void Drop(const std::string& plugin);
    };
}
