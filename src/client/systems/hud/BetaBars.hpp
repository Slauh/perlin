#pragma once
#include <cmath>

namespace perlin::ui {
    struct BetaBars {
        float left, right, baseline;

        explicit BetaBars(float width, float height)
            : left(std::floor(width / 2) - 91), right(left + 182), baseline(std::floor(height) - 32) {}

        float SelectionX(int slot) const {
            return left - 1 + slot * 20;
        }
        float SelectionY() const {
            return baseline + 9;
        }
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
