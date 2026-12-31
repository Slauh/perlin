#pragma once
#include "client/systems/resources/TextureLoader.hpp"

#include <functional>
#include <string>
#include <string_view>

namespace perlin::ui {
    // Finds a picture of the game or of a pack by its path without an extension.
    using FindTexture = std::function<bool(const std::string&, Texture&)>;

    // Paints a trim over armour. The grey steps of `mark` stand for the colours of `palette`.
    void PaintTrim(Texture& armor, const std::string& mark, std::string_view palette,
                   const FindTexture& find);
    // The trim picture of a worn piece. Leggings have their own.
    std::string WornTrim(std::string_view pattern, int slot);
    // The trim picture of an item icon, or nothing for an item without one.
    std::string IconTrim(std::string_view item);
}
