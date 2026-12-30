#pragma once
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace perlin::entity {
    struct Entity;

    // What plugins leave out of a frame, and what the renderer did with the rest.
    struct PluginCull {
        enum class Actor : uint8_t { Draw, Hide, HideModel };
        // HideModel keeps the name tag. Empty when no plugin hides an actor.
        std::function<Actor(const Entity&)> actor;
        // By block position. Empty when no plugin hides a block entity.
        std::function<bool(const glm::ivec3&)> blockEntity;
        // Parts that no plugin turned off.
        bool armor = true, signText = true;
        // Negative keeps the range of the game.
        float nameTagRange = -1.0f;
        // Measures posed models for the bounds instead of guessing them from the hit box.
        bool measure = false;

        struct ActorRecord {
            uint64_t id = 0;
            std::string type;
            glm::dvec3 lo{0.0}, hi{0.0};
            bool player = false, self = false, drawn = false, hidden = false;
        };
        struct BlockRecord {
            glm::ivec3 cell{0};
            glm::dvec3 lo{0.0}, hi{0.0};
            bool drawn = false, hidden = false;
        };
        // The entries stay allocated between frames; only the first `actorCount` belong to this one.
        std::vector<ActorRecord> actors;
        size_t actorCount = 0;
        std::vector<BlockRecord> blocks;

        ActorRecord& NextActor() {
            if (actorCount == actors.size())
                actors.emplace_back();
            return actors[actorCount++];
        }
    };
}
