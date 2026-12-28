#include "server/blocks/ScheduledTicks.hpp"

namespace perlin::server {
    void ScheduledTicks::Add(BlockTick kind, const BlockPos& at, uint64_t due) {
        Lane& lane = lanes[static_cast<size_t>(kind)];
        if (lane.count >= lane.limit || (lane.unique && !lane.waiting.insert(at).second))
            return;
        lane.byTick[due].push_back(at);
        ++lane.count;
    }

    std::vector<BlockPos> ScheduledTicks::Take(BlockTick kind, uint64_t now, size_t budget) {
        Lane& lane = lanes[static_cast<size_t>(kind)];
        std::vector<BlockPos> due;
        while (!lane.byTick.empty() && due.size() < budget) {
            auto first = lane.byTick.begin();
            if (first->first > now)
                break;
            auto& batch = first->second;
            while (!batch.empty() && due.size() < budget) {
                due.push_back(batch.front());
                if (lane.unique)
                    lane.waiting.erase(batch.front());
                batch.pop_front();
                --lane.count;
            }
            if (batch.empty())
                lane.byTick.erase(first);
        }
        return due;
    }
}
