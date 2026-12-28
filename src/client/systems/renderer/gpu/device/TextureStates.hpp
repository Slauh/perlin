#pragma once

#include <conduit/device.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>

namespace perlin::gpu {
    // A prime slot count distributes sequential and strided handles. Compare
    // complete keys to keep generations and collisions independent.
    class TextureStates {
        struct Entry {
            uint32_t key = 0;
            conduit::state value = conduit::state::undefined;
        };
        static constexpr std::size_t kSlots = 4093;
        std::array<Entry, kSlots> slots{};
        std::unordered_map<uint32_t, conduit::state> overflow;

    public:
        std::optional<conduit::state> Find(uint32_t key) const {
            const auto& slot = slots[key % kSlots];
            if (key && slot.key == key)
                return slot.value;
            if (const auto it = overflow.find(key); it != overflow.end())
                return it->second;
            return std::nullopt;
        }
        conduit::state& Track(uint32_t key) {
            auto& slot = slots[key % kSlots];
            if (key && slot.key == key)
                return slot.value;
            if (key && !slot.key) {
                // A colliding handle may outlive the one in the direct slot.
                if (!overflow.empty()) {
                    if (const auto it = overflow.find(key); it != overflow.end())
                        return it->second;
                }
                slot = {key, conduit::state::undefined};
                return slot.value;
            }
            return overflow.try_emplace(key, conduit::state::undefined).first->second;
        }
        void Erase(uint32_t key) {
            auto& slot = slots[key % kSlots];
            if (key && slot.key == key)
                slot = {};
            else
                overflow.erase(key);
        }
        void Clear() {
            slots.fill({});
            overflow.clear();
        }
    };
}
