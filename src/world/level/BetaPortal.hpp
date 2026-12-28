#pragma once
#include <algorithm>

namespace perlin {
    struct BetaPortal {
        float charge = 0;
        int cooldown = 0;

        bool Tick(bool contact) {
            if (cooldown > 0) {
                cooldown = contact ? 10 : cooldown - 1;
                contact = false;
            }
            // Preserve float accumulation. The last fraction crosses one on tick 81.
            charge = contact ? std::min(1.0f, charge + 0.0125f) : std::max(0.0f, charge - 0.05f);
            return charge >= 1.0f;
        }

        void Arrive() {
            cooldown = 10;
        }

        static float Opacity(float t) {
            return t > 0 ? 0.2f + 0.8f * t * t * t * t : 0;
        }
    };
}
