#include "client/systems/particle/Firework.hpp"
#include "util/Nbt.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace perlin::particle {
    namespace {
        // The colours of the dyes in a firework, from black to white.
        constexpr std::array<uint32_t, 16> kDyes = {
            0x1E1B1B, 0xB3312C, 0x3B511A, 0x51301A, 0x253192, 0x7B2FBE, 0x287697, 0xABABAB,
            0x434343, 0xD88198, 0x41CD34, 0xDECF2A, 0x6689D3, 0xC354CD, 0xEB8844, 0xF0F0F0};

        std::vector<glm::vec3> ReadColours(const nbt::Value& blast, std::string_view key) {
            std::vector<glm::vec3> colours;
            if (const auto* dyes = blast.Find(key))
                for (const uint8_t dye : dyes->bytes) {
                    const uint32_t rgb = kDyes[dye & 15u];
                    colours.push_back(glm::vec3(rgb >> 16 & 255u, rgb >> 8 & 255u, rgb & 255u) / 255.0f);
                }
            return colours;
        }
    }

    std::vector<FireworkBlast> ReadFireworkBlasts(const nbt::Value& rocket) {
        const auto* item = rocket.Find("tag");
        const auto* fireworks = (item ? *item : rocket).Find("Fireworks");
        const auto* explosions = fireworks ? fireworks->Find("Explosions") : nullptr;
        std::vector<FireworkBlast> blasts;
        if (!explosions)
            return blasts;
        constexpr size_t kMost = 32;
        for (const auto& explosion : explosions->list) {
            if (blasts.size() == kMost)
                break;
            auto& blast = blasts.emplace_back();
            blast.shape =
                static_cast<FireworkBlast::Shape>(std::clamp<int64_t>(explosion.Int("FireworkType"), 0, 4));
            blast.colours = ReadColours(explosion, "FireworkColor");
            if (blast.colours.empty())
                blast.colours.emplace_back(glm::vec3(kDyes[0] >> 16, kDyes[0] >> 8 & 255u, kDyes[0] & 255u) /
                                           255.0f);
            blast.fades = ReadColours(explosion, "FireworkFade");
            blast.trail = explosion.Int("FireworkTrail") != 0;
            blast.flicker = explosion.Int("FireworkFlicker") != 0;
        }
        return blasts;
    }
}
