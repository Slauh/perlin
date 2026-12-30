#include "client/features/mods/ModSystemState.hpp"

#include <cmath>

namespace perlin::mods {
    namespace {
        using abi::Op;
        using abi::Status;

        constexpr uint32_t kFirstPlayerLight = 0x000040; // what SDL shows on the first gamepad

        // The application owns the devices.
        template <class Request> Status Tell(ModHost& host, Op op, const Request& request) {
            if (!host.deps.applicationOp)
                return Status::Unavailable;
            abi::Writer in, out;
            in.write(request);
            abi::Reader r(in.Data(), in.Size());
            return host.deps.applicationOp(op, r, out);
        }

        void Forward(ModHost& host, Op op) {
            host.scope.Register(op, [&host, op](CallContext&, abi::Reader& r, abi::Writer& w) {
                return host.deps.applicationOp ? host.deps.applicationOp(op, r, w) : Status::Unavailable;
            });
        }

        void ShowField(ModHost& host) {
            const auto& fields = host.systemArea->fields;
            abi::KeyboardShowRequest q{};
            if (!fields.empty()) {
                const auto& field = fields.begin()->second;
                q = {true, field.x, field.y, field.width, field.height};
            }
            Tell(host, Op::KeyboardShow, q);
        }

        bool Grabs(const ModHost& host, const std::string& plugin) {
            return host.deps.manager.GrabsKeyboard() &&
                   std::ranges::contains(host.deps.manager.GrabbingPlugins(), plugin);
        }
    }

    namespace {
        void ReportMedia(ModHost& host) {
            auto& state = *host.systemArea;
            if (!host.deps.applicationOp || !host.deps.manager.Wants(abi::Event::MediaChanged)) {
                state.media.reset();
                return;
            }
            const auto now = ModHost::Clock::now();
            if (now < state.nextMedia)
                return;
            state.nextMedia = now + std::chrono::milliseconds(250);
            // Only for those that may know what the player listens to.
            std::vector<std::string> plugins;
            for (const auto& plugin : host.deps.manager.List())
                if (plugin.enabled && host.deps.manager.HasPermission(plugin.name, abi::Permission::Control))
                    plugins.push_back(plugin.name);
            if (plugins.empty())
                return;
            abi::Writer in, out;
            abi::Reader nothing(in.Data(), 0);
            if (host.deps.applicationOp(Op::MediaStateGet, nothing, out) != Status::Ok)
                return;
            abi::Reader r(out.Data(), out.Size());
            auto media = r.read<abi::MediaState>();
            const auto same = [](const abi::MediaState& a, const abi::MediaState& b) {
                return a.available == b.available && a.player == b.player && a.title == b.title &&
                       a.artist == b.artist && a.album == b.album && a.playing == b.playing &&
                       a.durationMs == b.durationMs && a.hasCover == b.hasCover;
            };
            const bool first = !state.media;
            const bool changed = !first && !same(*state.media, media);
            state.media = media;
            if (!changed)
                return;
            abi::Writer payload;
            payload.write(media);
            for (const std::string& plugin : plugins)
                host.deps.manager.DispatchTo(plugin, abi::Event::MediaChanged, payload);
        }
    }

    void SetupSystemDevices(ModHost& host) {
        for (const Op op :
             {Op::GamepadList, Op::MotionSensorGet, Op::TouchPointsGet, Op::KeyboardStateGet, Op::PointerMove,
              Op::ServerListGet, Op::ServerListSet, Op::SystemInfoGet, Op::MediaStateGet, Op::MediaCoverGet,
              Op::MediaControl, Op::NotificationShow, Op::NarratorSay})
            Forward(host, op);

        host.scope.Register(Op::GamepadRumble, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::GamepadRumbleRequest>();
            if (!NoArguments(r))
                return Status::BadArguments;
            const Status status = Tell(host, Op::GamepadRumble, q);
            std::lock_guard lock(host.systemArea->mutex);
            if (status == Status::Ok)
                host.systemArea->rumbling[q.index] = ctx.plugin;
            return status;
        });

        host.scope.Register(Op::GamepadLight, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::GamepadLightRequest>();
            if (!NoArguments(r))
                return Status::BadArguments;
            const Status status = Tell(host, Op::GamepadLight, q);
            std::lock_guard lock(host.systemArea->mutex);
            if (status == Status::Ok)
                host.systemArea->lit[q.index] = ctx.plugin;
            return status;
        });

        host.scope.Register(Op::KeyboardShow, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::KeyboardShowRequest>();
            if (!NoArguments(r) || !std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.width) ||
                !std::isfinite(q.height) || q.width < 0 || q.height < 0)
                return Status::BadArguments;
            // The text comes as the input of a grabbed keyboard, there is no other way for it.
            if (q.show && !Grabs(host, ctx.plugin))
                return Status::Unavailable;
            std::lock_guard lock(host.systemArea->mutex);
            if (q.show)
                host.systemArea->fields[ctx.plugin] = {q.x, q.y, q.width, q.height};
            else if (!host.systemArea->fields.erase(ctx.plugin))
                return Status::Ok;
            ShowField(host);
            return Status::Ok;
        });

        host.scope.Register(Op::CursorSet, [&host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto q = r.read<abi::CursorSetRequest>();
            if (!NoArguments(r))
                return Status::BadArguments;
            auto& pointer = host.systemArea->pointer;
            std::lock_guard lock(host.systemArea->mutex);
            // Only whoever changed the pointer can give it back.
            if (q.shape.empty() && (!pointer || pointer->plugin != ctx.plugin))
                return Status::Ok;
            const Status status = Tell(host, Op::CursorSet, q);
            if (status != Status::Ok)
                return status == Status::NotFound ? Status::BadArguments : status;
            if (q.shape.empty())
                pointer.reset();
            else
                pointer = {ctx.plugin, q.shape, q.visible};
            return Status::Ok;
        });
    }

    void PumpSystemDevices(ModHost& host) {
        auto& state = *host.systemArea;
        ReportMedia(host);
        std::lock_guard lock(state.mutex);
        if (state.fields.empty())
            return;
        // A field without the keyboard gets no text any more.
        if (std::erase_if(state.fields, [&](const auto& entry) {
                return !Grabs(host, entry.first);
            }))
            ShowField(host);
    }

    void DropSystemDevices(ModHost& host, const std::string& plugin) {
        auto& state = *host.systemArea;
        std::lock_guard lock(state.mutex);
        if (state.fields.erase(plugin))
            ShowField(host);
        if (state.pointer && state.pointer->plugin == plugin) {
            state.pointer.reset();
            Tell(host, Op::CursorSet, abi::CursorSetRequest{{}, true});
        }
        std::erase_if(state.rumbling, [&](const auto& entry) {
            if (entry.second != plugin)
                return false;
            Tell(host, Op::GamepadRumble, abi::GamepadRumbleRequest{entry.first, 0, 0, 0});
            return true;
        });
        std::erase_if(state.lit, [&](const auto& entry) {
            if (entry.second != plugin)
                return false;
            Tell(host, Op::GamepadLight, abi::GamepadLightRequest{entry.first, kFirstPlayerLight});
            return true;
        });
    }
}
