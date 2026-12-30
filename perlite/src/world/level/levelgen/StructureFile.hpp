#pragma once
#include "util/Nbt.hpp"
#include <filesystem>
namespace perlin::server {
    bool LoadStructure(const std::filesystem::path& data, const std::filesystem::path& name,
                       nbt::Value& root);
}
