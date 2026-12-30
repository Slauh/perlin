#include "world/level/levelgen/StructureFile.hpp"
#include "util/FileIo.hpp"
#include <cstdlib>
#include <algorithm>
#include <miniz.h>
namespace perlin::server {
    namespace {
        struct TemplateSource {
            std::string_view name;
            size_t first, count;
        };
#include "StructureData.inc"

        bool Decode(std::span<const uint8_t> input, nbt::Value& root) {
            if (input.size() < 18)
                return false;
            if (input[0] != 31 || input[1] != 139)
                return nbt::Read(input, nbt::Encoding::BigEndian, root);
            if (input[2] != 8 || (input[3] & ~uint8_t(25)))
                return false;
            size_t at = 10;
            for (int flag : {8, 16})
                if (input[3] & flag) {
                    while (at < input.size() && input[at])
                        ++at;
                    ++at;
                }
            if (at >= input.size() - 8)
                return false;
            uint32_t size = 0;
            for (int i = 0; i < 4; ++i)
                size |= uint32_t(input[input.size() - 4 + i]) << (8 * i);
            if (!size || size > 2097152)
                return false;
            std::vector<uint8_t> decoded(size);
            const auto n = tinfl_decompress_mem_to_mem(decoded.data(), decoded.size(), input.data() + at,
                                                       input.size() - 8 - at, 0);
            if (n != decoded.size())
                return false;

            return nbt::Read(decoded, nbt::Encoding::BigEndian, root);
        }

        bool ReadTemplate(const std::filesystem::path& path, nbt::Value& root) {
            std::error_code ec;
            if (std::filesystem::file_size(path, ec) > 1048576 || ec)
                return false;
            std::vector<uint8_t> input;
            if (!file::ReadBytes(path, input) || input.size() < 18)
                return false;
            return Decode(input, root);
        }

        bool InPack(const std::filesystem::path& base, const std::filesystem::path& name, nbt::Value& root) {
            if (base.empty())
                return false;
            for (const char* sub :
                 {"structures", "vanilla/structures", "vanilla_1.21.0/structures",
                  "behavior_packs/vanilla/structures", "behavior_packs/vanilla_1.21.0/structures"}) {
                if (ReadTemplate(base / sub / name, root))
                    return true;
            }
            return false;
        }
    }
    bool LoadStructure(const std::filesystem::path& data, const std::filesystem::path& name,
                       nbt::Value& root) {
        if (const auto* dir = std::getenv("PERLITE_BEHAVIOR_PACK"); dir && *dir && InPack(dir, name, root))
            return true;
        if (InPack(data, name, root))
            return true;
        const auto key = name.generic_string();
        const auto* entry = std::ranges::lower_bound(sources, key, {}, &TemplateSource::name);
        if (entry == std::end(sources) || entry->name != key)
            return false;
        std::vector<uint8_t> bytes;
        bytes.reserve(entry->count * 2048);
        for (const auto part : std::span(parts).subspan(entry->first, entry->count))
            bytes.insert(bytes.end(), part.begin(), part.end());
        return Decode(bytes, root);
    }
}
