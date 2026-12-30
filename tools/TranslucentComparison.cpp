// Build on Linux with the two baseline header paths supplied as string
// literals. Independent namespaces let each trial shuffle the run order.
#include PERLIN_ORIGINAL_SORT
#define perlin prior
#include PERLIN_PREVIOUS_SORT
#undef perlin
#define perlin current
#include "client/systems/renderer/gpu/terrain/TranslucentSort.hpp"
#undef perlin

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>

using Key = perlin::gpu::QuadSortKey;

int main() {
    std::mt19937 rng(4381);
    for (int type = 0; type < 2; ++type) {
        std::vector<std::vector<Key>> data(16);
        for (int frame = 0; frame < 16; ++frame) {
            for (unsigned i = 0; i < 4096; ++i) {
                const float x = float(i % 16) - (8.675f + frame * .13f);
                const float y = float(i / 16 % 16) - 3.554f;
                const float z = float(i / 256) - (10.125f - frame * .07f);
                data[frame].emplace_back(type ? x * x + y * y + z * z : float(rng() % 3000), i);
            }
        }
        auto refs = data;
        for (auto& reference : refs)
            std::ranges::stable_sort(reference, std::greater<>(), &Key::first);
        std::vector<Key> keys;
        for (int round = 0; round < 11; ++round) {
            std::vector<long> wall[3], cpu[3];
            for (int j = 0; j < 1021; ++j) {
                const int idx = rng() % 16;
                int order[3] = {0, 1, 2};
                std::shuffle(order, order + 3, rng);
                for (int v : order) {
                    keys = data[idx];
                    timespec a{}, b{};
                    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a))
                        return 1;
                    const auto start = std::chrono::steady_clock::now();
                    if (v == 0)
                        perlin::gpu::SortQuadKeys(keys);
                    else if (v == 1)
                        prior::gpu::SortQuadKeys(keys);
                    else
                        current::gpu::SortQuadKeys(keys);
                    const auto end = std::chrono::steady_clock::now();
                    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b))
                        return 1;
                    if (keys != refs[idx])
                        std::abort();
                    if (j < 20)
                        continue;
                    wall[v].push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
                    cpu[v].push_back((b.tv_sec - a.tv_sec) * 1000000000L + b.tv_nsec - a.tv_nsec);
                }
            }
            for (int v = 0; v < 3; ++v) {
                std::ranges::sort(wall[v]);
                std::ranges::sort(cpu[v]);
                std::printf("%d,%d,%d,%ld,%ld,%ld,%ld\n", type, round, v, wall[v][500], wall[v][990],
                            cpu[v][500], cpu[v][990]);
            }
        }
    }
}
