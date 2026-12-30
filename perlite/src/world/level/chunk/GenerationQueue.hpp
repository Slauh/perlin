#pragma once
#include "world/level/chunk/ChunkSection.hpp"

#include <algorithm>
#include <climits>
#include <utility>
#include <vector>

namespace perlin::server {
    // Owned by ChunkManager under its mutex. The scored prefix is valid until
    // viewers or priority overrides change. Appending only dirties the tail.
    class GenerationQueue {
    public:
        size_t Size() const {
            return entries.size() - head;
        }
        void Clear() {
            entries.clear();
            head = scored = 0;
        }
        void Invalidate() {
            scored = head;
        }
        void Push(ChunkPos pos) {
            entries.emplace_back(0, pos);
        }
        void Take(std::vector<ChunkPos>& batch, size_t count) {
            count = std::min(count, Size());
            batch.clear();
            batch.reserve(count);
            for (size_t i = 0; i < count; ++i)
                batch.push_back(entries[head++].second);
            scored = std::max(scored, head);
            if (!Size()) {
                Clear();
            } else if (head >= 256 && head >= Size()) {
                entries.erase(entries.begin(), entries.begin() + static_cast<std::ptrdiff_t>(head));
                scored -= head;
                head = 0;
            }
        }
        template <class Priority>
        void TakeNearest(std::vector<ChunkPos>& batch, size_t count, std::vector<ChunkPos>& dropped,
                         Priority priority) {
            for (size_t i = scored; i < entries.size(); ++i) {
                const auto pos = entries[i].second;
                const int rank = priority(pos);
                if (rank == INT_MAX)
                    dropped.push_back(pos);
                else
                    entries[scored++] = {rank, pos};
            }
            entries.resize(scored);
            count = std::min(count, Size());
            const auto first = entries.begin() + static_cast<std::ptrdiff_t>(head);
            std::partial_sort(first, first + static_cast<std::ptrdiff_t>(count), entries.end(),
                              [](const auto& a, const auto& b) {
                                  return a.first < b.first;
                              });
            Take(batch, count);
        }

    private:
        std::vector<std::pair<int, ChunkPos>> entries;
        size_t head = 0, scored = 0;
    };
}
