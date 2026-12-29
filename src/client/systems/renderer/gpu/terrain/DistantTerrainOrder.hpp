#pragma once

#include <algorithm>
#include <conduit/upload_order.hpp>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace perlin::gpu {
    // All layers of a chunk are stored in one contiguous allocation in its
    // arena page. Sorting the distant columns once by allocation order avoids
    // sorting hundreds of individual section/face ranges for every layer.
    class DistantTerrainOrder {
    public:
        void Invalidate() {
            valid = false;
        }

        template <class Visible> void Build(std::span<const Visible> visible) {
            if (valid)
                return;
            usable = SortByAllocation(visible);
            valid = true;
        }

        template <class Visible, class Candidate>
        void BuildIndexed(std::span<const Visible> visible, std::span<const Candidate> candidates,
                          uint64_t meshEpoch) {
            if (valid)
                return;
            usable = ProjectRanks(visible, candidates, meshEpoch) || SortByAllocation(visible);
            valid = true;
        }

        template <class Visible>
        bool CanStream(std::span<const Visible> visible, int page, uint64_t nearEnd) const {
            if (!valid || !usable)
                return false;
            if (page < 0)
                return true;
            // Preserve the old near-tail merge: the first distant range in
            // camera order can extend the final near run before the far sort.
            // If any allocation could touch that tail, use the old algorithm.
            const auto it = std::upper_bound(indices.begin(), indices.end(), std::pair{page, nearEnd},
                                             [&](const auto& k, size_t i) {
                                                 const auto& g = *visible[i].chunk;
                                                 return k < std::pair{g.page, uint64_t{g.iOff.front()}};
                                             });
            if (it == indices.begin())
                return true;
            const auto& g = *visible[*(it - 1)].chunk;
            return g.page != page || nearEnd >= uint64_t{g.iOff.back()} + g.layerCount.back();
        }

        std::span<const size_t> Indices() const {
            return indices;
        }

    private:
        // A camera move changes membership and distance order, but cannot move an
        // allocation. Index the resident columns only after seeing the same mesh
        // epoch twice, so streaming frames still sort just their visible subset.
        template <class Visible, class Candidate>
        bool ProjectRanks(std::span<const Visible> visible, std::span<const Candidate> candidates,
                          uint64_t meshEpoch) {
            if (meshEpoch != observedEpoch) {
                observedEpoch = meshEpoch;
                rankByCandidate.clear();
                return false;
            }
            // Bound the extra storage and the linear scan for narrow views.
            constexpr size_t maxSlotsPerVisible = 8;
            if (candidates.size() > maxSlotsPerVisible * visible.size())
                return false;
            if (rankByCandidate.empty()) {
                if (!SortByAllocation(candidates))
                    return false;
                rankByCandidate.resize(candidates.size());
                for (size_t rank = 0; rank < indices.size(); ++rank)
                    rankByCandidate[indices[rank]] = rank;
            }
            indices.assign(rankByCandidate.size(), SIZE_MAX);
            for (size_t i = 0; i < visible.size(); ++i) {
                const size_t candidate = visible[i].chunk->cullIndex;
                if (candidate >= rankByCandidate.size())
                    return false;
                indices[rankByCandidate[candidate]] = i;
            }
            std::erase(indices, SIZE_MAX);
            return indices.size() == visible.size();
        }

        template <class Column> bool SortByAllocation(std::span<const Column> visible) {
            // Resolve the two scattered chunk reads once per column. Sorting
            // dense keys avoids following two pointers per comparison.
            indices.resize(visible.size());
            keys.resize(visible.size());
            for (size_t i = 0; i < visible.size(); ++i) {
                const auto& g = *visible[i].chunk;
                keys[i] = {static_cast<uint32_t>(g.page) ^ 0x80000000u, g.iOff.front()};
                indices[i] = i;
            }
            conduit::order_uploads<true>(
                indices,
                [&](size_t i) {
                    return keys[i].page;
                },
                [&](size_t i) {
                    return keys[i].start;
                });
            // The real allocator guarantees disjoint ranges, but keep the old
            // per-layer sort for inconsistent or nonstandard mesh descriptions.
            int page = -1;
            uint64_t end = 0;
            for (const size_t i : indices) {
                const auto& g = *visible[i].chunk;
                if (g.page == page && g.iOff.front() < end)
                    return false;
                page = g.page;
                end = uint64_t{g.iOff.back()} + g.layerCount.back();
            }
            return true;
        }

        struct Key {
            uint32_t page, start;
        };
        std::vector<Key> keys;
        std::vector<size_t> indices;
        uint64_t observedEpoch = ~uint64_t{0};
        std::vector<size_t> rankByCandidate;
        bool valid = false, usable = false;
    };
}
