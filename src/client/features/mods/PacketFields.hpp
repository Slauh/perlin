#pragma once
#include "perlin/abi.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace perlin::mods::packets {
    // The packets of the Bedrock protocol as lists of named values. Besides plain values there are
    //   type "list", value the number of elements, then path.0, path.1 and so on;
    //   type "case", value the index of the kind that a value of several kinds has, before its contents, which
    //   are at path.inner when they are such a value again;
    //   type "absent" for an optional value that is not there. Setting it or a part of it adds it.
    // The caller binds the settings of the connection for the codec first.
    using Fields = std::vector<abi::PacketField>;

    struct Body {
        uint32_t id = 0;
        std::vector<uint8_t> bytes;
    };

    bool Known(uint32_t id);
    std::optional<uint32_t> IdOf(std::string_view name);
    // Nothing when the packet is unknown or its body does not fit.
    std::optional<Fields> Decode(uint32_t id, std::span<const uint8_t> body);
    // Values that are not given keep their defaults. Nothing when a field does not exist or fit.
    std::optional<Body> Encode(uint32_t id, std::span<const abi::PacketField> fields);
    // `readable` turns false when the body does not come out the same without a change.
    std::optional<std::vector<uint8_t>> Edit(uint32_t id, std::span<const uint8_t> body,
                                             std::span<const abi::PacketField> fields, bool& readable);

    // For the tests: every packet, or those that begin with something else than their defaults.
    struct RoundTrip {
        int packets = 0, skipped = 0;
        std::string failures, skippedNames;
    };
    RoundTrip CheckAll(bool filled);
}
