#include "server/commands/LocateSearch.hpp"

#include "util/Log.hpp"
#include "network/session/Session.hpp"
#include "server/player/PlayerList.hpp"

namespace perlin::server {
    void LocateSearch::Start(uint64_t player, Job job) {
        if (cancelled || Running(player))
            return;
        threads.try_emplace(player, [this, player, job = std::move(job)] {
            std::string answer;
            try {
                answer = job(cancelled);
            } catch (const std::exception& e) {
                Log("perlite", "Locate failed: {}", e.what());
                answer = "§cSearch failed while generating terrain";
            }
            const std::lock_guard lock(mutex);
            answers.emplace_back(player, std::move(answer));
        });
    }

    void LocateSearch::SendAnswers(const PlayerList& players) {
        std::vector<std::pair<uint64_t, std::string>> done;
        {
            const std::lock_guard lock(mutex);
            done.swap(answers);
        }
        for (const auto& [player, answer] : done) {
            auto worker = threads.extract(player);
            if (worker.empty())
                continue;
            worker.mapped().join();
            if (player == 0)
                Log("perlite", "{}", answer);
            else if (Session* s = players.InWorld(player))
                s->SendRaw(answer);
        }
    }

    void LocateSearch::Stop() {
        cancelled = true;
        for (auto& [player, t] : threads)
            t.join();
        threads.clear();
    }
}
