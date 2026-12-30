#pragma once
#include "client/features/mods/CullLists.hpp"
#include "client/systems/particle/ParticleSystem.hpp"
#include "client/systems/gfx/RenderContext.hpp"
#include "client/systems/renderer/Fog.hpp"
#include "client/systems/renderer/chunk/ChunkMesher.hpp"
#include "perlin/abi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// What plugins change about the picture. No game state is needed here, so tests cover all of it.
namespace perlin::mods {
    // Names in the API may leave out the namespace of the game.
    inline std::string FullName(std::string_view name) {
        return name.contains(':') ? std::string(name) : "minecraft:" + std::string(name);
    }

    // How much of each particle effect is left, by name.
    struct ParticleAmounts {
        std::unordered_map<std::string, float> named;
        // For the effects without an entry of their own.
        float rest = 1.0f;

        bool Any() const {
            return rest != 1.0f || !named.empty();
        }
        std::optional<float> Named(std::string_view name) const {
            if (named.empty() || name.empty())
                return std::nullopt;
            const auto found = named.find(FullName(name));
            return found == named.end() ? std::nullopt : std::optional(found->second);
        }
        float For(std::string_view name) const {
            return Named(name).value_or(rest);
        }
    };

    // The names of the kinds that the client draws by itself.
    inline constexpr std::array<std::string_view, 16> kParticleKinds{
        "terrain", "smoke",  "large_smoke", "flame", "lava", "heart", "angry", "happy",
        "note",    "bubble", "splash",      "poof",  "crit", "dust",  "drip",  "totem"};

    inline particle::Rates ScaleRates(particle::Rates rates, const ParticleAmounts& amounts, bool breaking) {
        static_assert(kParticleKinds.size() == particle::Rates{}.size());
        for (size_t i = 0; i < rates.size(); ++i)
            rates[i] =
                static_cast<int>(std::lround(static_cast<float>(rates[i]) * amounts.For(kParticleKinds[i])));
        if (!breaking)
            rates[static_cast<size_t>(particle::Kind::Terrain)] = 0;
        return rates;
    }

    // Changes to the terrain meshes. They are built again when this changes.
    struct TerrainLook {
        BlockRemapTable::Colors colors;
        float waterOpacity = 1.0f, lavaOpacity = 1.0f;
        std::array<float, 3> lava{1, 1, 1};
        // Factors by full block name.
        std::unordered_map<std::string, std::array<float, 3>> tints;
        bool operator==(const TerrainLook&) const = default;
    };

    struct Visuals {
        abi::RenderSwitches show;
        abi::RenderLimits limits;
        ParticleAmounts particles;
        std::unordered_set<std::string> hiddenTypes;
        std::unordered_set<uint64_t> hiddenActors;
        abi::AmbientDust dust;
        std::vector<uint8_t> lightmap; // 16 by 16 RGBA, or empty
        std::optional<abi::ItemPhysicsTuneRequest> itemPhysics;
        std::optional<abi::HurtFlashTuneRequest> hurtFlash;
        std::optional<abi::GlintStyle> glint;
        std::optional<abi::SkyStyle> sky;
        std::optional<abi::ColorGrade> grade;
        std::optional<abi::LiquidStyle> water, lava;
        TerrainLook terrain;
        float foliageSway = 1.0f;
        float fogFactor = 1.0f;
        // Ground fog up to this level.
        std::optional<float> fogHeight;
    };

    struct ParticleFilter {
        std::unordered_map<std::string, float> amounts;
        std::optional<float> rest;
    };

    inline void MergeSwitches(abi::RenderSwitches& all, const abi::RenderSwitches& one) {
        for (const auto member : {&abi::RenderSwitches::blockEntities, &abi::RenderSwitches::particles,
                                  &abi::RenderSwitches::vignette,      &abi::RenderSwitches::clouds,
                                  &abi::RenderSwitches::sky,           &abi::RenderSwitches::weather,
                                  &abi::RenderSwitches::entityShadows, &abi::RenderSwitches::nameTags,
                                  &abi::RenderSwitches::fireOverlay,   &abi::RenderSwitches::pumpkinOverlay,
                                  &abi::RenderSwitches::liquidOverlay, &abi::RenderSwitches::portalOverlay,
                                  &abi::RenderSwitches::totemEffect,   &abi::RenderSwitches::hand,
                                  &abi::RenderSwitches::enchantGlint,  &abi::RenderSwitches::armor,
                                  &abi::RenderSwitches::itemFrames,    &abi::RenderSwitches::signsText,
                                  &abi::RenderSwitches::beaconBeams,   &abi::RenderSwitches::breakParticles,
                                  &abi::RenderSwitches::droppedItems,  &abi::RenderSwitches::arrowsInPlayers})
            all.*member = all.*member && one.*member;
    }

    inline constexpr std::array kRenderLimits{
        &abi::RenderLimits::entityDistance,  &abi::RenderLimits::blockEntityDistance,
        &abi::RenderLimits::nameTagDistance, &abi::RenderLimits::textureFps,
        &abi::RenderLimits::fireHeight,      &abi::RenderLimits::overlayAlpha};

    // The smallest limit wins.
    inline void MergeLimits(abi::RenderLimits& all, const abi::RenderLimits& one) {
        const auto smaller = [](auto& a, auto b) {
            if (b >= 0 && (a < 0 || b < a))
                a = b;
        };
        for (const auto member : kRenderLimits)
            smaller(all.*member, one.*member);
        smaller(all.particles, one.particles);
    }

    inline bool ValidLimits(const abi::RenderLimits& limits) {
        return std::ranges::all_of(kRenderLimits, [&](auto member) {
            return std::isfinite(limits.*member);
        });
    }

    // Several plugins multiply. A name one of them does not mention uses the default of that plugin.
    inline ParticleAmounts MergeParticles(const cull::Leases<ParticleFilter>& filters) {
        ParticleAmounts all;
        filters.Each([&](const std::string&, const ParticleFilter& filter) {
            for (const auto& [name, amount] : filter.amounts)
                all.named.try_emplace(name, 1.0f);
        });
        filters.Each([&](const std::string&, const ParticleFilter& filter) {
            const float rest = filter.rest.value_or(1.0f);
            all.rest *= rest;
            for (auto& [name, amount] : all.named) {
                const auto own = filter.amounts.find(name);
                amount *= own == filter.amounts.end() ? rest : own->second;
            }
        });
        return all;
    }

    inline constexpr float kMostParticles = 16.0f;

    // Nothing when an entry has no meaning.
    inline std::optional<ParticleFilter> ReadParticleFilter(const abi::ParticleFilterSetRequest& in) {
        ParticleFilter filter;
        const auto put = [&](const std::string& name, float amount) {
            if (name.empty() || !std::isfinite(amount) || amount < 0 || amount > kMostParticles)
                return false;
            if (name == "*")
                filter.rest = amount;
            else
                filter.amounts.insert_or_assign(FullName(name), amount);
            return true;
        };
        for (const auto& [name, amount] : in.multipliers)
            if (!put(name, amount))
                return std::nullopt;
        for (const auto& name : in.hidden)
            if (!put(name, 0.0f))
                return std::nullopt;
        return filter;
    }

    // Turns amounts such as 0.25 into whole effects, so that every fourth one is left.
    class EffectCounter {
    public:
        int Take(const std::string& name, float amount) {
            if (amount == 1.0f)
                return 1;
            if (amount <= 0.0f)
                return 0;
            if (left.size() > 4096)
                left.clear();
            float& sum = left[name];
            sum += amount;
            const float whole = std::floor(sum + 1e-4f);
            sum -= whole;
            return static_cast<int>(whole);
        }

    private:
        std::unordered_map<std::string, float> left;
    };

    inline constexpr float kNoFog = 1.0e6f;

    // Twice the fog begins and ends at half the distance.
    inline void ScaleFog(FogState& fog, float factor) {
        if (factor == 1.0f)
            return;
        const auto scale = [&](float& distance) {
            distance = factor <= 0 ? kNoFog : std::min(distance / factor, kNoFog);
        };
        scale(fog.environmentalStart);
        scale(fog.environmentalEnd);
        scale(fog.renderDistanceStart);
        scale(fog.renderDistanceEnd);
        scale(fog.skyEnd);
        scale(fog.cloudEnd);
    }

    // Counts the steps of animated textures at another rate than the usual one.
    class TextureClock {
    public:
        uint64_t Advance(uint64_t steps, float fps, float usualFps) {
            if (fps < 0)
                return steps;
            sum += static_cast<double>(steps) * static_cast<double>(fps / usualFps);
            const double whole = std::floor(sum);
            sum -= whole;
            return static_cast<uint64_t>(whole);
        }

    private:
        double sum = 0;
    };

    inline void CopyRgb(uint32_t argb, float* out) {
        for (int i = 0; i < 3; ++i)
            out[i] = static_cast<float>((argb >> (16 - 8 * i)) & 0xFF) / 255.0f;
    }

    inline uint32_t ToArgb(const glm::vec4& color) {
        const auto channel = [](float value) {
            return static_cast<uint32_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
        };
        return 0xFF000000u | channel(color.x) << 16 | channel(color.y) << 8 | channel(color.z);
    }

    // The numbers of the fields that are chosen; the others may hold anything.
    inline bool ValidSky(const abi::SkyStyle& s) {
        using enum abi::SkyField;
        const auto within = [&](abi::SkyField field, float value, float low, float high) {
            return !s.fields.has(field) || (std::isfinite(value) && value >= low && value <= high);
        };
        return within(Stars, s.stars, 0, 100) && within(SunSize, s.sunSize, 0, 100) &&
               within(MoonSize, s.moonSize, 0, 100) &&
               within(CelestialAngle, s.celestialAngle, -36000, 36000) &&
               within(CloudHeight, s.cloudHeight, -4096, 4096) &&
               within(CloudOpacity, s.cloudOpacity, 0, 1) && within(CloudSpeed, s.cloudSpeed, -1000, 1000) &&
               within(CloudThickness, s.cloudThickness, 0, 64) &&
               (!s.fields.has(MoonPhase) || (s.moonPhase >= 0 && s.moonPhase <= 7));
    }

    // Each field comes from the first plugin that chose it.
    inline void MergeSky(abi::SkyStyle& all, const abi::SkyStyle& one) {
        using enum abi::SkyField;
        const auto take = [&](abi::SkyField field, auto member) {
            if (one.fields.has(field) && !all.fields.has(field)) {
                all.*member = one.*member;
                all.fields.set(field);
            }
        };
        using Style = abi::SkyStyle;
        take(Sky, &Style::sky);
        take(Horizon, &Style::horizon);
        take(Sunset, &Style::sunset);
        take(Sun, &Style::sun);
        take(Moon, &Style::moon);
        take(Stars, &Style::stars);
        take(MoonPhase, &Style::moonPhase);
        take(SunSize, &Style::sunSize);
        take(MoonSize, &Style::moonSize);
        take(CelestialAngle, &Style::celestialAngle);
        take(CloudColor, &Style::cloudColor);
        take(CloudHeight, &Style::cloudHeight);
        take(CloudOpacity, &Style::cloudOpacity);
        take(CloudSpeed, &Style::cloudSpeed);
        take(CloudThickness, &Style::cloudThickness);
    }

    inline void StyleSky(const abi::SkyStyle& s, SkyFrame& sky) {
        using enum abi::SkyField;
        if (s.fields.has(Sky))
            CopyRgb(s.sky, sky.skyColor);
        if (s.fields.has(Sunset))
            CopyRgb(s.sunset, sky.sunrise);
        if (s.fields.has(Sun))
            CopyRgb(s.sun, sky.sunTint);
        if (s.fields.has(Moon))
            CopyRgb(s.moon, sky.moonTint);
        if (s.fields.has(Stars))
            sky.starBrightness *= s.stars;
        if (s.fields.has(MoonPhase))
            sky.moonPhase = s.moonPhase;
        if (s.fields.has(SunSize))
            sky.sunScale = s.sunSize;
        if (s.fields.has(MoonSize))
            sky.moonScale = s.moonSize;
        if (s.fields.has(CelestialAngle)) {
            sky.sunAngle = sky.starAngle = glm::radians(s.celestialAngle);
            sky.moonAngle = sky.sunAngle + glm::radians(180.0f);
        }
    }

    // `shift` is how far the clouds are ahead of their usual place, in ticks.
    inline void StyleClouds(const abi::SkyStyle& s, CloudDraw& clouds, double shift) {
        using enum abi::SkyField;
        if (s.fields.has(CloudColor))
            CopyRgb(s.cloudColor, clouds.color);
        if (s.fields.has(CloudHeight))
            clouds.height = s.cloudHeight;
        if (s.fields.has(CloudOpacity))
            clouds.color[3] *= s.cloudOpacity;
        if (s.fields.has(CloudSpeed))
            clouds.gameTicks += shift;
        if (s.fields.has(CloudThickness))
            clouds.thickness = s.cloudThickness;
        clouds.enabled = clouds.enabled && clouds.color[3] > 0.0f && clouds.thickness > 0.0f;
    }

    inline bool ValidLightmap(const std::vector<uint8_t>& rgba) {
        return rgba.empty() || rgba.size() == 16 * 16 * 4;
    }

    using BlockTints = std::vector<std::pair<std::string, uint32_t>>;

    inline void AddTints(TerrainLook& look, const BlockTints& tints) {
        for (const auto& [name, argb] : tints) {
            float rgb[3];
            CopyRgb(argb, rgb);
            auto& all = look.tints.try_emplace(FullName(name), std::array<float, 3>{1, 1, 1}).first->second;
            for (size_t i = 0; i < 3; ++i)
                all[i] *= rgb[i];
        }
    }

    inline std::array<float, 3> Rgb(uint32_t argb) {
        std::array<float, 3> out;
        CopyRgb(argb, out.data());
        return out;
    }

    // Puts the looks into the material of every block. `names` has one entry per block id.
    inline void ApplyTerrain(const TerrainLook& look, const std::vector<std::string>& names,
                             BlockRemapTable& table) {
        table.colors = look.colors;
        if (look.tints.empty() && look.waterOpacity == 1.0f && look.lavaOpacity == 1.0f &&
            look.lava == std::array<float, 3>{1, 1, 1})
            return;
        table.materials.resize(names.size());
        for (size_t id = 1; id < names.size(); ++id) {
            auto& material = table.materials[id];
            const auto& name = names[id];
            if (const auto tint = look.tints.find(name); tint != look.tints.end())
                material.tint = tint->second;
            if (name == "minecraft:water" || name == "minecraft:flowing_water") {
                material.opacity *= look.waterOpacity;
            } else if (name == "minecraft:lava" || name == "minecraft:flowing_lava") {
                material.opacity *= look.lavaOpacity;
                for (size_t i = 0; i < 3; ++i)
                    material.tint[i] *= look.lava[i];
            }
        }
        for (auto& id : table.map)
            if (id && table.Material(id).opacity == 0)
                id = 0;
    }

    inline bool ValidLiquid(const abi::LiquidStyle& style) {
        return std::isfinite(style.opacity) && style.opacity >= 0 && style.opacity <= 1 &&
               std::isfinite(style.fogStart) && std::isfinite(style.fogEnd);
    }

    // The fog of an eye inside the liquid.
    inline void StyleLiquidFog(const abi::LiquidStyle& style, FogState& fog) {
        if (style.clear) {
            ScaleFog(fog, 0);
            return;
        }
        if (style.customFog)
            CopyRgb(style.fogColor, &fog.color.x);
        if (style.fogStart >= 0)
            fog.environmentalStart = style.fogStart;
        if (style.fogEnd >= 0)
            fog.environmentalEnd = fog.skyEnd = fog.cloudEnd =
                std::max(style.fogEnd, fog.environmentalStart + 0.01f);
    }

    // One pass covers the hand together with the interface, so the interface alone cannot be graded.
    inline bool ValidGrade(const abi::ColorGrade& g) {
        const auto within = [](float value, float low, float high) {
            return std::isfinite(value) && value >= low && value <= high;
        };
        return within(g.hue, -36000, 36000) && within(g.hueSpeed, -3600, 3600) &&
               within(g.saturation, 0, 10) && within(g.brightness, 0, 10) && within(g.contrast, 0, 10) &&
               within(g.gamma, 0.05f, 20) && within(g.temperature, -1, 1) && within(g.vignette, 0, 1) &&
               within(g.vignetteSoftness, 0, 1) && within(g.bloom, 0, 1) && within(g.sharpen, 0, 4) &&
               within(g.grain, 0, 1) && within(g.chromatic, 0, 1) && within(g.pixelate, 0, 256) &&
               within(g.motionBlur, 0, 1) && (g.includeHand || !g.includeUi);
    }

    inline void StyleGrade(const abi::ColorGrade& g, FrameParams& params) {
        auto& out = params.modGrade;
        out.enabled = true;
        out.hand = g.includeHand;
        out.ui = g.includeUi;
        out.hue = glm::radians(static_cast<float>(
            std::fmod(static_cast<double>(g.hue) +
                          static_cast<double>(g.hueSpeed) * static_cast<double>(params.timeSeconds),
                      360.0)));
        out.saturation = g.saturation;
        out.brightness = g.brightness;
        out.contrast = g.contrast;
        out.gamma = g.gamma;
        out.temperature = g.temperature;
        CopyRgb(g.tint, out.tint);
        out.vignette = g.vignette;
        out.softness = g.vignetteSoftness;
        CopyRgb(g.vignetteColor, out.vignetteColor);
        out.sharpen = g.sharpen;
        out.grain = g.grain;
        out.chromatic = g.chromatic;
        out.pixelate = g.pixelate;
        // These two are effects of the game itself, which the stronger wish decides.
        params.bloom = std::max(params.bloom, g.bloom);
        params.motionBlur = std::max(params.motionBlur, g.motionBlur);
    }
}
