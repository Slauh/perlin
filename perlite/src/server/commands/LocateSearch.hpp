#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace perlin::server {
    class PlayerList;

    // The searches of /locate. They run on their own threads and answer when they are done.
    class LocateSearch {
    public:
        // Gives the answer; stops early when the flag is set.
        using Job = std::function<std::string(const std::atomic<bool>& cancelled)>;

        ~LocateSearch() {
            Stop();
        }
        bool Running(uint64_t player) const {
            return threads.contains(player);
        }
        void Start(uint64_t player, Job job);
        void SendAnswers(const PlayerList& players);
        void Stop();

    private:
        std::map<uint64_t, std::thread> threads; // 0 is the console
        std::atomic<bool> cancelled{false};
        std::mutex mutex;
        std::vector<std::pair<uint64_t, std::string>> answers;
    };
}
