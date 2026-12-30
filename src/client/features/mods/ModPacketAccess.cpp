#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/PacketFields.hpp"
#include "client/features/mods/PacketRules.hpp"

#include <bitset>
#include <thread>

namespace perlin::mods {
    struct PacketAccess {
        using Packet = PacketRules::Packet;
        struct Interest {
            std::bitset<PacketRules::kPacketIds> ids[2]; // incoming, outgoing
        };
        // The event a plugin is handling right now. Only it can change this packet.
        struct Current {
            uint64_t token = 0;
            std::string owner;
            bool outgoing = false;
            std::optional<Packet> replacement;
            std::vector<Packet> before, after;
        };

        explicit PacketAccess(ModManager& mods) : manager(mods) {}

        ModManager& manager;
        std::mutex mutex;
        std::thread::id pumpThread;
        GameSession* session = nullptr;
        PacketRules rules;
        std::vector<Packet> released; // of plugins that stopped
        std::map<std::string, Interest> interests;
        Current current;
        uint64_t nextToken = 1, sequence = 0;

        static bool Deliver(GameSession& game, const Packet& packet) {
            return packet.outgoing ? game.SendRaw(packet.id, packet.body)
                                   : game.InjectModPacket(packet.id, packet.body);
        }
        static bool Deliver(GameSession& game, const std::vector<Packet>& packets) {
            bool ok = true;
            for (const Packet& packet : packets)
                ok &= Deliver(game, packet);
            return ok;
        }

        bool Filter(GameSession& game, uint32_t id, bool outgoing, std::span<const uint8_t> body);
        bool Ask(GameSession& game, const std::string& plugin, Packet& packet, std::vector<Packet>& before,
                 std::vector<Packet>& after);
    };

    // False when the plugin cancelled the packet.
    bool PacketAccess::Ask(GameSession& game, const std::string& plugin, Packet& packet,
                           std::vector<Packet>& before, std::vector<Packet>& after) {
        abi::EventPacketIntercept event;
        {
            std::lock_guard lock(mutex);
            event.token = nextToken++;
            event.sequence = ++sequence;
            current = {event.token, plugin, packet.outgoing, {}, {}, {}};
        }
        event.direction = packet.outgoing ? abi::PacketDirection::Outgoing : abi::PacketDirection::Incoming;
        event.id = packet.id;
        if (game.gameEdition() == SessionEdition::Bedrock)
            event.name = proto::PacketName(packet.id);
        event.body = packet.body;
        abi::Writer payload;
        payload.write(event);
        const bool cancelled = manager.DispatchToCancellable(plugin, abi::Event::PacketIntercept, payload);
        std::lock_guard lock(mutex);
        std::ranges::move(current.before, std::back_inserter(before));
        // What a later plugin puts after the packet is closer to it.
        after.insert(after.begin(), std::make_move_iterator(current.after.begin()),
                     std::make_move_iterator(current.after.end()));
        if (current.replacement)
            packet = std::move(*current.replacement);
        current = {};
        return !cancelled;
    }

    bool PacketAccess::Filter(GameSession& game, uint32_t id, bool outgoing, std::span<const uint8_t> body) {
        if (id >= PacketRules::kPacketIds)
            return false;
        std::vector<std::string> asked;
        {
            std::lock_guard lock(mutex);
            if (session != &game)
                return false;
            // Plugins run on the thread that pumps them, and not while one of them is being asked.
            if (std::this_thread::get_id() == pumpThread && !current.token)
                for (const auto& [plugin, interest] : interests)
                    if (interest.ids[outgoing].test(id))
                        asked.push_back(plugin);
            if (asked.empty() && !rules.Concerns(id, outgoing))
                return false;
        }
        Packet packet{id, outgoing, {body.begin(), body.end()}};
        std::vector<Packet> before, after;
        bool keep = true;
        for (const std::string& plugin : asked)
            if (!Ask(game, plugin, packet, before, after)) {
                keep = false;
                break;
            }
        std::vector<Packet> now;
        if (keep) {
            std::lock_guard lock(mutex);
            if (auto changed = rules.Apply(packet, PacketRules::Clock::now()))
                now = std::move(*changed);
            else if (before.empty() && after.empty() && packet.id == id &&
                     std::ranges::equal(packet.body, body))
                return false;
            else
                now.push_back(std::move(packet));
        }
        Deliver(game, before);
        Deliver(game, now);
        Deliver(game, after);
        return true;
    }
}

namespace perlin {
    void ModHost::PumpModPackets(GameSession* live) {
        if (!modPackets)
            return;
        auto& access = *modPackets;
        std::vector<mods::PacketAccess::Packet> due;
        std::vector<mods::PacketRules::Hit> hits;
        bool wanted = false;
        {
            std::lock_guard lock(access.mutex);
            access.pumpThread = std::this_thread::get_id();
            if (access.session != live) {
                access.rules.DropHeld();
                access.released.clear();
            }
            access.session = live;
            due = std::exchange(access.released, {});
            std::ranges::move(access.rules.Due(mods::PacketRules::Clock::now()), std::back_inserter(due));
            hits = access.rules.TakeHits();
            wanted = !access.rules.Empty() || !access.interests.empty();
        }
        if (live && live->Connection().InGame() && !live->Observers().replayMode) {
            auto& observers = live->Observers();
            if (wanted != observers.filterActive.load(std::memory_order_acquire)) {
                if (wanted)
                    observers.SetFilter([weak = std::weak_ptr(modPackets),
                                         live](uint32_t id, bool outgoing, std::span<const uint8_t> body) {
                        const auto held = weak.lock();
                        return held && held->Filter(*live, id, outgoing, body);
                    });
                else
                    observers.SetFilter({});
            }
            mods::PacketAccess::Deliver(*live, due);
        }
        for (const auto& hit : hits) {
            abi::Writer payload;
            payload.write(hit.event);
            deps.manager.DispatchTo(hit.owner, abi::Event::PacketRuleHit, payload);
        }
    }

    void ModHost::DropModPackets(const std::string& plugin) {
        if (!modPackets)
            return;
        std::lock_guard lock(modPackets->mutex);
        std::ranges::move(modPackets->rules.Remove(plugin, {}), std::back_inserter(modPackets->released));
        modPackets->interests.erase(plugin);
    }

    void ModHost::SetupModPackets() {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;
        using mods::PacketAccess;
        using mods::PacketRules;
        modPackets = std::make_shared<PacketAccess>(deps.manager);
        const auto online = [this] {
            return modLive && modLive->Connection().InGame() && !modLive->Observers().replayMode;
        };

        scope.Register(Op::PacketInterceptSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::PacketInterceptSetRequest>();
            if (!r.Ok() || in.incoming.size() > 1024 || in.outgoing.size() > 1024)
                return Status::BadArguments;
            PacketAccess::Interest interest;
            for (const auto* ids : {&in.incoming, &in.outgoing})
                for (const uint32_t id : *ids) {
                    if (id >= PacketRules::kPacketIds)
                        return Status::BadArguments;
                    interest.ids[ids == &in.outgoing].set(id);
                }
            std::lock_guard lock(modPackets->mutex);
            if (in.incoming.empty() && in.outgoing.empty())
                modPackets->interests.erase(ctx.plugin);
            else
                modPackets->interests[ctx.plugin] = interest;
            return Status::Ok;
        });

        scope.Register(Op::PacketInterceptReplace, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::PacketInterceptReplaceRequest>();
            if (!r.Ok() || !in.token || in.id >= PacketRules::kPacketIds ||
                in.body.size() > PacketRules::kMaxBody)
                return Status::BadArguments;
            std::lock_guard lock(modPackets->mutex);
            auto& current = modPackets->current;
            if (current.token != in.token || current.owner != ctx.plugin)
                return Status::Failed;
            current.replacement = {in.id, current.outgoing, std::move(in.body)};
            return Status::Ok;
        });

        scope.Register(Op::PacketInterceptAppend, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::PacketInterceptAppendRequest>();
            if (!r.Ok() || !in.token || in.id >= PacketRules::kPacketIds ||
                in.body.size() > PacketRules::kMaxBody)
                return Status::BadArguments;
            std::lock_guard lock(modPackets->mutex);
            auto& current = modPackets->current;
            if (current.token != in.token || current.owner != ctx.plugin ||
                current.before.size() + current.after.size() >= 64)
                return Status::Failed;
            (in.before ? current.before : current.after)
                .push_back({in.id, current.outgoing, std::move(in.body)});
            return Status::Ok;
        });

        scope.Register(Op::PacketRuleSet, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::PacketRuleSetRequest>();
            if (!r.Ok() || !PacketRules::Valid(in.rule))
                return Status::BadArguments;
            std::lock_guard lock(modPackets->mutex);
            return modPackets->rules.Set(ctx.plugin, std::move(in.rule), PacketRules::Clock::now())
                       ? Status::Ok
                       : Status::Failed;
        });

        scope.Register(Op::PacketRuleRemove, [this, online](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::PacketRuleRemoveRequest>();
            if (!r.Ok())
                return Status::BadArguments;
            std::vector<PacketAccess::Packet> held;
            {
                std::lock_guard lock(modPackets->mutex);
                held = modPackets->rules.Remove(ctx.plugin, in.id);
            }
            if (in.flush && online())
                PacketAccess::Deliver(*modLive, held);
            return Status::Ok;
        });

        scope.Register(Op::PacketRuleList, [this](CallContext& ctx, abi::Reader&, abi::Writer& w) {
            std::lock_guard lock(modPackets->mutex);
            w.write(abi::PacketRuleListResponse{modPackets->rules.States(ctx.plugin)});
            return Status::Ok;
        });

        scope.Register(Op::PacketHeldList, [this](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::PacketHeldListRequest>();
            if (!r.Ok())
                return Status::BadArguments;
            std::lock_guard lock(modPackets->mutex);
            w.write(abi::PacketHeldListResponse{
                modPackets->rules.List(ctx.plugin, in.rule, in.limit, PacketRules::Clock::now())});
            return Status::Ok;
        });

        scope.Register(Op::PacketHeldRead, [this](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::PacketHeldReadRequest>();
            if (!r.Ok())
                return Status::BadArguments;
            std::lock_guard lock(modPackets->mutex);
            const auto* packet = modPackets->rules.Read(ctx.plugin, in.token);
            if (!packet)
                return Status::Failed;
            w.write(abi::PacketHeldReadResponse{packet->id, packet->body});
            return Status::Ok;
        });

        scope.Register(Op::PacketHeldReplace, [this](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            auto in = r.read<abi::PacketHeldReplaceRequest>();
            if (!r.Ok() || in.id >= PacketRules::kPacketIds || in.body.size() > PacketRules::kMaxBody)
                return Status::BadArguments;
            std::lock_guard lock(modPackets->mutex);
            return modPackets->rules.Replace(ctx.plugin, in.token, in.id, std::move(in.body))
                       ? Status::Ok
                       : Status::Failed;
        });

        scope.Register(Op::PacketHeldRelease, [this, online](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::PacketHeldReleaseRequest>();
            if (!r.Ok() || in.tokens.size() > PacketRules::kMaxHeld)
                return Status::BadArguments;
            if (!online())
                return Status::Unavailable;
            std::vector<PacketAccess::Packet> taken;
            {
                std::lock_guard lock(modPackets->mutex);
                for (const uint64_t token : in.tokens)
                    if (auto packet = modPackets->rules.Take(ctx.plugin, token))
                        taken.push_back(std::move(*packet));
            }
            const bool sent = !in.deliver || PacketAccess::Deliver(*modLive, taken);
            return sent && taken.size() == in.tokens.size() ? Status::Ok : Status::Failed;
        });

        scope.Register(Op::PacketHeldFlush, [this, online](CallContext& ctx, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::PacketHeldFlushRequest>();
            if (!r.Ok())
                return Status::BadArguments;
            if (!online())
                return Status::Unavailable;
            std::vector<PacketAccess::Packet> taken;
            {
                std::lock_guard lock(modPackets->mutex);
                for (const auto& entry :
                     modPackets->rules.List(ctx.plugin, in.rule, in.count, PacketRules::Clock::now()))
                    if (auto packet = modPackets->rules.Take(ctx.plugin, entry.token))
                        taken.push_back(std::move(*packet));
            }
            if (in.deliver)
                PacketAccess::Deliver(*modLive, taken);
            w.write(abi::PacketHeldFlushResponse{static_cast<uint32_t>(taken.size())});
            return Status::Ok;
        });

        scope.Register(Op::PacketTypes, [this](CallContext&, abi::Reader&, abi::Writer& w) {
            // The Java protocols have no table of names.
            if (!modLive || modLive->gameEdition() != SessionEdition::Bedrock)
                return Status::Unavailable;
            abi::PacketTypesResponse out;
            for (uint32_t id = 1; id < PacketRules::kPacketIds; ++id) {
                const std::string name = proto::PacketName(id);
                if (name == "unknown")
                    continue;
                const bool known = mods::packets::Known(id);
                for (const auto direction : {abi::PacketDirection::Incoming, abi::PacketDirection::Outgoing})
                    out.types.push_back({id, name, direction, known, known});
            }
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::PacketSendMany, [this, online](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::PacketSendManyRequest>();
            if (!r.Ok() || in.packets.size() > 256)
                return Status::BadArguments;
            const bool control = ctx.permissions & static_cast<uint32_t>(abi::Permission::Control);
            for (const auto& packet : in.packets) {
                if (packet.id >= PacketRules::kPacketIds || packet.body.size() > (8u << 20))
                    return Status::BadArguments;
                if (!packet.outgoing && !control)
                    return Status::Denied;
            }
            if (!online())
                return Status::Unavailable;
            bool ok = true;
            for (const auto& packet : in.packets)
                ok &= PacketAccess::Deliver(*modLive, {packet.id, packet.outgoing, packet.body});
            return ok ? Status::Ok : Status::Failed;
        });
    }
}
