#pragma once
#include "client/systems/replay/ExportConfig.hpp"

namespace perlin::replay {
    // The few choices of the save window. Everything else of an export has a sensible value of its own.
    struct ClipOptions {
        enum class Shape { Wide, Tall, Square };
        enum class Quality { Small, Sharp, Large };
        static constexpr int kChoices = 3;

        Shape shape = Shape::Wide;
        Quality quality = Quality::Sharp;
        int rate = 1; // 30, 60 or 120 pictures a second
        bool sound = true, hud = true;

        int Width() const;
        int Height() const;
        double Fps() const;
        int BitrateKbps() const;
        double Megabytes(double seconds) const;

        // Keeps the folder and the file name of the export settings.
        ExportConfig Export(const ExportConfig& settings) const;
        std::string ToJson() const;
        static ClipOptions FromJson(const std::string& text);
    };
}
