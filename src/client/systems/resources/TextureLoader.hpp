#pragma once
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace perlin {
    struct TextureAnimation;
    struct TextureFrames;

    struct Texture {
        int width = 0;
        int height = 0;
        std::vector<unsigned char> pixels;
        // Set when a Java pack animates the picture. The pixels are then the whole sheet.
        std::shared_ptr<const TextureAnimation> animation;
        // Set when the pixels are one frame of a picture that plays.
        std::shared_ptr<const TextureFrames> frames;
    };

    bool LoadTexture(const std::string& path, Texture& out);
    // The size LoadTexture would give `path`, read from the image header without decoding pixels.
    bool ProbeTextureSize(const std::string& path, int& width, int& height);

    bool TextureSetColor(const std::string& jsonText, std::string& image, unsigned char rgba[4]);
    void MakeFlatTexture(const unsigned char rgba[4], int size, Texture& out);
    bool LoadTextureMemory(const unsigned char* data, size_t size, Texture& out);

    bool UpgradeLegacySkinTexture(Texture& skin);
}
