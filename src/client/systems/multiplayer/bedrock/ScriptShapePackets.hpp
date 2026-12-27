#pragma once
#include "client/systems/multiplayer/session/ScriptShapes.hpp"
#include "protocol/Packets.hpp"

namespace perlin::bedrock {
    void ApplyScriptShapes(entity::ScriptShapes& shapes, const proto::ServerScriptDebugDrawerPacket& packet,
                           entity::ScriptShapes::Clock::time_point now);
}
