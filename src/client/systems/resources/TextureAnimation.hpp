#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace perlin {
    struct Texture;

    // Item models leave out pixels below this alpha.
    inline constexpr uint8_t kLeastItemAlpha = 26;

    // The frames of a Java Edition texture, from the ".png.mcmeta" file next to it.
    struct TextureAnimation {
        struct Step {
            int frame = 0;
            // The tick at which the step ends, counted from the start of the loop.
            uint64_t end = 0;
        };
        int width = 0, height = 0;
        int columns = 1;
        std::vector<Step> steps;
        bool interpolate = false;

        struct Sample {
            int current = 0, next = 0;
            uint64_t ticks = 1, subframe = 0;
            // Differs between samples that look different.
            uint64_t key = 0;
        };
        Sample At(uint64_t tick) const;

        // The first pixel of a frame in a sheet of the given width.
        size_t Offset(int frame, int sheetWidth) const {
            return (static_cast<size_t>(frame / columns) * static_cast<size_t>(height) *
                        static_cast<size_t>(sheetWidth) +
                    static_cast<size_t>(frame % columns) * static_cast<size_t>(width)) *
                   4;
        }
    };

    // Null when the text has no "animation" or the sheet has no whole frame.
    std::shared_ptr<const TextureAnimation> ParseTextureAnimation(const std::string& mcmeta, int sheetWidth,
                                                                  int sheetHeight);

    // Keeps every step as a tightly packed picture, so that a small texture can play on its own.
    struct TextureFrames {
        std::shared_ptr<const TextureAnimation> animation;
        std::vector<std::vector<uint8_t>> pixels;

        static std::shared_ptr<const TextureFrames> FromSheet(const Texture& sheet);
        // Writes the picture for a tick. False when `rgba` already had it.
        bool Write(uint64_t tick, std::vector<uint8_t>& rgba) const;
        // Whether a frame draws this pixel while the one beside it is clear or outside.
        bool Edge(int x, int y, int dx, int dy) const;
    };

    // Leaves one square or animated frame of a sheet in `texture`, and the others in its `frames`.
    void TakeFirstFrame(Texture& texture);
    // Java Edition advances every texture once per game tick.
    uint64_t TextureTick();
}
