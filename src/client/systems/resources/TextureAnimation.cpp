#include "client/systems/resources/TextureAnimation.hpp"

#include "client/systems/resources/AnimationFrame.hpp"
#include "client/systems/resources/TextureLoader.hpp"
#include "util/Json.hpp"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <set>
#include <utility>

namespace perlin {
    TextureAnimation::Sample TextureAnimation::At(uint64_t tick) const {
        if (steps.empty())
            return {};
        const uint64_t at = tick % steps.back().end;
        const auto step = std::ranges::upper_bound(steps, at, {}, &Step::end);
        const uint64_t start = step == steps.begin() ? 0 : std::prev(step)->end;
        const auto following = std::next(step) == steps.end() ? steps.begin() : std::next(step);
        Sample sample{
            .current = step->frame, .next = following->frame, .ticks = step->end - start, .key = start};
        if (interpolate && sample.ticks > 1) {
            sample.subframe = at - start;
            sample.key = at;
        }
        return sample;
    }

    std::shared_ptr<const TextureAnimation> ParseTextureAnimation(const std::string& mcmeta, int sheetWidth,
                                                                  int sheetHeight) {
        constexpr int kLongestStep = 1 << 20;
        constexpr size_t kMostSteps = 1 << 16;
        const auto document = json::Document::Parse(mcmeta);
        const json::View section = json::Root(document)["animation"];
        if (sheetWidth <= 0 || sheetHeight <= 0 || !section.isObject())
            return nullptr;
        const auto number = [](const json::View& value, int fallback) {
            return value.isNumber() ? static_cast<int>(std::clamp(value.number(), -1.0, double(kLongestStep)))
                                    : fallback;
        };
        TextureAnimation out;
        // One missing side is the whole sheet's. With neither, frames are squares of the shorter side.
        const int side = std::min(sheetWidth, sheetHeight);
        const json::View width = section["width"], height = section["height"];
        out.width = number(width, height ? sheetWidth : side);
        out.height = number(height, width ? sheetHeight : side);
        if (out.width <= 0 || out.height <= 0 || out.width > sheetWidth || out.height > sheetHeight)
            return nullptr;
        out.columns = sheetWidth / out.width;
        const int frames = out.columns * (sheetHeight / out.height);
        const int usual = std::max(1, number(section["frametime"], 1));
        out.interpolate = section["interpolate"].boolean();
        uint64_t end = 0;
        const auto add = [&](int frame, int ticks) {
            if (frame < 0 || frame >= frames || ticks <= 0 || out.steps.size() >= kMostSteps)
                return;
            end += static_cast<uint64_t>(ticks);
            out.steps.push_back({frame, end});
        };
        for (const json::View entry : section["frames"].items())
            if (entry.isNumber())
                add(number(entry, -1), usual);
            else
                add(number(entry["index"], -1), number(entry["time"], usual));
        if (out.steps.empty())
            for (int frame = 0; frame < frames; ++frame)
                add(frame, usual);
        return out.steps.empty() ? nullptr : std::make_shared<const TextureAnimation>(std::move(out));
    }

    std::shared_ptr<const TextureFrames> TextureFrames::FromSheet(const Texture& sheet) {
        if (!sheet.animation || sheet.animation->steps.empty())
            return nullptr;
        const TextureAnimation& animation = *sheet.animation;
        if (sheet.pixels.size() < static_cast<size_t>(sheet.width) * sheet.height * 4)
            return nullptr;
        auto out = std::make_shared<TextureFrames>();
        out->animation = sheet.animation;
        const size_t row = static_cast<size_t>(animation.width) * 4;
        const int frames = animation.columns * (sheet.height / animation.height);
        out->pixels.resize(static_cast<size_t>(frames));
        std::set<int> used;
        for (const auto& step : animation.steps)
            used.insert(step.frame);
        for (const int frame : used) {
            auto& pixels = out->pixels[static_cast<size_t>(frame)];
            pixels.resize(row * static_cast<size_t>(animation.height));
            const uint8_t* from = sheet.pixels.data() + animation.Offset(frame, sheet.width);
            for (int y = 0; y < animation.height; ++y)
                std::copy_n(from + static_cast<size_t>(y) * sheet.width * 4, row,
                            pixels.data() + static_cast<size_t>(y) * row);
        }
        return out;
    }

    bool TextureFrames::Write(uint64_t tick, std::vector<uint8_t>& rgba) const {
        const auto sample = animation->At(tick);
        const auto& current = pixels[static_cast<size_t>(sample.current)];
        const auto& next = pixels[static_cast<size_t>(sample.next)];
        const bool hasPreviousFrame = rgba.size() == current.size();
        rgba.resize(current.size());
        return UpdateAnimationFrame(rgba.data(), current.data(), next.data(), current.size(), sample.ticks,
                                    sample.subframe) ||
               !hasPreviousFrame;
    }

    bool TextureFrames::Edge(int x, int y, int dx, int dy) const {
        return std::ranges::any_of(pixels, [&](const std::vector<uint8_t>& frame) {
            const auto drawn = [&](int px, int py) {
                return px >= 0 && py >= 0 && px < animation->width && py < animation->height &&
                       frame[(static_cast<size_t>(py) * animation->width + px) * 4 + 3] >= kLeastItemAlpha;
            };
            return !frame.empty() && drawn(x, y) && !drawn(x + dx, y + dy);
        });
    }

    void TakeFirstFrame(Texture& texture) {
        const size_t size = static_cast<size_t>(texture.width) * texture.height * 4;
        if (texture.width <= 0 || texture.height <= 0 || texture.pixels.size() < size)
            return;
        if (auto frames = TextureFrames::FromSheet(texture)) {
            texture.width = frames->animation->width;
            texture.height = frames->animation->height;
            texture.pixels.clear();
            frames->Write(0, texture.pixels);
            texture.frames = frames->animation->steps.size() > 1 ? std::move(frames) : nullptr;
        } else if (texture.height > texture.width && texture.height % texture.width == 0) {
            texture.pixels.resize(static_cast<size_t>(texture.width) * texture.width * 4);
            texture.height = texture.width;
        }
        texture.animation.reset();
    }

    uint64_t TextureTick() {
        constexpr auto kTick = std::chrono::milliseconds(50);
        return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch() / kTick);
    }
}
