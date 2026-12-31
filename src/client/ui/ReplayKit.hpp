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

    namespace icon {
        inline constexpr const char* kBack = "mcres:ui/replay/back.png";
        inline constexpr const char* kCheck = "mcres:ui/replay/check.png";
        inline constexpr const char* kClip = "mcres:ui/replay/clip.png";
        inline constexpr const char* kDown = "mcres:ui/replay/down.png";
        inline constexpr const char* kEdit = "mcres:ui/replay/edit.png";
        inline constexpr const char* kEye = "mcres:ui/replay/eye.png";
        inline constexpr const char* kEyeOff = "mcres:ui/replay/eye_off.png";
        inline constexpr const char* kForward = "mcres:ui/replay/forward.png";
        inline constexpr const char* kKill = "mcres:ui/replay/kill.png";
        inline constexpr const char* kPause = "mcres:ui/replay/pause.png";
        inline constexpr const char* kPlay = "mcres:ui/replay/play.png";
        inline constexpr const char* kPlus = "mcres:ui/replay/plus.png";
        inline constexpr const char* kRewind = "mcres:ui/replay/rewind.png";
    }

    struct ButtonLook {
        const char* icon = nullptr;
        bool on = false, off = false, primary = false;
        int z = 12;
    };
    struct Segment {
        const char* label;
        float w;
    };

    void Fill(SceneBuilder& d, float x, float y, float w, float h, const std::string& color, int z);
    void Panel(SceneBuilder& d, float x, float y, float w, float h, int z, bool seeThrough = false);
    void Text(SceneBuilder& d, float x, float y, float w, const std::string& text,
              const char* color = kTextColor, const char* align = "left", int z = 11);
    void Icon(SceneBuilder& d, float x, float y, const char* picture, const char* color = kTextColor,
              int z = 11);
    SceneNode& Button(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
                      const std::string& label, const ButtonLook& look = {});
    // One choice of several. The buttons are "<id>:0", "<id>:1" and so on. Returns the right edge.
    float Choice(SceneBuilder& d, const std::string& id, float x, float y, float h,
                 std::span<const Segment> segments, int chosen, int z = 12);
    float ChoiceWidth(std::span<const Segment> segments);
    void Checkbox(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                  bool on, int z = 12);
    // A button that opens a list of choices.
    void Field(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
               const std::string& value, bool open, int z = 12);
    // The label and the value stand above the bar. Takes kSliderHeight.
    inline constexpr float kSliderHeight = 24;
    void Slider(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                const std::string& value, float fraction, int z = 12);
    // Ends with dots when the text is wider than `width`.
    std::string Fit(const std::string& text, float width);
    // The index of a button of Choice, or -1 when it belongs to something else.
    int ChosenOf(const std::string& pressed, const std::string& id);
}
