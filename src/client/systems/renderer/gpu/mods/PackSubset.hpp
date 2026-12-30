#pragma once
#include <conduit/shader_library.hpp>

#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace perlin::gpu {
    // A shader pack with only one program and one texture of a larger pack. Empty when one is missing.
    inline std::vector<uint8_t> PackSubset(const conduit::shader_library& from, std::string_view program,
                                           std::string_view texture) {
        const auto* info = from.find(program);
        const auto* slot = from.find_texture(texture);
        if (!info || !slot)
            return {};
        const auto put = [](std::vector<uint8_t>& out, auto value) {
            const auto at = out.size();
            out.resize(at + sizeof(value));
            std::memcpy(out.data() + at, &value, sizeof(value));
        };
        const auto text = [&](std::vector<uint8_t>& out, std::string_view name) {
            put(out, static_cast<uint16_t>(name.size()));
            out.insert(out.end(), name.begin(), name.end());
        };
        std::vector<uint8_t> index, code;
        put(index, uint16_t{1});
        text(index, slot->name);
        put(index, static_cast<uint8_t>(slot->slot));
        put(index, static_cast<uint8_t>((slot->array ? 1 : 0) | (slot->unfilterable ? 2 : 0)));
        put(index, uint32_t{1});
        text(index, info->name);
        put(index, info->uniform_bytes);
        put(index, static_cast<uint16_t>(info->uniforms.size()));
        for (const auto& member : info->uniforms) {
            text(index, member.name);
            put(index, member.offset);
            put(index, member.bytes);
            put(index, static_cast<uint16_t>(member.elements));
        }
        constexpr conduit::shader_stage kStages[] = {
            conduit::shader_stage::vertex, conduit::shader_stage::fragment, conduit::shader_stage::compute};
        constexpr auto kTargets = static_cast<uint8_t>(conduit::shader_target::count);
        constexpr size_t kAlign = 16;
        put(index, static_cast<uint8_t>(std::size(kStages)));
        for (uint8_t stage = 0; stage < std::size(kStages); ++stage) {
            put(index, stage);
            put(index, kTargets);
            for (uint8_t target = 0; target < kTargets; ++target) {
                const auto blob =
                    from.code(*info, kStages[stage], static_cast<conduit::shader_target>(target));
                code.resize((code.size() + kAlign - 1) / kAlign * kAlign);
                put(index, target);
                put(index, static_cast<uint32_t>(code.size()));
                put(index, static_cast<uint32_t>(blob.size()));
                code.insert(code.end(), blob.begin(), blob.end());
            }
        }
        index.resize((index.size() + kAlign - 1) / kAlign * kAlign);
        constexpr uint32_t kMagic = 0x48534443, kVersion = 1;
        std::vector<uint8_t> pack;
        for (const uint32_t word : {kMagic, kVersion, static_cast<uint32_t>(index.size()), uint32_t{0}})
            put(pack, word);
        pack.insert(pack.end(), index.begin(), index.end());
        pack.insert(pack.end(), code.begin(), code.end());
        return pack;
    }
}
