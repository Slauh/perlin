#pragma once
#include "client/systems/replay/Timeline.hpp"

#include <array>

// What the editor calls things. A name fits into a button and the longer text into a list.
namespace perlin::replay {
    struct EditorWord {
        const char* name;
        const char* text;
    };

    inline constexpr std::array<EditorWord, 6> kEaseWords{{{"Smooth", "Smooth"},
                                                           {"Even", "Always the same"},
                                                           {"At once", "All at once"},
                                                           {"Faster", "Slow, then faster"},
                                                           {"Slower", "Fast, then slower"},
                                                           {"Soft", "Slow start and end"}}};
    constexpr const EditorWord& EaseWord(Interp interp) {
        return kEaseWords[static_cast<size_t>(interp)];
    }

    inline constexpr std::array<const char*, kShotCount> kShotTexts{
        "Fly: to the next shot", "Circle: around it", "Follow: behind the player", "Still: does not move",
        "Player: through the eyes"};
    constexpr const char* LookName(const CamKey& key) {
        return key.facesPlayer ? "Player" : key.shot == Shot::Circle ? "Spot" : "Ahead";
    }

    struct TextColor {
        const char* name;
        const char* color;
    };
    inline constexpr std::array<TextColor, kTextColorCount> kTextColors{{{"White", "#ffffff"},
                                                                         {"Yellow", "#ffd84a"},
                                                                         {"Green", "#80e65a"},
                                                                         {"Blue", "#6fb7ff"},
                                                                         {"Red", "#ff6b5e"},
                                                                         {"Pink", "#e59bff"}}};
    struct TextPlace {
        const char* name;
        float y;
    };
    inline constexpr std::array<TextPlace, 3> kTextPlaces{
        {{"Top", 0.12f}, {"Middle", 0.5f}, {"Bottom", 0.85f}}};
    constexpr const char* TextPlaceName(float y) {
        return kTextPlaces[y < 0.3f ? 0 : y < 0.7f ? 1 : 2].name;
    }

    inline constexpr std::array<EditorWord, 4> kPageNames{
        {{"Film", "Film"}, {"World", "World"}, {"Files", "Music and files"}, {"Keys", "Keys to press"}}};
    inline constexpr std::array<const char*, 4> kWeatherNames{"As it was", "Clear", "Rain", "Storm"};
    inline constexpr std::array<const char*, 3> kFogNames{"As it was", "Off", "Own"};
    inline constexpr std::array<const char*, 6> kFogColorNames{"As it was", "Cool",   "Sunset",
                                                               "Blue",      "Forest", "Purple"};
}
