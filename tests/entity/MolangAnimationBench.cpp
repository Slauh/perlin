// Headless replay of Bedrock animation files using the real EntityHost and pose path.
#include "client/systems/attachable/Animation.hpp"
#include "client/systems/entity/EntityHost.hpp"
#include "util/FileIo.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <filesystem>
using namespace perlin;
using namespace perlin::attachable;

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
    AnimationLibrary lib;
    std::vector<std::string> keys;
    for (auto actor : {"chicken", "cow", "creeper", "pig", "player", "sheep", "skeleton", "zombie"}) {
        std::string text, error;
        Json doc;
        if (!file::Read(std::filesystem::path(argv[1]) / "animations" / (std::string(actor) + ".json"),
                        text) ||
            !Json::Parse(text, doc, error) || !doc.Find("animations"))
            return 2;
        lib.LoadAnimations(text);
        for (const auto& [key, value] : doc.Find("animations")->ObjectOrEmpty())
            keys.push_back(key);
    }
    std::vector<const Animation*> clips;
    for (const auto& key : keys)
        if (auto a = lib.Find(key); a && !a->bones.empty())
            clips.push_back(a);
    if (clips.empty())
        return 3;
    struct Actor {
        entity::Entity state;
        entity::EntityHost host;
        molang::Scope scope;
        Pose pose;
    };
    std::vector<Actor> actors(512);
    for (size_t j = 0; j < actors.size(); ++j) {
        auto& a = actors[j];
        a.host.e = &a.state;
        a.host.bedrock = true;
        a.state.onGround = true;
        a.host.dt = 1.f / 60;
        a.host.limbAmount = 0.7f;
        a.host.groundSpeed = 2;
        a.scope.host = &a.host;
        a.scope.random.Seed(j + 7);
        a.scope.variables.SetNumber(molang::Intern("wing_flap"), 25);
    }
    std::vector<double> times, cpu;
    uint64_t hash = 0;
    for (int frame = 0; frame < 450; ++frame) {
        auto beginCpu = CpuUs();
        auto start = std::chrono::steady_clock::now();
        for (size_t j = 0; j < actors.size(); ++j) {
            auto& a = actors[j];
            float t = (frame + (j % 20)) / 60.f;
            a.host.animTime = a.host.life = t;
            a.host.walkDistance = a.host.limbSwing = t * 3;
            a.host.headYaw = t * 12;
            a.host.pitch = 25 - t;
            a.pose.clear();
            for (int layer = 0; layer < 3; ++layer) {
                const auto& clip = *clips[(j * 3 + layer) % clips.size()];
                Apply(clip, a.scope, clip.length > 0 ? std::fmod(t, clip.length) : t, .75f, a.pose);
            }
        }
        auto elapsed = std::chrono::steady_clock::now() - start;
        if (frame >= 50) {
            cpu.push_back(CpuUs() - beginCpu);
        }
        if (frame >= 50)
            times.push_back(std::chrono::duration<double, std::micro>(elapsed).count());
        for (const auto& a : actors)
            for (const auto& [bone, transform] : a.pose)
                for (auto v : {transform.position, transform.rotation, transform.scale})
                    for (int k = 0; k < 3; ++k)
                        hash = hash * 1000003 + std::bit_cast<uint32_t>(v[k]);
    }
    if (argc > 3)
        for (size_t i = 0; i < times.size(); ++i)
            std::fprintf(stderr, "%zu %.3f %.3f\n", i, times[i], cpu[i]);
    std::sort(cpu.begin(), cpu.end());
    std::sort(times.begin(), times.end());
    std::printf("%.2f %.2f %.2f %.2f %zu %llx\n", times[199], times[395], cpu[199], cpu[395], clips.size(),
                (unsigned long long)hash);
}
