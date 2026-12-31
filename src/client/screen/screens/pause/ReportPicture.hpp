#pragma once

#include "client/screen/screens/pause/ReportForm.hpp"
#include "client/systems/resources/ReportPicture.hpp"

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <string>

namespace perlin {
    class RenderContext;
}
namespace perlin::ui {
    class UiBackend;
}

namespace perlin::screen::report_form {
    // The page of the report form where one adds a picture: of the game as it looks without the menu, or
    // from a file.
    class PicturePage {
    public:
        using Clock = std::chrono::steady_clock;
        using Run = std::function<bool(std::function<void()>)>;
        enum class Target { None, Shoot, File, Remove, Done };

        struct Layout {
            Box frame, preview, shoot, file, remove, done;
            std::vector<std::string> notice;
            float headingTop = 0, noticeTop = 0;
        };

        bool open = false;

        const report::Picture& Picture() const {
            return picture;
        }
        void Remove();
        void Shoot();
        void Load(std::string path, const Run& run);
        // True while the menu has to stay away because the picture is taken.
        bool Hides(ui::UiBackend& screen, RenderContext* renderer, const Run& run, Clock::time_point now);
        // Takes over what became ready. Every frame of the page.
        void Update();
        bool Busy() const {
            return preparing.valid();
        }

        static Layout Arrange(int guiW, int guiH, bool hasPicture);
        static Target Find(const Layout& layout, float x, float y);
        ui::SceneDoc Draw(const Layout& layout, ui::UiBackend& screen, int guiW, int guiH);

    private:
        struct Capture {
            std::promise<Texture> done;
        };
        enum class Step { Idle, Hide, Wait };

        void Prepare(std::function<report::Picture()> job, const Run& run);

        report::Picture picture;
        std::string source; // of the preview, as the interface knows it
        std::string message;
        Step step = Step::Idle;
        Clock::time_point asked;
        std::future<Texture> captured;
        std::future<report::Picture> preparing;
    };
}
