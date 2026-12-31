#include "client/systems/sprites/TrimTexture.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace perlin::ui {
    namespace {
        bool Usable(const Texture& texture) {
            return texture.width > 0 && texture.height > 0 &&
                   texture.pixels.size() >=
                       static_cast<size_t>(texture.width) * static_cast<size_t>(texture.height) * 4;
        }

        void Stretch(Texture& texture, int width, int height) {
            std::vector<unsigned char> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    const int sx = x * texture.width / width, sy = y * texture.height / height;
                    std::copy_n(&texture.pixels[(static_cast<size_t>(sy) * texture.width + sx) * 4], 4,
                                &pixels[(static_cast<size_t>(y) * width + x) * 4]);
                }
            texture.pixels = std::move(pixels);
            texture.width = width;
            texture.height = height;
        }
    }

    void PaintTrim(Texture& armor, const std::string& mark, std::string_view palette,
                   const FindTexture& find) {
        const std::string folder = "textures/trims/color_palettes/";
        Texture trim, steps, colors;
        if (!Usable(armor) || !find(mark, trim) || !find(folder + "trim_palette", steps) ||
            !find(folder + std::string(palette), colors) || !Usable(trim) || !Usable(steps) ||
            !Usable(colors))
            return;
        if (trim.width * trim.height > armor.width * armor.height)
            Stretch(armor, trim.width, trim.height);
        const int count = std::min(steps.width, colors.width);
        for (int y = 0; y < armor.height; ++y)
            for (int x = 0; x < armor.width; ++x) {
                const int tx = x * trim.width / armor.width, ty = y * trim.height / armor.height;
                const auto* step = &trim.pixels[(static_cast<size_t>(ty) * trim.width + tx) * 4];
                if (step[3] == 0)
                    continue;
                // A colour that is no step of the key is drawn as it is.
                const auto* color = step;
                for (int i = 0; i < count; ++i)
                    if (const size_t at = static_cast<size_t>(i) * 4;
                        std::equal(step, step + 4, &steps.pixels[at])) {
                        color = &colors.pixels[at];
                        break;
                    }
                auto* pixel = &armor.pixels[(static_cast<size_t>(y) * armor.width + x) * 4];
                std::copy_n(color, 3, pixel);
                pixel[3] = 255;
            }
    }

    std::string WornTrim(std::string_view pattern, int slot) {
        constexpr int leggings = 2;
        return "textures/trims/" + std::string(pattern) + (slot == leggings ? "_leggings" : "");
    }

    std::string IconTrim(std::string_view item) {
        for (const std::string_view piece : {"helmet", "chestplate", "leggings", "boots"})
            if (item.ends_with(piece) && item.size() > piece.size() &&
                item[item.size() - piece.size() - 1] == '_')
                return "textures/trims/items/" + std::string(piece) + "_trim";
        return {};
    }
}
