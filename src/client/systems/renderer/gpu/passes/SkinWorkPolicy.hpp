#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <span>
#include <utility>
#include <tuple>
#include <vector>

#include "client/systems/gfx/QuadIndices.hpp"
#include "client/systems/gfx/SkinVertex.hpp"
#include "client/systems/renderer/RangeAllocator.hpp"
#include "client/systems/renderer/gpu/passes/KeyGroups.hpp"

namespace perlin::gpu {
    // A small CPU budget avoids trading an unbounded number of GPU dispatches
    // for a CPU bottleneck. These are conservative starting values, not timings.
    struct SkinCpuBudget {
        static constexpr uint32_t maxMeshVertices = 192;
        static constexpr uint32_t frameVertices = 4096;
        uint32_t used = 0;
        // Preserve the existing limits until measured. Adapt only at frame
        // boundaries, using an EWMA of the actual CPU pose-generation cost.
        static constexpr uint32_t targetNs = 250000;
        uint32_t limit = frameVertices;
        uint32_t nsPerVertex = 0;
        uint64_t sampledNs = 0, sampledVertices = 0;
        void Observe(uint32_t vertices, uint64_t ns) noexcept {
            if (!vertices || !ns)
                return;
            sampledVertices += vertices;
            sampledNs += std::min<uint64_t>(ns, 10000000);
        }
        void Reset() noexcept {
            if (sampledVertices >= 64) {
                const auto sample =
                    static_cast<uint32_t>(std::clamp<uint64_t>(sampledNs / sampledVertices, 1, 100000));
                nsPerVertex = nsPerVertex ? (nsPerVertex * 7 + sample + 4) / 8 : sample;
                // Leave a small exploration budget so recovery from a slow
                // sample does not permanently disable the measured path.
                limit = std::clamp(targetNs / nsPerVertex, 192u, frameVertices);
            }
            sampledNs = sampledVertices = 0;
            used = 0;
        }
        bool Take(uint32_t vertices, bool forceGpu) noexcept {
            if (forceGpu || !vertices || vertices > maxMeshVertices || vertices > limit - used)
                return false;
            used += vertices;
            return true;
        }
    };

    // Validate once at upload. Position and UV vary by corner, but sharing
    // lighting requires byte-identical normal components and bone indices.
    inline bool RigidSkinQuads(std::span<const SkinVertex> vertices) noexcept {
        if (vertices.empty() || vertices.size() % kVerticesPerQuad)
            return false;
        const auto attributes = [](const SkinVertex& v) {
            return std::as_bytes(std::span(&v, 1)).subspan(offsetof(SkinVertex, nx));
        };
        for (size_t i = 0; i < vertices.size(); i += kVerticesPerQuad)
            for (size_t k = 1; k < kVerticesPerQuad; ++k)
                if (!std::ranges::equal(attributes(vertices[i]), attributes(vertices[i + k])))
                    return false;
        return true;
    }

    constexpr uint32_t SkinWorkgroups(uint32_t count, bool rigidQuads) noexcept {
        const uint32_t lanes = rigidQuads ? count / kVerticesPerQuad : count;
        return lanes / 64 + (lanes % 64 != 0);
    }

    // A single bounded input buffer can hold 204 typical 288-vertex player meshes.
    // Each range must also be bindable on its own by the ordinary uniform shader.
    class SkinVertexRanges {
    public:
        static constexpr uint32_t capacity = 65536;
        static constexpr uint32_t blockVertices = 64;
        static constexpr uint64_t blockBytes = blockVertices * sizeof(SkinVertex);
        static constexpr bool Supports(uint64_t storageAlignment, uint64_t copyAlignment) noexcept {
            return (!storageAlignment || blockBytes % storageAlignment == 0) &&
                   (!copyAlignment || blockBytes % copyAlignment == 0);
        }
        bool Allocate(uint32_t count, uint32_t& firstVertex) {
            if (!count || count > capacity || count % kVerticesPerQuad)
                return false;
            if (!blocks.Capacity())
                blocks.Reset(capacity / blockVertices);
            uint32_t first;
            if (!blocks.Alloc(BlockCount(count), first))
                return false;
            firstVertex = first * blockVertices;
            return true;
        }
        // A destroyed token can still have pending uploads and dispatches. Only
        // recycle after their submission, never on a skipped frame or slot reuse.
        void Retire(uint32_t firstVertex, uint32_t count) {
            retired.emplace_back(firstVertex / blockVertices, BlockCount(count));
        }
        void AfterSubmit() {
            for (const auto& [first, count] : retired)
                blocks.Free(first, count);
            retired.clear();
        }
        bool Unused() const {
            return blocks.Unused();
        }

    private:
        static constexpr uint32_t BlockCount(uint32_t count) noexcept {
            return (count + blockVertices - 1) / blockVertices;
        }
        RangeAllocator blocks;
        std::vector<std::pair<uint32_t, uint32_t>> retired;
    };

    // In the pooled shader only, the low bit remains the flat-shading flag.
    // Aligned vertex offsets leave this bit free. Keep cached draw params unchanged.
    constexpr uint32_t PooledSkinFlags(uint32_t firstVertex, uint32_t flat) noexcept {
        return firstVertex | flat;
    }

    struct SkinBatchInput {
        uint32_t skin, bones, count; // Buffer handles and X workgroups per mesh.
        uint64_t offset, bytes;
    };
    // Reordering compute jobs is legal: the output slices are disjoint and
    // all of them are consumed only after the final vertex-buffer barrier.
    inline void OrderSkinBatches(std::span<const SkinBatchInput> jobs, std::vector<uint32_t>& order) {
        // Instanced crowds usually arrive in skin and bone-buffer order.
        if (std::ranges::is_sorted(jobs, {}, [](const SkinBatchInput& j) {
                return std::tie(j.skin, j.bones, j.count, j.offset);
            })) {
            order.resize(jobs.size());
            std::iota(order.begin(), order.end(), 0u);
            return;
        }
        // A repeated permutation can survive offset or buffer changes. Strict
        // order including the original index proves uniqueness and stability.
        if (order.size() == jobs.size() && !order.empty() && order.front() < jobs.size()) {
            const auto key = [&](uint32_t i) {
                const auto& j = jobs[i];
                return std::tuple{j.skin, j.bones, j.count, j.offset, i};
            };
            size_t i = 1;
            while (i < order.size() && order[i] < jobs.size() && key(order[i - 1]) < key(order[i]))
                ++i;
            if (i == order.size())
                return;
        }
        static thread_local KeyGroups<3> groups;
        static thread_local std::vector<uint32_t> group, ranked, start;
        groups.Reset(jobs.size());
        group.resize(jobs.size());
        start.clear();
        for (size_t i = 0; i < jobs.size(); ++i) {
            group[i] = groups.Of({jobs[i].skin, jobs[i].bones, jobs[i].count});
            if (group[i] == start.size())
                start.push_back(0);
            ++start[group[i]];
        }
        ranked.resize(start.size());
        std::iota(ranked.begin(), ranked.end(), 0u);
        std::ranges::sort(ranked, {}, [&](uint32_t g) {
            return groups.Keys()[g];
        });
        uint32_t at = 0;
        for (const uint32_t g : ranked)
            at += std::exchange(start[g], at);
        order.resize(jobs.size());
        for (uint32_t i = 0; i < jobs.size(); ++i)
            order[start[group[i]]++] = i;
        // Jobs mostly arrive in the order of their offsets already.
        const auto place = [&](uint32_t i) {
            return std::pair{jobs[i].offset, i};
        };
        at = 0;
        for (const uint32_t g : ranked) {
            const auto jobsOfGroup = std::span(order).subspan(at, start[g] - at);
            if (!std::ranges::is_sorted(jobsOfGroup, {}, place))
                std::ranges::sort(jobsOfGroup, {}, place);
            at = start[g];
        }
    }
    inline bool SameSkinBatch(const SkinBatchInput& a, const SkinBatchInput& b) noexcept {
        return a.skin == b.skin && a.bones == b.bones && a.count == b.count;
    }
    struct SkinBatchRange {
        uint64_t offset = 0, bytes = 0;
        bool valid = false;
    };
    inline SkinBatchRange SkinBonesRange(std::span<const SkinBatchInput> jobs,
                                         std::span<const uint32_t> order) noexcept {
        if (order.empty())
            return {};
        uint64_t lo = UINT64_MAX, hi = 0;
        for (auto i : order) {
            if (i >= jobs.size())
                return {};
            const auto& job = jobs[i];
            if (!SameSkinBatch(jobs[order.front()], job) || !job.bytes || job.offset % 16 || job.bytes % 16 ||
                job.offset > UINT64_MAX - job.bytes)
                return {};
            lo = std::min(lo, job.offset);
            hi = std::max(hi, job.offset + job.bytes);
        }
        if (hi - lo > UINT32_MAX)
            return {};
        return {lo, hi - lo, true};
    }
}
