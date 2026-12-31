#include "client/systems/replay/ClipOptions.hpp"

#include "util/JsonValue.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::replay {
    namespace {
        constexpr int kSides[] = {720, 1080, 2160};
        constexpr double kRates[] = {30, 60, 120};

        int LongSide(int side) {
            return side * 16 / 9;
        }
    }

    int ClipOptions::Width() const {
        const int side = kSides[static_cast<int>(quality)];
        return shape == Shape::Wide ? LongSide(side) : side;
    }

    int ClipOptions::Height() const {
        const int side = kSides[static_cast<int>(quality)];
        return shape == Shape::Tall ? LongSide(side) : side;
    }

    double ClipOptions::Fps() const {
        return kRates[std::clamp(rate, 0, kChoices - 1)];
    }

    int ClipOptions::BitrateKbps() const {
        constexpr double fullHd = 1920.0 * 1080.0, fullHdKbps = 10000, leastKbps = 6000;
        const double pixels = static_cast<double>(Width()) * Height();
        // Twice the pictures look alike, so they need half as much again.
        const double pictures = std::pow(1.5, rate);
        return static_cast<int>(std::max(leastKbps, fullHdKbps * pixels / fullHd) * pictures);
    }

    double ClipOptions::Megabytes(double seconds) const {
        constexpr double soundKbps = 192, kilobitsPerMegabyte = 8000;
        return (BitrateKbps() + (sound ? soundKbps : 0)) * std::max(0.0, seconds) / kilobitsPerMegabyte;
    }

    ExportConfig ClipOptions::Export(const ExportConfig& settings) const {
        ExportConfig config;
        config.outputDir = settings.outputDir;
        config.nameTemplate = settings.nameTemplate;
        config.width = Width();
        config.height = Height();
        config.fps = Fps();
        config.bitrateKbps = BitrateKbps();
        config.sound = sound;
        config.hideGui = !hud;
        config.range = RangeMode::InOut;
        return config;
    }

    std::string ClipOptions::ToJson() const {
        json::Value j = json::Value::MakeObject();
        j.Set("shape", json::Value(static_cast<int>(shape)));
        j.Set("quality", json::Value(static_cast<int>(quality)));
        j.Set("rate", json::Value(rate));
        j.Set("sound", json::Value(sound));
        j.Set("hud", json::Value(hud));
        return j.Dump(2);
    }

    ClipOptions ClipOptions::FromJson(const std::string& text) {
        ClipOptions options;
        json::Value j;
        std::string error;
        if (!json::Value::Parse(text, j, error) || !j.IsObject())
            return options;
        const auto choice = [&](const char* key, int fallback) {
            const json::Value* found = j.Find(key);
            const double value = found ? found->NumberOr(fallback) : fallback;
            return value >= 0 && value < kChoices ? static_cast<int>(value) : fallback;
        };
        options.shape = static_cast<Shape>(choice("shape", static_cast<int>(options.shape)));
        options.quality = static_cast<Quality>(choice("quality", static_cast<int>(options.quality)));
        options.rate = choice("rate", options.rate);
        if (const json::Value* sound = j.Find("sound"))
            options.sound = sound->BoolOr(true);
        if (const json::Value* hud = j.Find("hud"))
            options.hud = hud->BoolOr(true);
        return options;
    }
}
