// Build against both source revisions. Pass a Bedrock pack directory.
// Exercise sparse motion at capacity, owner eviction, clear, and tail swaps.
#include "client/systems/particle/DataParticles.hpp"
#include <bit>
#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace perlin::particle;
    if (argc != 2)
        return 1;
    DataParticles effects;
    effects.ConfigureNow({argv[1]});
    std::vector<CustomQuad> quads;
    CameraView camera;
    DataWorld world;
    uint64_t hash = 0;
    auto feed = [&](auto value) {
        if constexpr (sizeof(value) == 8)
            hash = hash * 1000003 + std::bit_cast<uint64_t>(value);
        else
            hash = hash * 1000003 + std::bit_cast<uint32_t>(value);
    };
    size_t peak = 0;
    for (int frame = 0; frame < 480; ++frame) {
        if (frame == 201)
            effects.Clear();
        if (frame % 4 == 0) {
            for (int i = 0; i < 43; ++i) {
                const char* id = i % 5 == 0 ? "totem_particle"
                                 : i % 3    ? "sparkler_emitter"
                                            : "mobflame_emitter";
                if (!effects.Spawn(std::string("minecraft:") + id, {i, 70, frame % 16}))
                    return 2;
            }
        }
        camera.instanceBasis = frame % 2 == 1;
        if (frame % 7 == 0)
            world.solid = [](int, int y, int) {
                return y < 70;
            };
        else
            world.solid = {};
        effects.Update(frame % 5 ? 1.f / 60 : .075f, world);
        effects.Collect(camera, world, quads, DataParticles::Output::Replace);
        peak = std::max(peak, quads.size());
        feed(uint64_t(quads.size()));
        for (const auto& q : quads) {
            for (int k = 0; k < 3; ++k) {
                feed(q.centre[k]);
                feed(q.right[k]);
                feed(q.up[k]);
                feed(q.drawScale[k]);
            }
            feed(q.abgr);
            feed(q.u0);
            feed(q.v0);
            feed(q.u1);
            feed(q.v1);
            feed(int(q.blockLight));
            feed(int(q.skyLight));
            feed(int(q.blend));
            for (unsigned char c : q.texture)
                feed(unsigned(c));
        }
        std::printf("%d %zu %016llx\n", frame, quads.size(), (unsigned long long)hash);
    }
    return peak == 4096 ? 0 : 3;
}
