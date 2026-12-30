#pragma once
#include "plugin/ApiTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace perlin::server {
    class ActorWorlds;
    class LevelBlocks;
    class PlayerList;

    // Projectiles that plugins let fly. They have no model: players see their trail of particles.
    // Speed is in blocks for each tick, gravity is what the fall gains in a tick.
    class CustomProjectiles {
    public:
        static constexpr size_t kMostOfOne = 128, kMost = 512;
        static constexpr float kWidest = 2.0f;

        using Hit = std::function<void(const abi::EventProjectileHit&)>;

        CustomProjectiles(const LevelBlocks& blocks, ActorWorlds& actors, const PlayerList& players)
            : blocks(blocks), actors(actors), players(players) {}

        // Flies where its owner is, or in the overworld without one.
        api::Result<uint64_t> Spawn(const std::string& plugin, const abi::CustomProjectile& projectile);
        // Only the plugin that spawned it may remove it.
        bool Remove(const std::string& plugin, uint64_t id);
        void Drop(const std::string& plugin);
        void Clear() {
            flying.clear();
        }
        size_t Count() const {
            return flying.size();
        }
        // Moves all of them, then tells what they hit.
        void Tick(const Hit& hit);

    private:
        struct Flying {
            uint64_t id = 0;
            std::string plugin;
            int dimension = 0;
            abi::CustomProjectile body;
            int ticks = 0; // until it is gone
        };
        // False when it is gone.
        bool Move(Flying& p, std::vector<abi::EventProjectileHit>& hits);
        void Trail(const Flying& p) const;

        const LevelBlocks& blocks;
        ActorWorlds& actors;
        const PlayerList& players;
        std::vector<Flying> flying;
        uint64_t nextId = 1;
    };
}
