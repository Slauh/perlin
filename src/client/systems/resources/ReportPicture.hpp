#pragma once

#include "client/systems/resources/TextureLoader.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace perlin::report {
    // A picture as it goes with a report: smaller, and without anything the file said about its origin.
    struct Picture {
        std::shared_ptr<const std::string> jpeg;
        Texture preview;

        explicit operator bool() const {
            return jpeg != nullptr;
        }
    };

    inline constexpr size_t kPictureBytes = 2 * 1024 * 1024;

    Texture CopyCapture(uint32_t width, uint32_t height, uint32_t pitch, const uint8_t* bgra, bool flipY);
    // The average of the pixels that each new one covers. Never makes a picture larger.
    Texture Shrink(const Texture& picture, int longestSide);

    // These take a while. Run them in the background. The result is empty when it did not work.
    Picture PreparePicture(const Texture& picture);
    Picture LoadPicture(const std::string& path);
}
