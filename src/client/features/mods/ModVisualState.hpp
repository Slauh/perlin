#pragma once
#include "client/features/mods/CullLists.hpp"
#include "client/features/mods/ModCullState.hpp"
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModVisuals.hpp"

#include <mutex>

namespace perlin {
    // Handlers only store what a plugin asked for. The main thread puts it together once a frame.
    struct ModHost::ModVisualState {
        std::mutex mutex;
        mods::cull::Leases<abi::RenderSwitches> switches;
        mods::cull::Leases<abi::RenderLimits> limits;
        mods::cull::Leases<mods::ParticleFilter> particles;
        mods::cull::Leases<abi::ActorFilterSetRequest> actors;
        mods::cull::Leases<abi::AmbientDust> dust;
        mods::cull::Leases<std::vector<uint8_t>> lightmaps;
        mods::cull::Leases<abi::ItemPhysicsTuneRequest> itemPhysics;
        mods::cull::Leases<abi::HurtFlashTuneRequest> hurtFlash;
        mods::cull::Leases<abi::GlintStyle> glint;
        mods::cull::Leases<abi::SkyStyle> sky;
        mods::cull::Leases<abi::FogDensitySetRequest> fogDensity;
        mods::cull::Leases<abi::LiquidStyle> water, lava;
        mods::cull::Leases<abi::ColorGrade> grade;
        mods::cull::Leases<abi::FoliageStyle> foliage;
        mods::cull::Leases<mods::BlockTints> tints;
        // What the terrain is built with. The mutex guards it, because plugins may rebuild it too.
        mods::TerrainLook terrain;
        bool changed = false;
        std::optional<abi::FogState> fog;

        // The rest belongs to the main thread.
        mods::Visuals now;
        mods::EffectCounter effects;
        mods::TextureClock textures;
        const GameSession* world = nullptr;
        double cloudShift = 0;
        std::chrono::steady_clock::time_point pumped{};
        struct {
            std::string path;
            uint32_t handle = 0;
            const RenderContext* owner = nullptr;
        } glintTexture;

        template <class Visit> void EachList(Visit&& visit) {
            visit(switches);
            visit(limits);
            visit(particles);
            visit(actors);
            visit(dust);
            visit(lightmaps);
            visit(itemPhysics);
            visit(hurtFlash);
            visit(glint);
            visit(sky);
            visit(fogDensity);
            visit(water);
            visit(grade);
            visit(lava);
            visit(foliage);
            visit(tints);
        }

        void Register(ModHost& host);
        void Merge();
        void Pump(ModHost& host, GameSession* live);
        void Drop(const std::string& plugin);
        void Owners(std::set<std::string>& owners);
        void UpdateGlintTexture(RenderContext* renderer);
        int Times(ModHost& host, const abi::EventActorEffect& effect, bool keepsRunning);
    };
}
