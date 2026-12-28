#pragma once
#include "network/session/Session.hpp"
#include "world/actor/mob/MobDef.hpp"

#include "world/level/BlockPos.hpp"
#include <map>
#include <cstdint>
#include <entt/entity/registry.hpp>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <utility>

namespace perlin::server::actor {
    struct SpawnClock {
        struct Dungeon {
            std::string mob;
            int delay = 20;
        };
        std::map<BlockPos, Dungeon> dungeons;
        int ticks = 0;
        std::unordered_set<uint64_t> populatedChunks;
        std::unordered_map<uint64_t, std::pair<int, int>> pendingAnimals;
    };

    // The mobs that appear on their own: around players, and with new land.
    class NaturalSpawner {
    public:
        explicit NaturalSpawner(entt::registry& world) : world(&world) {}

        void spawnAroundPlayers() const;
        void tickDungeons(SpawnClock& clock) const;
        void populate(int chunkX, int chunkZ) const;

    private:
        struct Place {
            int x = 0, y = 0, z = 0;
        };
        struct Census {
            int monsters = 0, fish = 0, flyers = 0, animals = 0;
        };

        void betaPack(const std::string& category, const Place& at, bool newLand) const;
        Census census() const;
        void spawnAround(const Session& player, const Census& census, int players) const;
        void spawnMonsters(int x, int z, int surface) const;
        void pack(const std::string& category, const Place& at, bool newLand) const;
        // Whether another actor already stands in the spot.
        bool crowded(double x, double y, double z) const;
        bool fits(const MobDef& def, double x, double y, double z) const;

        entt::registry* world;
    };
}
