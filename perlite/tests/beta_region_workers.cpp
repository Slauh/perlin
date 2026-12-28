// Exercise concurrent readers, negative coordinates and direct-mapped cache evictions.
#include "world/level/levelgen/beta/BetaRegion.hpp"
#include <array>
#include <future>
#include <iostream>

using namespace perlin::server::beta;

namespace {
    uint64_t Fingerprint(const BetaRegion& region, int x, int z) {
        const auto pass = region.At(x, z);
        uint64_t h = 1;
        for (const auto& changes : pass->blocks) {
            h = h * 31 + changes.size();
            for (const auto& change : changes)
                for (auto byte : {change.x, change.y, change.z, change.block, change.depth})
                    h = h * 31 + byte;
        }
        return h;
    }
}

int main() {
    constexpr std::array<std::pair<int, int>, 8> points{{
        {-1, -1}, {0, -1}, {-1, 0}, {0, 0}, {16, 0}, {2, 3}, {18, 3}, {-16, -16},
    }};
    BetaRegion serial(8128), concurrent(8128);
    std::array<uint64_t, points.size()> expected{};
    for (size_t i = 0; i < points.size(); ++i)
        expected[i] = Fingerprint(serial, points[i].first, points[i].second);
    std::array<std::future<bool>, 4> workers;
    for (size_t start = 0; start < workers.size(); ++start)
        workers[start] = std::async(std::launch::async, [&, start] {
            for (size_t n = 0; n < points.size(); ++n) {
                const auto i = (start + n) % points.size();
                const auto [x, z] = points[i];
                if (Fingerprint(concurrent, x, z) != expected[i])
                    return false;
            }
            return true;
        });
    for (auto& worker : workers)
        if (!worker.get())
            return 1;
    std::cout << "Concurrent population matches serial order.\n";
}
