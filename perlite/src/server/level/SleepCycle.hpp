#pragma once

namespace perlin::server {
    class GameRules;
    class PlayerList;
    class Session;
    class Weather;
    struct WorldClock;

    // Beds. Skips the night, and the storm, once enough players have slept for five seconds.
    class SleepCycle {
    public:
        SleepCycle(const GameRules& rules, const PlayerList& players, WorldClock& clock, Weather& weather);

        void Tick();
        // Straw beds allow sleep without changing the respawn point.
        void LieDown(Session& who, int x, int y, int z, bool setSpawn);
        void WakeUp(Session& who);

    private:
        const GameRules& rules;
        const PlayerList& players;
        WorldClock& clock;
        Weather& weather;
        int ticks = 0;
    };
}
