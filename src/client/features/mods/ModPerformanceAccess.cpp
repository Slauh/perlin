#include "client/features/mods/ModActorRules.hpp"
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/features/mods/PerformanceRules.hpp"
#include "client/systems/diagnostics/MemoryTrim.hpp"
#include "client/systems/gfx/RenderContext.hpp"

namespace perlin {
    namespace {
        constexpr std::chrono::seconds kTrimPause{10};
    }

    struct ModHost::ModPerformanceState {
        std::mutex mutex;
        mods::cull::Leases<abi::ChunkTune> tunes;
        mods::cull::Leases<mods::performance::Rates> rates;
        bool ratesChanged = false;
        abi::ChunkWork chunks;
        bool chunksKnown = false;
        abi::ActorWork actors;
        TimePoint trimAgain{};
        // Only the main thread uses these.
        std::vector<mods::performance::PoseRate> poseRates;
    };

    void ModHost::DropModPerformance(const std::string& plugin) {
        if (!performanceArea)
            return;
        std::lock_guard lock(performanceArea->mutex);
        performanceArea->tunes.Drop(plugin);
        performanceArea->ratesChanged |= performanceArea->rates.Drop(plugin);
    }

    void ModHost::PumpModPerformance(GameSession*) {
        if (!performanceArea)
            return;
        auto& state = *performanceArea;
        std::lock_guard lock(state.mutex);
        const auto now = mods::OverrideNow();
        state.tunes.Expire(now);
        if (state.rates.Expire(now) || state.ratesChanged) {
            state.poseRates = mods::performance::Merge(state.rates);
            state.ratesChanged = false;
        }
        const auto [built, kept] = deps.entityRenderer.TakePoseWork();
        state.actors = {built, kept};
        const auto* level = deps.levelRenderer.get();
        state.chunksKnown = level && modLevel;
        if (!level)
            return;
        deps.levelRenderer->SetBuildTune(mods::performance::Merge(state.tunes));
        const auto count = [](size_t value) {
            return static_cast<uint32_t>(value);
        };
        state.chunks = {.waiting = count(level->PendingChunkColumns() - level->MeshesInFlight()),
                        .meshing = count(level->MeshesInFlight()),
                        .maxMeshing = count(level->MaxMeshesInFlight()),
                        .uploads = count(level->PendingUploads()),
                        .meshed = count(level->MeshedChunks()),
                        .shown = count(level->UploadedChunks()),
                        .frameUploads = count(level->FrameUploads()),
                        .frameUploadBytes = level->FrameUploadBytes(),
                        .uploadMs = static_cast<float>(level->UploadBudgetMs())};
    }

    void ModHost::PrepareModPerformance(entity::EntityRenderer::FrameIn& in) {
        if (performanceArea)
            in.poseRates = performanceArea->poseRates;
    }

    void ModHost::SetupModPerformance() {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;
        performanceArea = std::make_shared<ModPerformanceState>();

        scope.Register(Op::ChunkWorkGet, [this](CallContext&, abi::Reader&, abi::Writer& w) {
            std::lock_guard lock(performanceArea->mutex);
            if (!performanceArea->chunksKnown)
                return Status::Unavailable;
            w.write(performanceArea->chunks);
            return Status::Ok;
        });

        scope.Register(Op::ActorWorkGet, [this](CallContext&, abi::Reader&, abi::Writer& w) {
            std::lock_guard lock(performanceArea->mutex);
            w.write(performanceArea->actors);
            return Status::Ok;
        });

        scope.Register(Op::ChunkTuneSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::ChunkTuneSetRequest>();
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || !until || !mods::performance::Valid(in.tune, in.ticks))
                return Status::BadArguments;
            std::lock_guard lock(performanceArea->mutex);
            if (mods::performance::Keeps(in.tune))
                performanceArea->tunes.Drop(ctx.plugin);
            else
                performanceArea->tunes.Set(ctx.plugin, in.tune, *until);
            return Status::Ok;
        });

        scope.Register(Op::ActorRatesSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::ActorRatesSetRequest>();
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || !until || !mods::performance::Valid(in.rates))
                return Status::BadArguments;
            std::lock_guard lock(performanceArea->mutex);
            if (in.rates.empty())
                performanceArea->rates.Drop(ctx.plugin);
            else
                performanceArea->rates.Set(ctx.plugin, std::move(in.rates), *until);
            performanceArea->ratesChanged = true;
            return Status::Ok;
        });

        scope.Register(Op::ChunkRebuild, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::ChunkRebuildRequest>();
            if (!r.Ok() || in.chunks.empty() || in.chunks.size() > 256)
                return Status::BadArguments;
            if (!modLevel)
                return Status::Unavailable;
            scope.PostMain([this, level = modLevel, chunks = std::move(in.chunks)] {
                if (level == modLevel && deps.levelRenderer)
                    for (const auto& chunk : chunks)
                        deps.levelRenderer->RebuildColumn({chunk.first, chunk.second});
            });
            return Status::Ok;
        });

        scope.Register(Op::MemoryTrim, [this](CallContext&, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::MemoryTrimRequest>();
            if (!r.Ok())
                return Status::BadArguments;
            {
                std::lock_guard lock(performanceArea->mutex);
                const auto now = Clock::now();
                if (now < performanceArea->trimAgain)
                    return Status::Unavailable;
                performanceArea->trimAgain = now + kTrimPause;
            }
            scope.PostMain([this, caches = in.chunkCaches] {
                if (caches && deps.renderer)
                    deps.renderer->TrimChunkCaches();
                TrimMemory(false);
            });
            return Status::Ok;
        });
    }
}
