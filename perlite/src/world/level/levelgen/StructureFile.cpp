#include "world/level/levelgen/StructureFile.hpp"
#include "util/FileIo.hpp"
#include <cstdlib>
#include <miniz.h>
namespace perlin::server {
    namespace {
        bool ReadTemplate(const std::filesystem::path& path, nbt::Value& root) {
            std::error_code ec;
            if (std::filesystem::file_size(path, ec) > 1048576 || ec)
                return false;
            std::vector<uint8_t> input;
            if (!file::ReadBytes(path, input) || input.size() < 18)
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
            std::vector<uint8_t> decoded(2097152);
            const auto n = tinfl_decompress_mem_to_mem(decoded.data(), decoded.size(), input.data() + at,
                                                       input.size() - 8 - at, 0);
            if (n > decoded.size())
                return false;
            decoded.resize(n);
            return nbt::Read(decoded, nbt::Encoding::BigEndian, root);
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
        return InPack(data, name, root);
    }
}
