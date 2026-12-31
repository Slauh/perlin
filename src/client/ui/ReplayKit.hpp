#pragma once
#include "client/ui/SceneKit.hpp"

#include <span>
#include <string>

// The parts that all replay screens are built from.
namespace perlin::ui::studio {
    inline constexpr const char* kPanelColor = "#1f2024";
    inline constexpr const char* kBackColor = "#17181b";
    inline constexpr const char* kLineColor = "#34363c";
    inline constexpr const char* kEdgeColor = "#0a0a0c";
    inline constexpr const char* kTextColor = "#ffffff";
    inline constexpr const char* kDimColor = "#a8abb3";
    inline constexpr const char* kGreen = "#80c65a";
    inline constexpr const char* kLightGreen = "#baff94";
    inline constexpr const char* kKillColor = "#ffd84a";

    struct ButtonLook {
        const char* icon = nullptr; // a picture of resources/ui/replay
        bool on = false, off = false, primary = false;
    };
    struct Segment {
        const char* label;
        float w;
    };

    void Fill(SceneBuilder& d, float x, float y, float w, float h, const std::string& color, int z);
    void Panel(SceneBuilder& d, float x, float y, float w, float h, int z, bool seeThrough = false);
    void Text(SceneBuilder& d, float x, float y, float w, const std::string& text,
              const char* color = kTextColor, const char* align = "left", int z = 11);
    void Icon(SceneBuilder& d, float x, float y, const char* name, const char* color = kTextColor,
              int z = 11);
    SceneNode& Button(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
                      const std::string& label, const ButtonLook& look = {});
    // One choice of several. The buttons are "<id>:0", "<id>:1" and so on. Returns the right edge.
    float Choice(SceneBuilder& d, const std::string& id, float x, float y, float h,
                 std::span<const Segment> segments, int chosen);
    float ChoiceWidth(std::span<const Segment> segments);
    void Checkbox(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                  bool on);
    // The index of a button of Choice, or -1 when it belongs to something else.
    int ChosenOf(const std::string& pressed, const std::string& id);
}
