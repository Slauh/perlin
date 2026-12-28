// Compare a 10x10 area of a Beta save with the native generator.
// Input is the block-ID stream extracted by beta_region_check.py.
#include "world/level/levelgen/beta/BetaRegion.hpp"
#include <fstream>
#include <iostream>
#include <string_view>
#include <string>

using namespace perlin::server;

int main(int argc, char** argv) {
    const bool raw = argc == 3 && std::string_view(argv[2]) == "--raw";
    const bool fresh = argc >= 3 && std::string_view(argv[2]) == "--fresh";
    if (argc != 2 && !raw && !(fresh && argc <= 5))
        return 2;
    std::ifstream reference(argv[1], std::ios::binary);
    const int64_t seed = argc == 5 ? std::stoll(argv[4]) : 42;
    beta::BetaRegion region(seed, argc >= 4 ? std::stoll(argv[3]) : seed);
    int exact = 0, different = 0;
    for (int x = -5; x < 5; ++x)
        for (int z = -5; z < 5; ++z) {
            auto blocks =
                raw ? region.Base(x, z)->blocks
                    : region.Compose(x, z, [](const beta::Change&) {}, [](int, int, const auto&) {}, !fresh);
            beta::Blocks expected;
            if (!reference.read(reinterpret_cast<char*>(expected.data()), expected.size()))
                return 2;
            for (auto& id : blocks)
                if (id >= 100)
                    id = id == 104 ? 31 : id % 2 ? 18 : 17;
            exact += blocks == expected;
            for (size_t i = 0; i < blocks.size(); ++i)
                different += blocks[i] != expected[i];
        }
    if (reference.peek() != std::char_traits<char>::eof())
        return 2;
    std::cout << (raw ? "Raw terrain " : "Populated terrain ") << exact << "/100 exact chunks, " << different
              << "/3276800 differing block IDs\n";
    return different ? 1 : 0;
}
