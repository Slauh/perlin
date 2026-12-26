// Standalone headless benchmark. Pass the root of a Bedrock resource pack.
#include "client/systems/particle/DataParticles.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>

using namespace perlin::particle;

#include <ctime>
namespace {
    double CpuUs() {
#if defined(CLOCK_THREAD_CPUTIME_ID)
        timespec t{};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
        return t.tv_sec * 1e6 + t.tv_nsec * .001;
#else
        return double(std::clock()) * 1e6 / CLOCKS_PER_SEC;
#endif
    }
}
int main(int argc, char** argv) {
    if (argc < 2)
        return 1;
    using Clock = std::chrono::steady_clock;
    DataParticles particles;
    particles.ConfigureNow({argv[1]});
    DataWorld world;
    CameraView view;
    std::vector<CustomQuad> quads;
    std::vector<double> updates, draws, total, cpu, render, both;
    uint64_t checksum = 0, count = 0;
    auto hash = [&](auto v) {
        if constexpr (sizeof(v) == 4)
            checksum = checksum * 1000003 + std::bit_cast<uint32_t>(v);
        else
            checksum = checksum * 1000003 + std::bit_cast<uint64_t>(v);
    };
    for (int round = 0; round < 5; ++round) {
        particles.Clear();
        for (int i = 0; i < 64; ++i)
            for (auto id :
                 {"totem_particle", "sparkler_emitter", "mobflame_emitter", "campfire_smoke_particle"}) {
                if (!particles.Spawn(std::string("minecraft:") + id, {i % 8, 70, i / 8}))
                    return 2;
            }
        for (int frame = 0; frame < 100; ++frame) {
            auto x = CpuUs();
            auto a = Clock::now();
            particles.Update(1.f / 60, world);
            auto b = Clock::now();
            auto y = CpuUs();
            particles.Collect(view, world, quads, DataParticles::Output::Replace);
            auto c = Clock::now();
            if (round > 0) {
                auto z = CpuUs();
                cpu.push_back(y - x);
                render.push_back(z - y);
                both.push_back(z - x);
                if (argc == 3)
                    std::fprintf(stderr, "%d %d %zu %.2f %.2f\n", round, frame, quads.size(), y - x, z - y);
                updates.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                draws.push_back(std::chrono::duration<double, std::micro>(c - b).count());
                total.push_back(updates.back() + draws.back());
            }
            count += quads.size();
            hash(static_cast<uint64_t>(quads.size()));
            for (const auto& q : quads) {
                for (int k = 0; k < 3; ++k) {
                    hash(q.centre[k]);
                    hash(q.right[k]);
                    hash(q.up[k]);
                }
                hash(q.u0);
                hash(q.v0);
                hash(q.u1);
                hash(q.v1);
                hash(q.abgr);
                hash(q.blend);
                hash(static_cast<int>(q.blockLight));
                hash(static_cast<int>(q.skyLight));
                for (unsigned char ch : q.texture)
                    hash(static_cast<unsigned>(ch));
            }
        }
    }
    if (argc > 3)
        for (size_t i = 0; i < updates.size(); ++i)
            std::fprintf(stderr, "%zu %.3f %.3f %.3f %.3f %.3f %.3f\n", i, updates[i], draws[i], total[i],
                         cpu[i], render[i], both[i]);
    for (auto* times : {&updates, &draws, &total, &cpu, &render, &both}) {
        std::sort(times->begin(), times->end());
        std::printf("%.2f %.2f ", (*times)[199], (*times)[395]);
    }
    std::printf("%llu %llx\n", (unsigned long long)count, (unsigned long long)checksum);
    return count == 0;
}
