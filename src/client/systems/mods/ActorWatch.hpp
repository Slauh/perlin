#pragma once
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace perlin::mods {
    namespace note {
        struct Attack {
            uint64_t actor = 0;
            glm::dvec3 at{0.0};
            float reach = 0;
            bool critical = false, sprinting = false;
        };
        struct Totem {
            uint64_t actor = 0;
        };
        struct Potion {
            uint64_t actor = 0;
            int id = 0, amplifier = 0, ticks = 0;
            bool added = false;
        };
        struct Block {
            glm::ivec3 cell{0};
            std::string name;
            int face = 0;
            bool placed = false;
        };
        struct Correction {
            uint64_t tick = 0;
            glm::dvec3 server{0.0}, predicted{0.0};
            bool teleport = false;
        };
        struct Knockback {
            glm::dvec3 velocity{0.0};
            bool explosion = false;
        };
    }
    using ActorNote =
        std::variant<note::Attack, note::Totem, note::Potion, note::Block, note::Correction, note::Knockback>;

    // Where the game tells plugins what happens to actors. Only the main thread uses it, and nothing is
    // kept while no plugin listens.
    class ActorWatch {
    public:
        struct Hit {
            uint64_t actor = 0, attacker = 0;
            bool own = false, critical = false;
        };

        static ActorWatch& Get() {
            static ActorWatch watch;
            return watch;
        }

        template <class Note> void Want(bool on) {
            const uint32_t bit = Bit<Note>();
            wanted = on ? wanted | bit : wanted & ~bit;
        }
        template <class Note> bool Wants() const {
            return (wanted & Bit<Note>()) != 0;
        }
        template <class Note> void Add(Note note) {
            constexpr size_t kMost = 4096;
            if (Wants<Note>() && notes.size() < kMost)
                notes.push_back(std::move(note));
        }
        std::vector<ActorNote> Take() {
            return std::exchange(notes, {});
        }

        // Asks the plugins whether a hit stays without flash and jolt.
        void AskAboutHurt(std::function<bool(const Hit&)> ask) {
            askHurt = std::move(ask);
        }
        bool WatchesHurt() const {
            return static_cast<bool>(askHurt);
        }
        // Zero stands for the local player.
        bool HidesHurt(uint64_t actor) {
            if (!askHurt || asking)
                return false;
            Hit hit{actor, std::exchange(attacker, 0)};
            constexpr auto kAnswered = std::chrono::milliseconds(1000);
            if (hit.attacker == 0 && actor != 0 && lastAttack.actor == actor &&
                std::chrono::steady_clock::now() - lastAttackAt < kAnswered) {
                hit.own = true;
                hit.critical = lastAttack.critical;
            }
            asking = true;
            const bool hidden = askHurt(hit);
            asking = false;
            return hidden;
        }
        // For a hit that a plugin shows itself.
        template <class Show> void WithoutAsking(Show&& show) {
            const bool before = std::exchange(asking, true);
            show();
            asking = before;
        }
        // The server named the attacker of the hit that follows.
        void NameAttacker(uint64_t runtimeId) {
            if (askHurt)
                attacker = runtimeId;
        }

        void Attacked(const note::Attack& attack) {
            if (askHurt) {
                lastAttack = attack;
                lastAttackAt = std::chrono::steady_clock::now();
            }
            Add(attack);
        }
        const note::Attack& LastAttack() const {
            return lastAttack;
        }

        struct Past {
            std::chrono::steady_clock::time_point at;
            glm::dvec3 pos{0.0};
            float yaw = 0;
            bool onGround = false;
        };
        static constexpr size_t kPastKept = 100;

        void RecordMoves(bool on) {
            recordsMoves = on;
            if (!on)
                past.clear();
        }
        bool RecordsMoves() const {
            return recordsMoves;
        }
        void Moved(uint64_t actor, const glm::dvec3& pos, float yaw, bool onGround) {
            if (!recordsMoves)
                return;
            auto& kept = past[actor];
            kept.push_front({std::chrono::steady_clock::now(), pos, yaw, onGround});
            if (kept.size() > kPastKept)
                kept.pop_back();
        }
        const std::deque<Past>* PastOf(uint64_t actor) const {
            const auto it = past.find(actor);
            return it == past.end() ? nullptr : &it->second;
        }
        template <class Gone> void DropPast(Gone&& gone) {
            std::erase_if(past, [&](const auto& entry) {
                return gone(entry.first);
            });
        }

        // The effects of other actors. The game itself keeps only those that change a swing.
        void EffectSent(uint64_t actor, int id, int amplifier, int ticks, bool added) {
            Add(note::Potion{actor, id, amplifier, ticks, added});
        }

        void Forget() {
            notes.clear();
            past.clear();
            lastAttack = {};
            attacker = 0;
        }

    private:
        template <class Note> static constexpr uint32_t Bit() {
            return 1u << ActorNote(std::in_place_type<Note>).index();
        }

        uint32_t wanted = 0;
        std::vector<ActorNote> notes;
        std::function<bool(const Hit&)> askHurt;
        bool asking = false;
        uint64_t attacker = 0;
        note::Attack lastAttack;
        bool recordsMoves = false;
        std::unordered_map<uint64_t, std::deque<Past>> past;
        std::chrono::steady_clock::time_point lastAttackAt{};
    };
}
