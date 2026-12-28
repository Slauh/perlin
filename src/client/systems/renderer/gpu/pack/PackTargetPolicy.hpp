#pragma once
#include <algorithm>
#include <array>
#include <conduit/device.hpp>
#include <optional>
#include <span>
#include <vector>

namespace perlin::gpu {
    // Drawing may go on in the open pass when the next one keeps its attachments and their contents.
    inline bool PackContinuesPass(const conduit::rendering_desc& open, const conduit::rendering_desc& next) {
        if (open.color_count != next.color_count || open.depth.texture != next.depth.texture ||
            open.depth.read_only != next.depth.read_only)
            return false;
        for (uint32_t i = 0; i < next.color_count; ++i)
            if (open.colors[i].texture != next.colors[i].texture ||
                next.colors[i].load != conduit::load_op::load)
                return false;
        return !next.depth.texture || next.depth.load == conduit::load_op::load;
    }

    struct PackClear {
        conduit::texture_handle texture;
        std::array<float, 4> color{};
        uint32_t width = 0, height = 0;
        bool depth = false;
    };

    // A copy covers mip zero only. The destination must support the same
    // attachment clear, and every reader must go through the clear tracker.
    inline bool PackCanCopyClear(const PackClear& clear, const conduit::texture_desc* source,
                                 const conduit::texture_desc* target) {
        using conduit::texture_usage;
        const auto matches = [&](const conduit::texture_desc& desc) {
            return desc.dim == conduit::texture_dim::tex2d && desc.depth_or_layers == 1 &&
                   desc.samples == 1 && desc.width == clear.width && desc.height == clear.height &&
                   !conduit::has(desc.usage, texture_usage::storage);
        };
        return source && target && source->format == target->format && matches(*source) && matches(*target) &&
               conduit::has(target->usage,
                            clear.depth ? texture_usage::depth_target : texture_usage::color_target);
    }

    // Clears that wait for the first use of their texture. A render pass performs them on load.
    class PackPendingClears {
    public:
        void add(const PackClear& clear) {
            // Nothing has drawn into the texture since it was cleared to the same color.
            if (const auto same = std::ranges::find(settled, clear.texture, &PackClear::texture);
                same != settled.end() && same->color == clear.color)
                return;
            take(clear.texture);
            pending.push_back(clear);
        }
        bool contains(conduit::texture_handle texture) const {
            return std::ranges::contains(pending, texture, &PackClear::texture);
        }
        // For a clear in a pass of its own, before something reads the texture.
        std::optional<PackClear> settle(conduit::texture_handle texture) {
            const auto found = std::ranges::find(pending, texture, &PackClear::texture);
            if (found == pending.end())
                return std::nullopt;
            settled.push_back(*found);
            *found = pending.back();
            pending.pop_back();
            return settled.back();
        }
        // The caller verifies the destination's extent and format.
        // Leave the original clear pending for the next attachment load.
        std::optional<PackClear> snapshot(conduit::texture_handle source,
                                          conduit::texture_handle destination) const {
            const auto found = std::ranges::find(pending, source, &PackClear::texture);
            if (found == pending.end())
                return std::nullopt;
            PackClear clear = *found;
            clear.texture = destination;
            return clear;
        }
        // Return just the newly settled inputs, valid until the next mutation.
        // ClearNow groups compatible dimensions within the device's target limit.
        template <class Read> std::span<const PackClear> settleReads(const std::vector<Read>& reads) {
            const size_t first = settled.size();
            for (const auto& read : reads) {
                if (pending.empty())
                    break;
                settle(read.texture);
            }
            return std::span<const PackClear>(settled).subspan(first);
        }
        // For a new write to the texture. A target is either pending or settled.
        std::optional<PackClear> take(conduit::texture_handle texture) {
            const auto found = std::ranges::find(pending, texture, &PackClear::texture);
            if (found != pending.end()) {
                const PackClear clear = *found;
                *found = pending.back();
                pending.pop_back();
                return clear;
            }
            const auto ready = std::ranges::find(settled, texture, &PackClear::texture);
            if (ready != settled.end()) {
                *ready = settled.back();
                settled.pop_back();
            }
            return std::nullopt;
        }
        void clear() {
            pending.clear();
            settled.clear();
        }

    private:
        std::vector<PackClear> pending, settled;
    };

    // Nothing can see the old contents of a target when an opaque pass over all of it, without images,
    // writes every output everywhere.
    constexpr bool PackOverwritesTargets(size_t targets, uint32_t fullOutputs, uint32_t silentOutputs,
                                         uint32_t images) {
        const uint32_t all = targets < 32 ? (1u << targets) - 1 : ~0u;
        return (fullOutputs & all) == all && !(silentOutputs & all) && !images;
    }

    struct PackTargetChoice {
        bool valid = false;
        bool fallback = false;
        bool linear = false;
    };

    // Packed targets must not be demoted to half float. A nearest sampler
    // preserves precision where the backend permits unfilterable textures.
    inline constexpr PackTargetChoice ChooseExactPackTarget(conduit::format_use use, bool linear,
                                                            bool requireFilterable) {
        using conduit::format_use;
        const bool filterable = conduit::has(use, format_use::sampled_linear);
        if (!conduit::has(use, format_use::sampled) || !conduit::has(use, format_use::color_target) ||
            (requireFilterable && !filterable))
            return {};
        return {true, false, linear && filterable};
    }

    inline constexpr PackTargetChoice ChoosePackTarget(conduit::format_use requested,
                                                       conduit::format_use halfFloat, bool linear,
                                                       bool checkFilter, bool needsMipBlit = false) {
        using conduit::format_use;
        const auto usable = [needsMipBlit](format_use f) {
            return conduit::has(f, format_use::sampled) && conduit::has(f, format_use::color_target) &&
                   conduit::has(f, format_use::blendable) &&
                   (!needsMipBlit || conduit::has(f, format_use::mip_blit));
        };
        const auto filterable = [](format_use f) {
            return conduit::has(f, format_use::sampled_linear);
        };
        // Preserve requested precision when usable. Float textures that lack
        // linear filtering can make a WebGL sampler incomplete even for texelFetch.
        if (usable(requested) && (!checkFilter || !linear || filterable(requested)))
            return {true, false, linear};
        if (usable(halfFloat) && (!checkFilter || !linear || filterable(halfFloat)))
            return {true, true, linear};
        if (usable(requested))
            return {true, false, false};
        if (usable(halfFloat))
            return {true, true, false};
        return {};
    }
}
