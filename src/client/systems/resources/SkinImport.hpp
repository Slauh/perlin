#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace perlin {
    struct AddedSkin {
        std::filesystem::path file;
        std::string name;
        // Set when the pack asks for other arms than the picture suggests.
        std::optional<bool> slim;
    };

    struct AddedPack {
        std::vector<AddedSkin> skins;
        size_t capes = 0;
        size_t refused = 0;
        std::string refusal;
    };

    // All errors are sentences for the player.
    bool IsSkinPack(const std::filesystem::path& file);
    std::expected<AddedPack, std::string> AddSkinPack(const std::filesystem::path& file,
                                                      const std::filesystem::path& skins,
                                                      const std::filesystem::path& capes);

    // Takes the model that lies beside the picture along.
    std::expected<std::filesystem::path, std::string> AddSkin(const std::filesystem::path& png,
                                                              const std::filesystem::path& skins);

    std::expected<void, std::string> GiveSkinModel(const std::filesystem::path& skin,
                                                   const std::filesystem::path& model);
}
