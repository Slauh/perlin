#pragma once
#include "client/features/mods/CullLists.hpp"
#include "client/features/mods/ModActorRules.hpp"
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModSceneRules.hpp"
#include "client/systems/renderer/gpu/mods/ModGpuHub.hpp"

#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace perlin {
    // Handlers store what a plugin asked for. The main thread shows it.
    struct ModHost::ModSceneState {
        using FrameIn = entity::EntityRenderer::FrameIn;

        std::mutex mutex; // of the values below
        mods::OwnedValues<uint64_t, abi::DynamicLight> lights;
        mods::OwnedValues<uint64_t, abi::WorldDecal> decals;
        mods::OwnedValues<std::string, abi::WorldWaypoint> waypoints;
        mods::cull::Leases<abi::AtmosphereOverride> atmosphere;
        std::vector<std::pair<particle::Kind, particle::ParticleSystem::Burst>> bursts;

        // The GPU hub runs these passes for the plugin that owns them.
        struct Pass {
            abi::PostEffectPass wanted;
            std::string layer; // its name in the hub
            uint32_t pipeline = 0;
            uint32_t pack = 0; // the pack the pipeline was made from
            gpu::ModProgram program;
            uint32_t slot = 0;
            bool shown = false;
        };
        struct Passes {
            uint32_t generation = 0; // of the renderer that has what follows
            uint32_t picture = 0, sampler = 0, builtIn = 0;
            uint32_t serial = 0;
            std::map<std::string, Pass> byId;
        };
        std::map<std::string, Passes> passes;

        // Only the main thread uses what follows.
        const Level* level = nullptr;
        int dimension = -1;
        uint64_t generation = 0;

        struct Image {
            uint32_t handle = 0;
            uint64_t used = 0;
        };
        const RenderContext* imageOwner = nullptr;
        std::map<std::string, Image> images;
        uint64_t round = 0;
        uint32_t ImageFor(RenderContext& renderer, const std::string& path);
        void DropUnusedImages(RenderContext& renderer);

        // A decal cut to the blocks behind it.
        struct Piece {
            std::string texture;
            float alpha = 1;
            std::vector<std::pair<glm::dvec3, glm::vec2>>
                corners;                 // of triangles, with their place in the picture
            std::vector<glm::dvec3> lit; // where each triangle takes its light
        };
        std::vector<Piece> pieces;
        uint64_t piecesSerial = ~uint64_t{0}, piecesRevision = 0;
        glm::ivec3 piecesFrom{0};
        void CutDecals(const Level& world, const BlockLibrary* blocks, const glm::dvec3& camera);
        std::vector<FrameIn::ModText> texts;

        void RegisterQueries(ModHost& host);
        void RegisterShown(ModHost& host);
        void RegisterPasses(ModHost& host);
        void SyncWorld(ModHost& host, GameSession* live);
        void ShowDecals(ModHost& host, const FrameIn& in);
        void ShowWaypoints(ModHost& host, FrameIn& in);
        void RunPasses(ModHost& host);
        bool RunPass(gpu::ModGpuHub& hub, const std::string& plugin, Passes& own, Pass& pass);
        static void HidePass(gpu::ModGpuHub& hub, const std::string& plugin, Pass& pass);
    };
}
