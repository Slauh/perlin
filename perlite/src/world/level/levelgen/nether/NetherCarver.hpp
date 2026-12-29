#pragma once
#include <cstdint>
#include <span>
namespace perlin::server::nether {
    void CarveCaves(uint32_t seed, int cx, int cz, std::span<uint16_t> blocks);
}
