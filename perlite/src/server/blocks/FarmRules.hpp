#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace perlin::server::farm {
    struct Plot {
        bool farmland, moist, samePlant;
    };

    template<class Sample> constexpr int growthInterval(Sample sample) {
        int quarters = 4;
        bool row = false, column = false, diagonal = false;
        for (int x = -1; x <= 1; ++x)
            for (int z = -1; z <= 1; ++z) {
                const Plot plot = sample(x, z);
                if (plot.farmland)
                    quarters += (plot.moist ? 3 : 1) * ((x || z) ? 1 : 4);
                if (plot.samePlant) {
                    diagonal |= x && z;
                    row |= x && !z;
                    column |= !x && z;
                }
            }
        return (diagonal || (row && column) ? 200 : 100) / quarters + 1;
    }

    constexpr int fertilizedAge(int age, int roll, bool instant, bool torchflower) {
        if (torchflower)
            return age == 0 ? 1 : 7;
        return instant ? 7 : std::min(age + 2 + roll, 7);
    }

    constexpr bool canGrowPitcher(int age, bool upper, bool airAbove, bool upperAbove) {
        return !upper && age < 4 && (age < 2 || (age == 2 ? airAbove : upperAbove));
    }
}
