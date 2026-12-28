#include "client/systems/renderer/StreamingMemory.hpp"
#include <cassert>

int main() {
    using perlin::StreamingMemory;
    constexpr uint64_t mib = 1ull << 20, total = 16384 * mib;
    static_assert(StreamingMemory::Budget(total) == 4096 * mib);
    StreamingMemory guard;
    for (int i = 0; i < 120; ++i)
        guard.Sample(128, 20000, 2600 * mib, total, false);
    assert(guard.limit == 128);
    for (int i = 0; i < 2; ++i)
        guard.Sample(128, 20409, 8311 * mib, total, false);
    assert(guard.limit == 128);
    guard.Sample(128, 20409, 8311 * mib, total, false);
    const int reduced = guard.limit;
    assert(reduced == 80);
    for (int i = 0; i < 12; ++i)
        guard.Sample(128, 20409, 8311 * mib, total, true);
    assert(guard.limit == reduced);
    for (int i = 0; i < 45; ++i)
        guard.Sample(128, 12000, 2200 * mib, total, false);
    assert(guard.limit == reduced + 2);
    guard = {};
    for (int i = 0; i < 3; ++i)
        guard.Sample(64, 8000, 500 * mib, total, true);
    assert(guard.limit < 64);
    guard = {};
    for (int i = 0; i < 120; ++i)
        guard.Sample(8, 300, 9000 * mib, total, true);
    assert(guard.limit == 128);
}
