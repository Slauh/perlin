#pragma once
#include "client/ui/SceneKit.hpp"

#include <span>
#include <string>

// The parts that all replay screens are built from.
namespace perlin::ui::studio {
    // The colours of the settings.
    inline constexpr const char* kPanelColor = "#191b20";
    inline constexpr const char* kBackColor = "#0b0c0f";
    inline constexpr const char* kLineColor = "#2c2f36";
    inline constexpr const char* kEdgeColor = "#08090b";
    inline constexpr const char* kFieldColor = "#22252b";
    inline constexpr const char* kFieldRim = "#464952";
    inline constexpr const char* kTextColor = "#ffffff";
    inline constexpr const char* kDimColor = "#b2b6bd";
    inline constexpr const char* kGreen = "#80c65a";
    inline constexpr const char* kLightGreen = "#baff94";
    inline constexpr const char* kKillColor = "#ffd84a";

    // A picture of twelve by twelve. `left` and `width` say where something is drawn in it, so that it can
    // stand in the middle of a button. White ones take a colour, tiles have their own.
    struct Glyph {
        const char* picture;
        float left, width;
        bool tile = false;
    };
    namespace icon {
        inline constexpr Glyph kBack{"mcres:ui/replay/back.png", 2, 9};
        inline constexpr Glyph kBegin{"mcres:ui/replay/begin.png", 2, 7};
        inline constexpr Glyph kBehind{"mcres:ui/replay/behind.png", 2, 8};
        inline constexpr Glyph kCamera{"mcres:ui/replay/camera.png", 1, 10};
        inline constexpr Glyph kCheck{"mcres:ui/replay/check.png", 2, 8};
        inline constexpr Glyph kClip{"mcres:ui/replay/clip.png", 2, 7};
        inline constexpr Glyph kCopy{"mcres:ui/replay/copy.png", 1, 10};
        inline constexpr Glyph kDown{"mcres:ui/replay/down.png", 2, 7};
        inline constexpr Glyph kEdit{"mcres:ui/replay/edit.png", 2, 8};
        inline constexpr Glyph kExport{"mcres:ui/replay/export.png", 1, 10};
        inline constexpr Glyph kEye{"mcres:ui/replay/eye.png", 1, 10};
        inline constexpr Glyph kEyeOff{"mcres:ui/replay/eye_off.png", 1, 10};
        inline constexpr Glyph kFilm{"mcres:ui/replay/film.png", 1, 10};
        inline constexpr Glyph kFinish{"mcres:ui/replay/finish.png", 3, 7};
        inline constexpr Glyph kFolder{"mcres:ui/replay/folder.png", 1, 10};
        inline constexpr Glyph kForward{"mcres:ui/replay/forward.png", 2, 8};
        inline constexpr Glyph kGear{"mcres:ui/replay/gear.png", 1, 10};
        inline constexpr Glyph kKill{"mcres:ui/replay/kill.png", 2, 7};
        inline constexpr Glyph kLower{"mcres:ui/replay/lower.png", 2, 8};
        inline constexpr Glyph kMarker{"mcres:ui/replay/marker.png", 2, 7};
        inline constexpr Glyph kMinus{"mcres:ui/replay/minus.png", 2, 8};
        inline constexpr Glyph kPause{"mcres:ui/replay/pause.png", 3, 5};
        inline constexpr Glyph kPlay{"mcres:ui/replay/play.png", 4, 4};
        inline constexpr Glyph kPlayer{"mcres:ui/replay/player.png", 2, 8};
        inline constexpr Glyph kPlus{"mcres:ui/replay/plus.png", 2, 8};
        inline constexpr Glyph kRedo{"mcres:ui/replay/redo.png", 2, 9};
        inline constexpr Glyph kRewind{"mcres:ui/replay/rewind.png", 2, 8};
        inline constexpr Glyph kSave{"mcres:ui/replay/save.png", 1, 10};
        inline constexpr Glyph kTrash{"mcres:ui/replay/trash.png", 1, 9};
        inline constexpr Glyph kUndo{"mcres:ui/replay/undo.png", 1, 9};
        inline constexpr Glyph kUp{"mcres:ui/replay/up.png", 2, 8};
        inline constexpr Glyph kShotsTile{"mcres:ui/replay/tile_shots.png", 0, 12, true};
        inline constexpr Glyph kSpeedTile{"mcres:ui/replay/tile_speed.png", 0, 12, true};
        inline constexpr Glyph kTextTile{"mcres:ui/replay/tile_text.png", 0, 12, true};
        inline constexpr Glyph kPictureTile{"mcres:ui/replay/tile_picture.png", 0, 12, true};
        inline constexpr Glyph kDaylightTile{"mcres:ui/replay/tile_daylight.png", 0, 12, true};
        inline constexpr Glyph kFilmTile{"mcres:ui/replay/tile_film.png", 0, 12, true};
        inline constexpr Glyph kMusicTile{"mcres:ui/settings/audio.png", 0, 12, true};
        inline constexpr Glyph kVideoTile{"mcres:ui/settings/video_settings.png", 0, 12, true};
        inline constexpr Glyph kWorldTile{"mcres:ui/settings/world.png", 0, 12, true};
        inline constexpr Glyph kFilesTile{"mcres:ui/settings/resource_packs.png", 0, 12, true};
        inline constexpr Glyph kKeysTile{"mcres:ui/settings/keyboard_mouse.png", 0, 12, true};
    }

    struct ButtonLook {
        const Glyph* icon = nullptr;
        bool on = false, off = false, primary = false;
        bool left = false; // the text begins at the left instead of standing in the middle
        int z = 12;
    };
    struct Segment {
        const char* label;
        float w;
        const Glyph* icon = nullptr;
    };

    void Fill(SceneBuilder& d, float x, float y, float w, float h, const std::string& color, int z);
    void Panel(SceneBuilder& d, float x, float y, float w, float h, int z, bool seeThrough = false);
    void Text(SceneBuilder& d, float x, float y, float w, const std::string& text,
              const char* color = kTextColor, const char* align = "left", int z = 11);
    void Icon(SceneBuilder& d, float x, float y, const Glyph& glyph, const char* color = kTextColor,
              int z = 11);
    // Capitals and a line up to the end, like the parts of the settings.
    void Heading(SceneBuilder& d, float x, float y, float w, const std::string& text,
                 const char* color = kTextColor, int z = 11);
    float HeadingWidth(const std::string& text);
    // How wide the icon and the text of a button are together.
    float ContentWidth(const Glyph* glyph, const std::string& label);
    SceneNode& Button(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
                      const std::string& label, const ButtonLook& look = {});
    // One choice of several. The buttons are "<id>:0", "<id>:1" and so on. Returns the right edge.
    float Choice(SceneBuilder& d, const std::string& id, float x, float y, float h,
                 std::span<const Segment> segments, int chosen, int z = 12);
    float ChoiceWidth(std::span<const Segment> segments);
    // A text with a switch at its end. Takes kToggleHeight.
    inline constexpr float kToggleHeight = 16;
    void Toggle(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                bool on, int z = 12);
    // Opens a list of choices.
    void Field(SceneBuilder& d, const std::string& id, float x, float y, float w, float h,
               const std::string& value, bool open, const Glyph* glyph = nullptr, int z = 12);
    // Keys to press, one after another. Returns the right edge.
    float Keys(SceneBuilder& d, float x, float y, const std::string& keys, int z = 11);
    float KeysWidth(const std::string& keys);
    // The label and the value stand above the bar. Takes kSliderHeight.
    inline constexpr float kSliderHeight = 26, kSliderInset = 6;
    void Slider(SceneBuilder& d, const std::string& id, float x, float y, float w, const std::string& label,
                const std::string& value, float fraction, int z = 12);
    // Ends with dots when the text is wider than `width`.
    std::string Fit(const std::string& text, float width);
    // The index of a button of Choice, or -1 when it belongs to something else.
    int ChosenOf(const std::string& pressed, const std::string& id);
}
