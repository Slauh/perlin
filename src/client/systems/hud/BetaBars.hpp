#pragma once
#include <cmath>

namespace perlin::ui {
    struct BetaBars {
        float left, right, baseline;

        explicit BetaBars(float width, float height)
            : left(std::floor(width / 2) - 91), right(left + 182), baseline(std::floor(height) - 32) {}

        float Heart(int slot) const {
            return left + slot * 8;
        }
        float Armor(int slot) const {
            return right - 9 - slot * 8;
        }
        float BubbleY() const {
            return baseline - 9;
        }
    };
}
