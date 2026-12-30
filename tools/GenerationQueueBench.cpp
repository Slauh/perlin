#include "world/level/chunk/GenerationQueue.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <random>

using namespace perlin;
using namespace perlin::server;

namespace {
    // Reference implementation of the original queue, including partial_sort ties.
    struct Reference {
        std::deque<ChunkPos> queue;
        void Push(ChunkPos p) {
            queue.push_back(p);
        }
        size_t Size() const {
            return queue.size();
        }
        void Invalidate() {}
        void Take(std::vector<ChunkPos>& batch, size_t count) {
            count = std::min(count, queue.size());
            batch.assign(queue.begin(), queue.begin() + count);
            queue.erase(queue.begin(), queue.begin() + count);
        }
        template <class Priority>
        void TakeNearest(std::vector<ChunkPos>& batch, size_t count, std::vector<ChunkPos>& dropped,
                         Priority priority) {
            std::vector<std::pair<int, ChunkPos>> keep;
            keep.reserve(queue.size());
            for (const auto& p : queue) {
                const int d = priority(p);
                if (d == INT_MAX)
                    dropped.push_back(p);
                else
                    keep.emplace_back(d, p);
            }
            count = std::min(count, keep.size());
            std::partial_sort(keep.begin(), keep.begin() + count, keep.end(),
                              [](const auto& a, const auto& b) {
                                  return a.first < b.first;
                              });
            batch.clear();
            for (size_t i = 0; i < count; ++i)
                batch.push_back(keep[i].second);
            queue.clear();
            for (size_t i = count; i < keep.size(); ++i)
                queue.push_back(keep[i].second);
        }
    };

    template <class Queue> std::vector<ChunkPos> Run(bool moving) {
        Queue queue;
        std::mt19937 rng(816);
        std::vector<ChunkPos> trace, batch, dropped;
        int center = 0;
        for (int step = 0; step < 600; ++step) {
            for (int i = 0; i < (step == 0 ? 4096 : 6); ++i)
                queue.Push({int(rng() % 101) - 50, int(rng() % 101) - 50});
            if (moving && step % 13 == 0) {
                center = int(rng() % 41) - 20;
                queue.Invalidate();
            }
            if (moving && step % 19 == 0)
                queue.Take(batch, 7);
            else
                queue.TakeNearest(batch, 8, dropped, [&](ChunkPos p) {
                    const int dx = p.x - center;
                    const int distance = dx * dx + p.z * p.z;
                    return p.x == center ? -2 : p.z == center ? -1 : distance > 3600 ? INT_MAX : distance;
                });
            trace.insert(trace.end(), batch.begin(), batch.end());
            trace.push_back({int(queue.Size()), int(dropped.size())});
        }
        queue.Take(batch, queue.Size());
        trace.insert(trace.end(), batch.begin(), batch.end());
        trace.insert(trace.end(), dropped.begin(), dropped.end());
        return trace;
    }
}

int main() {
    using Clock = std::chrono::steady_clock;
    for (bool moving : {false, true}) {
        const auto start = Clock::now();
        const auto expected = Run<Reference>(moving);
        const auto middle = Clock::now();
        const auto actual = Run<GenerationQueue>(moving);
        const auto end = Clock::now();
        if (actual != expected)
            std::abort();
        std::printf("%s %.3f %.3f\n", moving ? "moving" : "stationary",
                    std::chrono::duration<double, std::milli>(middle - start).count(),
                    std::chrono::duration<double, std::milli>(end - middle).count());
    }
}
