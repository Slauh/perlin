// Standalone CPU fixtures for skin job ordering and Java shadow candidate selection.
#include "client/systems/renderer/gpu/passes/SkinWorkPolicy.hpp"
#include "client/systems/renderer/gpu/pack/PackVisibilityPolicy.hpp"
#include <chrono>
#include <cstdio>
#include <random>
#include <unordered_map>
using namespace perlin::gpu;
struct Column {
    float x, z;
    unsigned id;
    unsigned layers[16]{};
};
template <class Fn> void measure(const char* name, Fn run) {
    using Clock = std::chrono::steady_clock;
    std::vector<double> samples;
    uint64_t hash = 0;
    for (int i = 0; i < 650; ++i) {
        auto start = Clock::now();
        auto v = run(i);
        auto end = Clock::now();
        hash = hash * 131 + v;
        if (i >= 50)
            samples.push_back(std::chrono::duration<double, std::micro>(end - start).count());
    }
    std::sort(samples.begin(), samples.end());
    std::printf("%s median %.3f us p99 %.3f us checksum %llx\n", name, samples[299], samples[593],
                (unsigned long long)hash);
}
int main() {
    std::vector<SkinBatchInput> jobs;
    std::vector<uint32_t> order;
    std::mt19937 random(89);
    for (unsigned i = 0; i < 4096; ++i)
        jobs.push_back({i / 64, 1, 128, i * 256ull, 256});
    auto skin = [&](int i) {
        OrderSkinBatches(jobs, order);
        return order[i % order.size()];
    };
    measure("ordered_skin", skin);
    std::shuffle(jobs.begin(), jobs.end(), random);
    measure("shuffled_skin", skin);
    std::unordered_map<int, Column> map;
    for (int z = -96; z <= 96; ++z)
        for (int x = -96; x <= 96; ++x)
            if (x * x + z * z <= 96 * 96)
                map.emplace(z * 512 + x, Column{float(x * 16 + 8), float(z * 16 + 8), unsigned(random())});
    std::vector<Column> candidates;
    float cx = -1024, cz = -1024;
    measure("moving_shadow", [&](int i) {
        const float x = 0.45f * i, z = 0.3f * i, reach = 216;
        uint64_t hash = 0;
        auto visit = [&](const Column& c) {
            const float dx = c.x - x, dz = c.z - z;
            if (dx * dx + dz * dz <= reach * reach)
                hash = hash * 131 + c.id;
        };
#ifdef BASELINE
        for (auto& e : map)
            visit(e.second);
#else
        if(std::abs(x-cx)>32 || std::abs(z-cz)>32) {
            candidates.clear();
            cx=x;cz=z;
            for(auto& e:map) {
                const auto& c=e.second;
                if(ShadowColumnCandidate(c.x,c.z,x,z,reach)) candidates.push_back(c);
            }
        }
        for(const auto& c:candidates) visit(c);
#endif
        return hash;
    });
}
