#include "util/PublicAddress.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace perlin::util {
    namespace {
        struct Range {
            uint32_t first;
            int bits;
        };
        constexpr Range kNotPublic[] = {
            {0x00000000, 8},  // this network
            {0x0A000000, 8},  // private
            {0x64400000, 10}, // shared by providers
            {0x7F000000, 8},  // this computer
            {0xA9FE0000, 16}, // link local
            {0xAC100000, 12}, // private
            {0xC0000000, 24}, // protocol assignments
            {0xC0A80000, 16}, // private
            {0xC6120000, 15}, // benchmarks
            {0xE0000000, 3},  // multicast, reserved, broadcast
        };

        bool publicV4(uint32_t address) {
            return std::ranges::none_of(kNotPublic, [&](const Range& range) {
                return (address ^ range.first) >> (32 - range.bits) == 0;
            });
        }

        uint32_t v4At(const uint8_t* bytes) {
            return static_cast<uint32_t>(bytes[0]) << 24 | static_cast<uint32_t>(bytes[1]) << 16 |
                   static_cast<uint32_t>(bytes[2]) << 8 | bytes[3];
        }

        bool publicV6(const std::array<uint8_t, 16>& b) {
            const auto zero = [&](size_t from, size_t to) {
                return std::all_of(b.begin() + from, b.begin() + to, [](uint8_t v) {
                    return v == 0;
                });
            };
            // Addresses that carry an IPv4 address reach that one.
            if (zero(0, 12) || (zero(0, 10) && b[10] == 0xFF && b[11] == 0xFF))
                return publicV4(v4At(&b[12]));
            if (b[0] == 0x00 && b[1] == 0x64 && b[2] == 0xFF && b[3] == 0x9B)
                return zero(4, 12) && publicV4(v4At(&b[12]));
            if (b[0] == 0x20 && b[1] == 0x02)
                return publicV4(v4At(&b[2]));
            // Only 2000::/3 is on the internet. Teredo hides an IPv4 address.
            return (b[0] & 0xE0) == 0x20 && !(b[0] == 0x20 && b[1] == 0x01 && b[2] == 0 && b[3] == 0);
        }
    }

    bool PublicAddress(const sockaddr* address) {
        if (address->sa_family == AF_INET) {
            sockaddr_in v4;
            std::memcpy(&v4, address, sizeof(v4));
            return publicV4(ntohl(v4.sin_addr.s_addr));
        }
        if (address->sa_family == AF_INET6) {
            sockaddr_in6 v6;
            std::memcpy(&v6, address, sizeof(v6));
            std::array<uint8_t, 16> bytes;
            std::memcpy(bytes.data(), &v6.sin6_addr, bytes.size());
            return publicV6(bytes);
        }
        return false;
    }
}
