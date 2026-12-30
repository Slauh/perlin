#pragma once
#include "client/systems/multiplayer/session/Views.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace perlin::session {
    // The stacks that actors hold and wear, with their raw tags. Only plugins read them, so nothing is
    // kept until one is there.
    class ActorItems {
    public:
        enum Slot { MainHand, OffHand, Head, Chest, Legs, Feet, Dropped, kSlots };
        struct Stack {
            ItemStackInfo item;
            std::vector<uint8_t> tag;
        };

        static std::atomic<bool>& Keep() {
            static std::atomic<bool> keep{false};
            return keep;
        }
        void Set(uint64_t actor, int slot, ItemStackInfo item, std::vector<uint8_t> tag) {
            if (slot < 0 || slot >= kSlots)
                return;
            if (item.Empty() && !actors.contains(actor))
                return;
            actors[actor][static_cast<size_t>(slot)] = {std::move(item), std::move(tag)};
        }
        const Stack* Find(uint64_t actor, int slot) const {
            const auto it = actors.find(actor);
            return it == actors.end() || slot < 0 || slot >= kSlots ? nullptr
                                                                    : &it->second[static_cast<size_t>(slot)];
        }
        template <class Fn> void Prune(Fn&& alive) {
            std::erase_if(actors, [&](const auto& entry) {
                return !alive(entry.first);
            });
        }
        size_t Size() const {
            return actors.size();
        }

    private:
        std::unordered_map<uint64_t, std::array<Stack, kSlots>> actors;
    };
}
