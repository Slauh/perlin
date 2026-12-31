#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace perlin {
    // The geometry a skin brings along, with the ones it builds on and nothing else of its file.
    struct SkinModel {
        std::string name;
        std::string json;
    };

    // The usual player, which every skin without a model of its own has.
    inline bool ClassicModelName(std::string_view name) {
        return name.empty() || name == "geometry.humanoid.custom" || name == "geometry.humanoid.customSlim";
    }

    // Without a name the file has to hold a single model. The error is a sentence for the player.
    std::expected<SkinModel, std::string> ReadSkinModel(std::string_view text, std::string_view name = {});

    std::filesystem::path SkinModelPath(const std::filesystem::path& skin);
}
