#include "client/systems/resources/ReportPicture.hpp"

#include <stb_image_write.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace perlin::report {
    namespace {
        constexpr int kLongestSide = 1920, kPreviewSide = 480;

        std::string EncodeJpeg(const Texture& picture, int quality) {
            std::vector<uint8_t> rgb;
            rgb.reserve(picture.pixels.size() / 4 * 3);
            for (size_t i = 0; i + 3 < picture.pixels.size(); i += 4)
                rgb.insert(rgb.end(), picture.pixels.begin() + static_cast<ptrdiff_t>(i),
                           picture.pixels.begin() + static_cast<ptrdiff_t>(i) + 3);
            std::string jpeg;
            const auto append = [](void* out, void* bytes, int count) {
                static_cast<std::string*>(out)->append(static_cast<const char*>(bytes),
                                                       static_cast<size_t>(count));
            };
            if (!stbi_write_jpg_to_func(append, &jpeg, picture.width, picture.height, 3, rgb.data(), quality))
                jpeg.clear();
            return jpeg;
        }
    }

    Texture CopyCapture(uint32_t width, uint32_t height, uint32_t pitch, const uint8_t* bgra, bool flipY) {
        Texture out;
        if (!width || !height || !bgra || pitch < static_cast<uint64_t>(width) * 4)
            return out;
        out.width = static_cast<int>(width);
        out.height = static_cast<int>(height);
        out.pixels.resize(static_cast<size_t>(width) * height * 4);
        auto* to = out.pixels.data();
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* from = bgra + static_cast<size_t>(flipY ? height - 1 - y : y) * pitch;
            for (uint32_t x = 0; x < width; ++x, from += 4, to += 4) {
                to[0] = from[2];
                to[1] = from[1];
                to[2] = from[0];
                to[3] = 255;
            }
        }
        return out;
    }

    Texture Shrink(const Texture& picture, int longestSide) {
        const int longest = std::max(picture.width, picture.height);
        if (longest <= longestSide)
            return picture;
        const auto scaled = [&](int side) {
            return std::max(1, static_cast<int>(static_cast<int64_t>(side) * longestSide / longest));
        };
        Texture out;
        out.width = scaled(picture.width);
        out.height = scaled(picture.height);
        out.pixels.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4);
        const auto edge = [](int cell, int cells, int length) {
            return static_cast<int>(static_cast<int64_t>(cell) * length / cells);
        };
        size_t at = 0;
        for (int y = 0; y < out.height; ++y) {
            const int top = edge(y, out.height, picture.height);
            const int bottom = std::max(top + 1, edge(y + 1, out.height, picture.height));
            for (int x = 0; x < out.width; ++x) {
                const int left = edge(x, out.width, picture.width);
                const int right = std::max(left + 1, edge(x + 1, out.width, picture.width));
                uint32_t sum[4] = {};
                for (int row = top; row < bottom; ++row) {
                    const size_t line = static_cast<size_t>(row) * static_cast<size_t>(picture.width);
                    const auto* pixel = picture.pixels.data() + (line + static_cast<size_t>(left)) * 4;
                    for (int column = left; column < right; ++column, pixel += 4)
                        for (int c = 0; c < 4; ++c)
                            sum[c] += pixel[c];
                }
                const auto count = static_cast<uint32_t>((bottom - top) * (right - left));
                for (const uint32_t channel : sum)
                    out.pixels[at++] = static_cast<unsigned char>(channel / count);
            }
        }
        return out;
    }

    Picture PreparePicture(const Texture& picture) {
        const size_t expected = static_cast<size_t>(std::max(0, picture.width)) *
                                static_cast<size_t>(std::max(0, picture.height)) * 4;
        if (expected == 0 || picture.pixels.size() != expected)
            return {};
        const Texture sent = Shrink(picture, kLongestSide);
        for (const int quality : {88, 75, 55, 35}) {
            std::string jpeg = EncodeJpeg(sent, quality);
            if (jpeg.empty())
                return {};
            if (jpeg.size() <= kPictureBytes)
                return {std::make_shared<const std::string>(std::move(jpeg)), Shrink(sent, kPreviewSide)};
        }
        return {};
    }

    Picture LoadPicture(const std::string& path) {
        Texture picture;
        return LoadTexture(path, picture) ? PreparePicture(picture) : Picture{};
    }
}
