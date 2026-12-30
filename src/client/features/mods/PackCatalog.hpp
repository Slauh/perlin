#pragma once
#include "client/systems/resources/PackInfo.hpp"

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace perlin {
    class PackChoices;
    class TexturePack;
}

namespace perlin::mods {
    // The texture packs of the player and of the server, as plugins see them.
    class PackCatalog {
    public:
        struct Pack {
            std::string id;
            std::filesystem::path path;
            bool active = false, server = false;
        };
        struct File {
            std::string pack;
            std::vector<uint8_t> data;
        };

        // The active ones highest first. The others follow by name when `installed` is set.
        static std::vector<Pack> List(const std::vector<std::string>& active, bool installed);
        // Reads a pack again when it changed on the disk.
        PackMeta Meta(const Pack& pack, const std::string& language);
        uint64_t Bytes(const Pack& pack);
        // The topmost file with this name. `base` is the folder of the game's own pack.
        static std::optional<File> Read(const TexturePack& stack, const std::string& path,
                                        const std::string& base);

    private:
        struct Known {
            std::string stamp;
            PackMeta meta;
            uint64_t bytes = 0;
            std::chrono::steady_clock::time_point measured{};
        };
        std::mutex mutex;
        std::map<std::filesystem::path, Known> known;
    };
}
