#pragma once

#include "util/ThreadPool.hpp"

#include <cstddef>
#include <vector>

namespace perlin::entity {
    inline constexpr size_t kPosesPerHelper = 4;

    // Each index owns a distinct view. Advancing it decides whether this frame needs
    // new layers. Leave draws and non-independent actors in their original order.
    template <class Advance, class Build>
    void RunActorJobs(ThreadPool& workers, std::vector<size_t>& jobs, Advance advance, Build build) {
        // Tracking a crowd (including cape physics) is itself worth sharing. Keep
        // it in the same dispatch as the poses, without a second worker barrier.
        constexpr size_t parallelTracking = 32;
        if (jobs.size() >= parallelTracking) {
            workers.ParallelFor(
                jobs.size(),
                [&](size_t i) {
                    if (advance(jobs[i]))
                        build(jobs[i]);
                },
                jobs.size() / kPosesPerHelper);
            return;
        }

        // In small scenes a handful of visible rigs can be surrounded by items,
        // cached poses or culled actors. Only wake helpers for actual builds.
        std::erase_if(jobs, [&](size_t i) {
            return !advance(i);
        });
        if (jobs.size() < kPosesPerHelper) {
            for (size_t i : jobs)
                build(i);
            return;
        }
        workers.ParallelFor(
            jobs.size(),
            [&](size_t i) {
                build(jobs[i]);
            },
            jobs.size() / kPosesPerHelper);
    }
}
