#pragma once
#include <algorithm>
#include <cmath>

namespace perlin::entity {
    // How a mod makes dropped items lie, spin and wobble.
    struct ItemPhysics {
        float spinSpeed = 8.0f;
        float motionInfluence = 1.0f;
        float airDrag = 3.0f;
        float wobble = 0.35f;
        float yOffset = 0.0f;
    };

    // Factors on how dropped items turn and how big they are, and how high they hop on landing.
    struct ItemTune {
        float speed = 1.0f, scale = 1.0f, bounce = 0.0f;
    };

    // The turn of one dropped item. It adds up, so a change of speed never makes the item jump.
    struct ItemTumble {
        float spin = 0; // radians
        float sway = 0; // degrees
        double at = -1;

        void advance(const ItemPhysics& physics, float speed, bool airborne, double time) {
            constexpr float kStill = 0.01f, kWidestSway = 25.0f, kSettleSeconds = 0.12f;
            const float seconds = at < 0 ? 0.0f : static_cast<float>(std::clamp(time - at, 0.0, 0.25));
            at = time;
            spin += seconds * (airborne ? physics.spinSpeed * std::exp(-physics.airDrag * 0.05f)
                                        : speed * physics.motionInfluence * 4.0f);
            const float wanted = airborne || speed > kStill ? physics.wobble * kWidestSway : 0.0f;
            const float step = seconds * kWidestSway / kSettleSeconds;
            sway += std::clamp(wanted - sway, -step, step);
        }

        double landed = -1;
        bool fell = false;
        // How far above the ground the item is after it landed. Each hop is a third as high as the last.
        float hop(bool airborne, double time, float height) {
            if (airborne) {
                fell = true;
                landed = -1;
                return 0.0f;
            }
            if (fell) {
                fell = false;
                landed = time;
            }
            if (landed < 0 || height <= 0.0f)
                return 0.0f;
            float since = static_cast<float>(time - landed);
            for (int i = 0; i < 4 && since >= 0.0f; ++i, height /= 3.0f) {
                // The time a throw to this height takes under a gravity of 16 blocks per second squared.
                const float seconds = 2.0f * std::sqrt(2.0f * height / 16.0f);
                if (since < seconds) {
                    const float way = since / seconds;
                    return height * 4.0f * way * (1.0f - way);
                }
                since -= seconds;
            }
            return 0.0f;
        }
    };
}
