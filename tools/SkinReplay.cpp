// Include the CPU-target output of entity_skin_batch.slang.
#include "skin.cpp"
#include <vector>
#include <cstdio>
#include <random>
#include <cstring>
int main() {
    static_assert(sizeof(PushData_0) == 112);
    constexpr unsigned count = 129, jobs = 256;
    std::mt19937 rng(98);
    auto randomFloat = [&] {
        return static_cast<float>(int(rng() % 2001) - 1000) / 1000.f;
    };
    std::vector<SkinVertex_0> skin(count);
    for (auto& v : skin)
        v = {randomFloat(), randomFloat(), randomFloat(), randomFloat(), randomFloat(),
             randomFloat(), randomFloat(), randomFloat(), rng() % 8u};
    std::vector<uint32_t> bones(jobs * 8 * 16), params(jobs * 28), out(jobs * 6 * count, 0xcdcdcdcdu);
    for (auto& u : bones) {
        auto f = randomFloat();
        std::memcpy(&u, &f, 4);
    }
    for (unsigned i = 0; i < jobs; ++i) {
        PushData_0 p{};
        p.rot0_0 = {.8f, 0, .6f, 0};
        p.rot1_0 = {0, 1, 0, 0};
        p.rot2_0 = {-.6f, 0, .8f, 0};
        p.light_0 = {.25f, .78f, .9f, float(i % 3)};
        p.tint_0 = {.67f, .9f, .8f, .56f};
        p.uv_0 = {1.f, .5f, .25f, .5f};
        p.flat_0 = (i / 3) % 2;
        p.count_0 = 1 + (i * 13) % count;
        p.outBase_0 = i * 6 * count;
        p.pad_0 = i * 8 * 64;
        std::memcpy(params.data() + 28 * i, &p, sizeof(p));
    }
    GlobalParams_0 g{};
    g.skin_0 = {skin.data(), skin.size()};
    g.bones_0 = {bones.data(), bones.size() * 4};
    g.output_0 = {out.data(), out.size()};
    g.batchParams_0 = {params.data(), params.size() * 4};
    ComputeVaryingInput vi{};
    vi.endGroupID = {3, jobs, 1};
    csMain(&vi, nullptr, &g);
    for (unsigned i = 0; i < jobs; ++i)
        for (unsigned j = 1 + (i * 13) % count; j < count; ++j)
            for (unsigned k = 0; k < 6; ++k)
                if (out[(i * count + j) * 6 + k] != 0xcdcdcdcdu)
                    return 2;
    return std::fwrite(out.data(), 4, out.size(), stdout) == out.size() ? 0 : 1;
}
