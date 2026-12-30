#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace perlin::server {
    // Each slot holds the signal in bit zero and whether it has settled in bit one.
    class RepeaterLine {
    public:
        explicit RepeaterLine(bool on) : last(on) {
            slots.fill(static_cast<uint8_t>(2 + on));
        }
        // A side lock discards pulses still travelling toward the output.
        void Lock() {
            slots.fill(slots.front());
        }
        bool Advance(bool input, int delay) {
            const int d = std::clamp(delay, 1, 4) - 1;
            if (input == last)
                flips = 0;
            else {
                if (flips == 0)
                    alternate = input;
                flips = std::min(flips + 1, 5);
                last = input;
            }
            for (int i = 0; i < d; ++i)
                slots[i] = slots[i + 1];
            std::fill(slots.begin() + d, slots.end(), uint8_t(input));
            if (d > 0) {
                const auto head = slots[0];
                if (flips > d && (!last || flips != 2)) {
                    if (head < 2) {
                        std::fill_n(slots.begin(), d + 1, static_cast<uint8_t>(2 + alternate));
                        alternate = !alternate;
                    }
                } else if (head >= 2) {
                    if (slots[1] == head - 2)
                        slots[1] = head;
                } else {
                    const bool off = std::all_of(slots.begin(), slots.begin() + d + 1, [](auto value) {
                        return value == 0;
                    });
                    std::fill_n(slots.begin(), d + 1, uint8_t(off ? 2 : 3));
                }
            }
            return (slots[0] & 1) != 0;
        }
        bool Settled(bool input) const {
            return flips == 0 && std::ranges::all_of(slots, [input](auto bit) {
                       return (bit & 1) == int(input);
                   });
        }

    private:
        std::array<uint8_t, 4> slots{};
        int flips = 0;
        bool last, alternate = false;
    };
}
