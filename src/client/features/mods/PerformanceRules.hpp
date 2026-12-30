#pragma once
#include "client/features/mods/CullLists.hpp"
#include "client/systems/entity/EntityRenderer.hpp"
#include "client/systems/renderer/LevelRenderer.hpp"
#include "perlin/abi.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace perlin::mods::performance {
    using BuildTune = LevelRenderer::BuildTune;
    using PoseRate = entity::EntityRenderer::FrameIn::PoseRate;
    using Rates = std::vector<abi::ActorRate>;

    inline constexpr int kLongestPause = 200;

    inline bool Valid(const abi::ChunkTune& tune, int ticks) {
        const bool uploads = std::isfinite(tune.uploadMs) &&
                             (tune.uploadMs < 0 || (tune.uploadMs >= 0.1f && tune.uploadMs <= 16.0f));
        return uploads && tune.maxMeshing != 0 && tune.maxUploads != 0 && ticks >= 0 &&
               (!tune.pause || (ticks > 0 && ticks <= kLongestPause));
    }

    inline bool Keeps(const abi::ChunkTune& tune) {
        return tune.maxMeshing < 0 && tune.maxUploads < 0 && tune.uploadMs < 0 && !tune.pause;
    }

    // The lowest value of all plugins.
    inline BuildTune Merge(const cull::Leases<abi::ChunkTune>& tunes) {
        BuildTune merged;
        const auto lower = [](auto& now, auto next) {
            if (next > 0)
                now = now > 0 ? std::min(now, next) : next;
        };
        tunes.Each([&](const std::string&, const abi::ChunkTune& one) {
            lower(merged.maxMeshing, one.maxMeshing);
            lower(merged.maxUploads, one.maxUploads);
            lower(merged.uploadMs, one.uploadMs);
            merged.pause |= one.pause;
        });
        return merged;
    }

    inline bool Valid(const Rates& rates) {
        return rates.size() <= 64 && std::ranges::all_of(rates, [](const abi::ActorRate& rate) {
                   return rate.type.size() <= 256 && std::isfinite(rate.minDistance) &&
                          rate.minDistance >= 0 && rate.fps >= 1 && rate.fps <= 240;
               });
    }

    inline std::vector<PoseRate> Merge(const cull::Leases<Rates>& lists) {
        std::vector<PoseRate> merged;
        lists.Each([&](const std::string&, const Rates& rates) {
            for (const auto& rate : rates)
                merged.push_back(
                    {rate.type.empty() || rate.type.contains(':') ? rate.type : "minecraft:" + rate.type,
                     double(rate.minDistance) * rate.minDistance, 1.0 / rate.fps});
        });
        return merged;
    }
}
