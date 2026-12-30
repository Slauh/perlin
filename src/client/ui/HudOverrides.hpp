#pragma once

// What plugins change about the drawn HUD. The game never reads it. Used on the main thread only.

#include "client/ui/draw/Affine.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace perlin::ui {
    struct HudControlView {
        float dx = 0, dy = 0, scaleX = 1, scaleY = 1, alpha = 1, rotation = 0;
        uint32_t tint = 0xFFFFFFFF; // ARGB
        int layer = 0;
        bool hidden = false;
        bool operator==(const HudControlView&) const = default;
    };

    struct HudBarView {
        float value = -1;
        uint32_t color = 0xFFFFFFFF, background = 0xFFFFFFFF; // ARGB, white keeps the look of the game
        bool hideText = false;
        bool operator==(const HudBarView&) const = default;
    };

    struct HudScoreboardView {
        bool hideNumbers = false, custom = false;
        uint32_t background = 0, header = 0; // ARGB
        int maxLines = 0;
        bool operator==(const HudScoreboardView&) const = default;
    };

    struct HudTabView {
        std::string header, footer;
        int columns = 0;
        bool faces = true, latencyNumbers = false;
        bool operator==(const HudTabView&) const = default;
    };

    struct HudHotbarView {
        float selected = -1, scroll = 0, itemScale = 1, bob = 0;
        bool operator==(const HudHotbarView&) const = default;
    };

    struct HudOverrides {
        std::map<std::string, HudControlView, std::less<>> controls;
        std::map<std::string, std::string, std::less<>> texts;
        std::map<std::string, HudBarView, std::less<>> bars;
        std::optional<HudScoreboardView> scoreboard;
        std::optional<HudTabView> tab;
        std::optional<HudHotbarView> hotbar;
        bool record = false; // keep a list of the drawn controls

        bool Empty() const {
            return controls.empty() && texts.empty() && bars.empty() && !scoreboard && !tab && !hotbar &&
                   !record;
        }
        const HudControlView* Find(std::string_view id, std::string_view renderer) const;
        const HudBarView* Bar(std::string_view name) const;
        // Moves apply to the drawn batches, so they need no new scene.
        bool SameScene(const HudOverrides& other) const;
    };

    // Null while no plugin changes anything.
    const HudOverrides* CurrentHudOverrides();
    void SetHudOverrides(std::shared_ptr<const HudOverrides> next);

    // Scene boxes of the class "hud-view" carry this key. The transform is around the middle of `box`.
    inline constexpr std::string_view kHotbarSlotView = "hotbar item:";
    // "place:<degrees>:<alpha>" turns and fades a box by itself.
    inline constexpr std::string_view kPlacedView = "place:";
    struct HudViewState {
        draw::Affine transform;
        float alpha = 1;
    };
    HudViewState HudViewNow(const HudOverrides* overrides, std::string_view key, const draw::Box& box);

    // ARGB as a scene keeps it.
    std::string HudTint(uint32_t argb);

    struct HudControlSeen {
        std::string control, renderer, text;
        bool drawn = false;
        float x = 0, y = 0, width = 0, height = 0;
    };
    // Filled while a scene is built, when `record` is set.
    std::vector<HudControlSeen>& SeenHudControls();
    // The same for boss bars and the scoreboard, which stand in the layer of the server.
    std::vector<HudControlSeen>& SeenServerControls();
    uint64_t& SeenHudControlsVersion();
}
