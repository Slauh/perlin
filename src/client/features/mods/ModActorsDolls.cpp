#include "client/features/mods/ModActorsState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/systems/input/Input.hpp"

#include <algorithm>
#include <cmath>

namespace perlin {
    namespace {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;

        constexpr size_t kMostDolls = 16;
        constexpr float kFarthest = 65536.0f;

        // The dolls of plugins never share a view with an actor of the world or with a doll of the game.
        uint64_t DollId(const std::string& plugin, const std::string& id) {
            constexpr uint64_t kPluginDolls = 0xFFFFFFFE00000000ull;
            return kPluginDolls | (std::hash<std::string>{}(plugin + "/" + id) & 0xFFFFFFFFull);
        }
    }

    void ModHost::ModActorsState::RegisterDolls(ModHost& host) {
        auto& scope = host.scope;

        scope.Register(Op::DollSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::DollSetRequest>().doll;
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || in.id.empty() ||
                !mods::Finite(in.x, in.y, in.width, in.height, in.zoom, in.yaw, in.pitch, in.headYaw,
                              in.headPitch, in.alpha) ||
                in.width <= 0 || in.height <= 0 || in.width > kFarthest || in.height > kFarthest ||
                std::abs(in.x) > kFarthest || std::abs(in.y) > kFarthest || in.zoom <= 0 || in.zoom > 64 ||
                in.alpha < 0 || in.alpha > 1)
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            entity::Entity actor;
            if (in.actor == host.modLive->Movement().RuntimeId())
                in.actor = 0;
            if (in.actor && !host.modLive->Entities().Find(in.actor, actor))
                return Status::NotFound;
            std::lock_guard lock(mutex);
            if (!dolls.Has(ctx.plugin, in.id) && dolls.Count(ctx.plugin) >= kMostDolls)
                return Status::BadArguments;
            const std::string id = in.id;
            dolls.Set(ctx.plugin, id, std::move(in), *until);
            return Status::Ok;
        });

        scope.Register(Op::DollClear, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::DollClearRequest>();
            if (!r.Ok() || r.Remaining() || in.id.empty())
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            return dolls.Erase(ctx.plugin, in.id) ? Status::Ok : Status::NotFound;
        });

        scope.Register(Op::NativeDollSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::NativeDollSetRequest>();
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || !mods::Finite(in.dx, in.dy, in.scale, in.yaw) ||
                in.scale <= 0 || in.scale > 16 || std::abs(in.dx) > kFarthest || std::abs(in.dy) > kFarthest)
                return Status::BadArguments;
            std::lock_guard lock(mutex);
            paperDoll.Set(ctx.plugin, 0, {in.hidden, in.dx, in.dy, in.scale, in.yaw}, *until);
            return Status::Ok;
        });
    }

    ModHost::PaperDollTune ModHost::ModPaperDoll() {
        if (!actorsArea)
            return {};
        auto& state = *actorsArea;
        std::lock_guard lock(state.mutex);
        const auto* tune = state.paperDoll.Find(0);
        return tune ? *tune : PaperDollTune{};
    }

    void ModHost::DrawModDolls(const entity::EntityRenderer::FrameIn& in,
                               const std::optional<entity::Entity>& self, int fbW, int fbH) {
        struct Doll {
            uint64_t id = 0;
            abi::DollView view;
        };
        if (!actorsArea)
            return;
        std::vector<Doll> dolls;
        {
            auto& state = *actorsArea;
            std::lock_guard lock(state.mutex);
            if (state.dolls.Empty())
                return;
            state.dolls.Each(
                [&](const std::string& plugin, const std::string& id, const abi::DollView& view) {
                    dolls.push_back({DollId(plugin, id), view});
                });
        }
        for (const auto& [id, view] : dolls) {
            entity::Entity actor;
            if (view.actor == 0) {
                if (!self)
                    continue;
                actor = *self;
                actor.isSelf = true;
            } else if (!modLive || !modLive->Entities().Find(view.actor, actor)) {
                continue;
            }
            const auto [width, height] = deps.entityRenderer.HitBox(actor);
            const auto place =
                mods::PlaceDoll(view.x, view.y, view.width, view.height, view.zoom, width, height);
            actor.runtimeId = id;
            actor.pos = {0.0, 0.0, 0.0};
            actor.vehicleUid = 0;
            actor.moveSerial = 1;
            actor.flags &= ~(entity::flag::Riding | entity::flag::Sneaking);
            actor.yaw = view.yaw;
            actor.headYaw = view.yaw + view.headYaw;
            actor.pitch = view.headPitch;
            if (view.followPointer) {
                // As the player in the inventory looks at the pointer.
                constexpr float kBodyDegrees = 20.0f, kHeadDegrees = 40.0f, kLookBlocks = 1.35f;
                const float away = std::max(place.pixelsPerBlock * kLookBlocks, 1.0f);
                const float eyes = place.feetY - height * 0.9f * place.pixelsPerBlock;
                const float turn = std::atan((place.centerX - deps.input.MouseX()) / away);
                actor.yaw += turn * kBodyDegrees;
                actor.headYaw = view.yaw + turn * kHeadDegrees;
                actor.pitch = -std::atan((eyes - deps.input.MouseY()) / away) * kBodyDegrees;
            }
            uint32_t hidden = 0;
            if (!view.armor)
                hidden |= 0b0011111;
            if (!view.items)
                hidden |= 0b1100000;
            mods::HideEquipment(actor, hidden);

            auto frame = in;
            frame.dollPitch = view.pitch;
            if (!view.animate) {
                frame.paused = true;
                frame.dt = 0.0f;
            }
            if (view.alpha < 1.0f)
                frame.modLook = [alpha = view.alpha](const entity::Entity&) {
                    entity::EntityRenderer::FrameIn::ModLook look;
                    look.alpha = alpha;
                    return std::optional(look);
                };
            const int left = std::clamp(static_cast<int>(std::floor(view.x)), 0, fbW),
                      top = std::clamp(static_cast<int>(std::floor(view.y)), 0, fbH);
            const int right = std::clamp(static_cast<int>(std::ceil(view.x + view.width)), left, fbW),
                      bottom = std::clamp(static_cast<int>(std::ceil(view.y + view.height)), top, fbH);
            const int clip[4] = {left, top, right - left, bottom - top};
            if (clip[2] == 0 || clip[3] == 0)
                continue;
            deps.entityRenderer.RenderDoll(actor, frame, place.centerX, place.feetY, place.pixelsPerBlock,
                                           clip);
        }
    }
}
