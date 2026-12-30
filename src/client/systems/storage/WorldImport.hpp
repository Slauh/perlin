#pragma once
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <string>

namespace perlin::storage {
    struct WorldImportLimits {
        uint64_t bytes = 16ull << 30;
        uint32_t files = 100'000;
    };

    // A zip with a level.dat, of either edition.
    bool IsWorldArchive(const std::filesystem::path& archive);

    // Unpacks a Bedrock world into `folder`, which it replaces, and checks that it can be opened.
    // Returns the name of the world, or the reason for the player. A failure leaves no folder behind.
    std::expected<std::string, std::string> UnpackWorld(const std::filesystem::path& archive,
                                                        const std::filesystem::path& folder,
                                                        const std::function<bool()>& stopped,
                                                        const WorldImportLimits& limits = {});
}
