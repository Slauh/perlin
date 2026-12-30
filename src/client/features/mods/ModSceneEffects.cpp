#include "client/features/mods/ModSceneState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/renderer/gpu/mods/ModGpuHub.hpp"
#include "client/systems/renderer/gpu/mods/PackSubset.hpp"
#include "util/Resources.hpp"

#include <algorithm>
#include <cstring>

namespace perlin {
    using abi::Op;
    using abi::Status;
    using mods::CallContext;
    namespace scene = mods::scene;
    namespace stream = gpu::stream;

    namespace {
        constexpr const char* kEffectProgram = "mod_effect";
        constexpr const char* kPictureSlot = "s_cur";

        // The shader of the built-in effects alone, so that a plugin does not load every shader of the game.
        const std::vector<uint8_t>& EffectPack() {
            static const std::vector<uint8_t> pack = [] {
                std::string all;
                conduit::shader_library library;
                if (!resources::Read("perlin_shaders.pack", all) ||
                    !library.load({reinterpret_cast<const uint8_t*>(all.data()), all.size()}))
                    return std::vector<uint8_t>{};
                return gpu::PackSubset(library, kEffectProgram, kPictureSlot);
            }();
            return pack;
        }

        // Where a shader of a plugin takes the picture from.
        const gpu::ModSlot* PictureSlot(const std::vector<gpu::ModSlot>& slots) {
            for (const char* name : {"s_scene", kPictureSlot})
                if (const auto found = std::ranges::find(slots, name, &gpu::ModSlot::name);
                    found != slots.end())
                    return &*found;
            return slots.empty() ? nullptr : &slots.front();
        }

        void PutUniform(std::vector<uint8_t>& block, const gpu::ModProgram& program, std::string_view name,
                        std::span<const float> values) {
            const auto member = std::ranges::find(program.uniforms, name, &gpu::ModUniform::name);
            if (member == program.uniforms.end() || member->offset >= block.size())
                return;
            const size_t room = std::min<size_t>(member->bytes, block.size() - member->offset);
            const size_t bytes = std::min(room, values.size_bytes()) / sizeof(float) * sizeof(float);
            if (bytes)
                std::memcpy(block.data() + member->offset, values.data(), bytes);
        }
    }

    void ModHost::ModSceneState::HidePass(gpu::ModGpuHub& hub, const std::string& plugin, Pass& pass) {
        if (pass.shown)
            hub.ClearLayer(plugin, pass.layer);
        if (pass.pipeline)
            hub.Destroy(plugin, gpu::ModResource::Pipeline, pass.pipeline);
        pass.pipeline = 0;
        pass.shown = false;
    }

    bool ModHost::ModSceneState::RunPass(gpu::ModGpuHub& hub, const std::string& plugin, Passes& own,
                                         Pass& pass) {
        using gpu::HubStatus;
        const auto& wanted = pass.wanted;
        const auto builtIn = scene::EffectNamed(wanted.shader);
        uint32_t pack = 0;
        gpu::ModProgram program;
        std::vector<gpu::ModSlot> slots;
        // A shader of the plugin counts before an effect of the same name.
        const bool custom = hub.FindProgram(plugin, wanted.shader, pack, program, slots);
        if (!custom) {
            if (!builtIn)
                return false;
            if (!own.builtIn) {
                gpu::ModPackSummary summary;
                if (hub.LoadPack(plugin, EffectPack(), summary) != HubStatus::Ok)
                    return false;
                own.builtIn = summary.id;
            }
            if (!hub.FindProgram(plugin, kEffectProgram, pack, program, slots))
                return false;
        }
        if (!own.picture) {
            gpu::ModTextureDesc picture;
            constexpr uint32_t kSampled = 1u << 0, kCopyTarget = 1u << 5;
            picture.format = static_cast<uint8_t>(abi::GpuFormat::Screen);
            picture.usage = kSampled | kCopyTarget;
            picture.screenSized = true;
            picture.name = "post effect picture";
            if (hub.CreateTexture(plugin, std::move(picture), own.picture) != HubStatus::Ok)
                return false;
        }
        if (!own.sampler && hub.CreateSampler(plugin, {}, own.sampler) != HubStatus::Ok)
            return false;
        if (pass.pipeline && (pass.pack != pack || pass.program.name != program.name))
            HidePass(hub, plugin, pass);
        if (!pass.pipeline) {
            const auto* slot = PictureSlot(slots);
            gpu::ModPipelineDesc desc;
            desc.pack = pack;
            desc.program = program.name;
            desc.name = "post effect";
            if (!slot || hub.CreatePipeline(plugin, std::move(desc), pass.pipeline) != HubStatus::Ok)
                return false;
            pass.pack = pack;
            pass.slot = slot->slot;
            pass.program = std::move(program);
        }

        // It starts again every hour, before a float gets too coarse for it.
        const float seconds = static_cast<float>(
            std::fmod(std::chrono::duration<double>(mods::OverrideNow().time_since_epoch()).count(), 3600.0));
        const auto device = hub.Info();
        std::vector<uint8_t> uniforms(pass.program.uniformBytes);
        if (custom) {
            const float size[] = {static_cast<float>(device.width), static_cast<float>(device.height)};
            PutUniform(uniforms, pass.program, "u_params", wanted.params);
            PutUniform(uniforms, pass.program, "u_intensity", {&wanted.intensity, 1});
            PutUniform(uniforms, pass.program, "u_time", {&seconds, 1});
            PutUniform(uniforms, pass.program, "u_resolution", size);
        } else {
            const float effect[] = {static_cast<float>(*builtIn), wanted.intensity, seconds};
            PutUniform(uniforms, pass.program, "u_effect", effect);
            PutUniform(uniforms, pass.program, "u_params", *scene::EffectValues(*builtIn, wanted.params));
        }

        stream::Writer commands;
        commands.add(stream::Cmd::CopyScreen, stream::CopyScreen{own.picture});
        stream::BeginPass target;
        target.colorCount = 1;
        commands.add(stream::Cmd::BeginPass, target);
        commands.add(stream::Cmd::SetPipeline, stream::SetPipeline{pass.pipeline});
        commands.add(stream::Cmd::BindTexture, stream::BindTexture{pass.slot, own.picture, own.sampler, 0});
        if (!uniforms.empty()) {
            const stream::SetUniforms head{0, static_cast<uint32_t>(uniforms.size())};
            commands.add(stream::Cmd::SetUniforms, &head, sizeof(head), uniforms.data(), uniforms.size());
        }
        commands.add(stream::Cmd::Draw, stream::Draw{3});
        commands.add(stream::Cmd::EndPass);
        return hub.Submit(plugin, pass.layer, gpu::ModStage::UnderHud, wanted.order, false,
                          commands.finish()) == HubStatus::Ok;
    }

    void ModHost::ModSceneState::RunPasses(ModHost& host) {
        if (passes.empty())
            return;
        auto& hub = host.deps.gpuHub;
        const uint32_t now = hub.Generation();
        for (auto& [plugin, own] : passes) {
            // A new renderer has nothing of what was made before.
            if (own.generation != now) {
                own.generation = now;
                own.picture = own.sampler = own.builtIn = 0;
                for (auto& [id, pass] : own.byId) {
                    pass.pipeline = 0;
                    pass.shown = false;
                }
            }
            for (auto& [id, pass] : own.byId) {
                const bool shows = pass.wanted.enabled && host.modLevel && RunPass(hub, plugin, own, pass);
                if (!shows && (pass.shown || pass.pipeline)) {
                    pass.shown = true;
                    HidePass(hub, plugin, pass);
                }
                pass.shown = shows;
            }
        }
    }

    void ModHost::ModSceneState::RegisterPasses(ModHost& host) {
        auto& scope = host.scope;
        auto& hub = host.deps.gpuHub;

        scope.Register(Op::PostEffectSet, [this, &hub](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            auto in = r.read<abi::PostEffectSetRequest>().pass;
            constexpr size_t kMostParams = gpu::kModMaxUniformBytes / sizeof(float);
            if (!r.Ok() || in.id.empty() || in.id.size() > 64 || in.shader.empty() ||
                in.shader.size() > 128 || !std::isfinite(in.intensity) || in.intensity < 0 ||
                in.intensity > 10 || in.params.size() > kMostParams ||
                !std::ranges::all_of(in.params, [](float value) {
                    return std::isfinite(value);
                }))
                return Status::BadArguments;
            const auto device = hub.Info();
            if (!device.available || !device.sceneCopy)
                return Status::Unavailable;
            uint32_t pack = 0;
            gpu::ModProgram program;
            std::vector<gpu::ModSlot> slots;
            if (hub.FindProgram(ctx.plugin, in.shader, pack, program, slots)) {
                if (!program.vertex || !program.fragment || slots.empty())
                    return Status::BadArguments;
            } else {
                const auto effect = scene::EffectNamed(in.shader);
                if (!effect)
                    return Status::NotFound;
                if (!scene::EffectValues(*effect, in.params))
                    return Status::BadArguments;
                if (EffectPack().empty())
                    return Status::Unavailable;
            }
            std::lock_guard lock(mutex);
            auto& own = passes[ctx.plugin];
            const auto found = own.byId.find(in.id);
            // The layers that the plugin has submitted itself count too.
            if (found == own.byId.end()) {
                const size_t waiting =
                    static_cast<size_t>(std::ranges::count_if(own.byId, [](const auto& entry) {
                        return !entry.second.shown;
                    }));
                if (hub.OwnLayers(ctx.plugin).size() + waiting >= gpu::kModMaxLayers)
                    return Status::Failed;
            }
            auto& pass = own.byId[in.id];
            if (pass.layer.empty())
                pass.layer = "post effect " + std::to_string(++own.serial);
            pass.wanted = std::move(in);
            w.write(abi::PostEffectSetResponse{true});
            return Status::Ok;
        });

        scope.Register(Op::PostEffectRemove, [this, &hub](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::PostEffectRemoveRequest>();
            if (!r.Ok() || in.id.empty())
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            const auto own = passes.find(ctx.plugin);
            if (own == passes.end())
                return Status::NotFound;
            const auto pass = own->second.byId.find(in.id);
            if (pass == own->second.byId.end())
                return Status::NotFound;
            HidePass(hub, ctx.plugin, pass->second);
            own->second.byId.erase(pass);
            return Status::Ok;
        });

        scope.Register(Op::PostEffectList, [this](CallContext& ctx, abi::Reader&, abi::Writer& w) {
            abi::PostEffectListResponse out;
            {
                std::lock_guard lock(mutex);
                if (const auto own = passes.find(ctx.plugin); own != passes.end())
                    for (const auto& [id, pass] : own->second.byId)
                        out.passes.push_back(pass.wanted);
            }
            std::ranges::stable_sort(out.passes, {}, &abi::PostEffectPass::order);
            w.write(out);
            return Status::Ok;
        });
    }
}
