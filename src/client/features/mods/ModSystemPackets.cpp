#include "client/features/mods/ModSystemState.hpp"
#include "client/features/mods/PacketFields.hpp"

namespace perlin::mods {
    namespace {
        using abi::Op;
        using abi::Status;
        constexpr size_t kMaxBody = 8u << 20, kMaxGivenFields = 100000;

        // Names the version that the connection speaks.
        const GameSession* Connection(const ModHost& host) {
            return host.modLive && host.modLive->gameEdition() == SessionEdition::Bedrock ? host.modLive
                                                                                          : nullptr;
        }

        bool Direction(abi::PacketDirection direction) {
            return direction == abi::PacketDirection::Incoming || direction == abi::PacketDirection::Outgoing;
        }
    }

    void SetupSystemPackets(ModHost& host) {
        host.scope.Register(Op::PacketDecode, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::PacketDecodeRequest>();
            if (!NoArguments(r) || !Direction(q.direction) || q.body.size() > kMaxBody)
                return Status::BadArguments;
            const auto* connection = Connection(host);
            if (!connection)
                return Status::Unavailable;
            if (!packets::Known(q.id))
                return Status::NotFound;
            const net::context::ScopedSettings codec(connection->Connection().codec.load());
            auto fields = packets::Decode(q.id, q.body);
            if (!fields)
                return Status::Failed;
            w.write(abi::PacketDecodeResponse{proto::PacketName(q.id), std::move(*fields)});
            return Status::Ok;
        });

        host.scope.Register(Op::PacketEncode, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::PacketEncodeRequest>();
            if (!NoArguments(r) || !Direction(q.direction) || q.fields.size() > kMaxGivenFields)
                return Status::BadArguments;
            const auto* connection = Connection(host);
            if (!connection)
                return Status::Unavailable;
            const auto id = packets::IdOf(q.name);
            if (!id)
                return Status::NotFound;
            const net::context::ScopedSettings codec(connection->Connection().codec.load());
            auto body = packets::Encode(*id, q.fields);
            if (!body)
                return Status::BadArguments;
            w.write(abi::PacketEncodeResponse{body->id, std::move(body->bytes)});
            return Status::Ok;
        });

        host.scope.Register(Op::PacketFieldsSet, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto q = r.read<abi::PacketFieldsSetRequest>();
            if (!NoArguments(r) || !Direction(q.direction) || q.body.size() > kMaxBody ||
                q.fields.size() > kMaxGivenFields)
                return Status::BadArguments;
            const auto* connection = Connection(host);
            if (!connection)
                return Status::Unavailable;
            if (!packets::Known(q.id))
                return Status::NotFound;
            const net::context::ScopedSettings codec(connection->Connection().codec.load());
            bool readable = false;
            auto body = packets::Edit(q.id, q.body, q.fields, readable);
            // Something that nobody asked to change would change too.
            if (!readable)
                return Status::Failed;
            if (!body)
                return Status::BadArguments;
            w.write(abi::PacketFieldsSetResponse{std::move(*body)});
            return Status::Ok;
        });
    }
}
