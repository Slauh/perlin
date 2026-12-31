#include "client/screen/screens/pause/ReportPicture.hpp"

#include "client/systems/gfx/RenderContext.hpp"
#include "client/systems/i18n/Lang.hpp"
#include "client/ui/PanelText.hpp"
#include "client/ui/SceneKit.hpp"
#include "client/ui/UiBackend.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace perlin::screen::report_form {
    namespace {
        namespace kit = ui::kit;
        using ui::panel_text::Text;

        constexpr float kMargin = 10, kHeading = 20, kRow = 20, kGap = 6, kLine = 10;
        constexpr auto kLongestCapture = std::chrono::seconds(3);

        const char* Failed() {
            return "That did not work. Try another picture.";
        }
    }

    void PicturePage::Remove() {
        picture = {};
        source.clear();
        message.clear();
    }

    void PicturePage::Shoot() {
        message.clear();
        step = Step::Hide;
        asked = Clock::now();
    }

    void PicturePage::Prepare(std::function<report::Picture()> job, const Run& run) {
        auto task = std::make_shared<std::packaged_task<report::Picture()>>(std::move(job));
        preparing = task->get_future();
        if (!run || !run([task] {
                (*task)();
            })) {
            preparing = {};
            message = Failed();
        }
    }

    void PicturePage::Load(std::string path, const Run& run) {
        message.clear();
        Prepare(
            [path = std::move(path)] {
                return report::LoadPicture(path);
            },
            run);
    }

    bool PicturePage::Hides(ui::UiBackend& screen, RenderContext* renderer, const Run& run,
                            Clock::time_point now) {
        if (step == Step::Idle)
            return false;
        if (!renderer || now - asked > kLongestCapture) {
            step = Step::Idle;
            captured = {};
            message = Failed();
            return false;
        }
        if (step == Step::Hide) {
            if (screen.HasOverlay())
                screen.ClearOverlay();
            // The menu can take a moment to fade away.
            if (screen.HasExitOverlay())
                return true;
            const auto capture = std::make_shared<Capture>();
            captured = capture->done.get_future();
            renderer->RequestFrameCapture(
                [capture](uint32_t w, uint32_t h, uint32_t pitch, const uint8_t* bgra, bool flipY) {
                    capture->done.set_value(report::CopyCapture(w, h, pitch, bgra, flipY));
                });
            step = Step::Wait;
            return true;
        }
        if (captured.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return true;
        step = Step::Idle;
        Texture shot;
        try {
            shot = captured.get();
        } catch (const std::future_error&) {
            message = Failed();
            return false;
        }
        Prepare(
            [shot = std::move(shot)] {
                return report::PreparePicture(shot);
            },
            run);
        return false;
    }

    void PicturePage::Update() {
        if (!preparing.valid() || preparing.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        auto ready = preparing.get();
        if (!ready) {
            message = Failed();
            return;
        }
        picture = std::move(ready);
        source.clear();
    }

    PicturePage::Layout PicturePage::Arrange(int guiW, int guiH, bool hasPicture) {
        constexpr float widest = 310, tallestPreview = 150, shortestPreview = 60;
        Layout l;
        const float screen = static_cast<float>(guiH);
        const float width = std::floor(std::min(widest, static_cast<float>(guiW) - 4 * kMargin));
        const float left = std::floor((static_cast<float>(guiW) - width) / 2);
        const float half = std::floor((width - kMargin) / 2);
        l.notice = {i18n::TrOr("perlin.report.picture.who", "Goes to the developers of Perlin."),
                    i18n::TrOr("perlin.report.picture.shows", "It can show names, chat and your place.")};
        const float others = kHeading + 2 * kRow + 3 * kGap + kLine * static_cast<float>(l.notice.size());
        const float preview =
            std::floor(std::clamp(screen - 2 * kMargin - others, shortestPreview, tallestPreview));
        const float height = others + preview;
        const float top = std::floor((screen - height) / 2);
        l.frame = {left - kMargin, top - kMargin, width + 2 * kMargin, height + 2 * kMargin};
        l.headingTop = top;
        l.preview = {left, top + kHeading, width, preview};
        l.shoot = {left, l.preview.y + preview + kGap, half, kRow};
        l.file = {left + width - half, l.shoot.y, half, kRow};
        l.noticeTop = l.shoot.y + kRow + kGap;
        const float bottom = top + height - kRow;
        l.done = hasPicture ? Box{left + width - half, bottom, half, kRow} : Box{left, bottom, width, kRow};
        if (hasPicture)
            l.remove = {left, bottom, half, kRow};
        return l;
    }

    PicturePage::Target PicturePage::Find(const Layout& layout, float x, float y) {
        const std::pair<const Box&, Target> boxes[] = {{layout.shoot, Target::Shoot},
                                                       {layout.file, Target::File},
                                                       {layout.remove, Target::Remove},
                                                       {layout.done, Target::Done}};
        for (const auto& [box, target] : boxes)
            if (box.Contains(x, y))
                return target;
        return Target::None;
    }

    ui::SceneDoc PicturePage::Draw(const Layout& l, ui::UiBackend& screen, int guiW, int guiH) {
        ui::SceneDoc doc;
        doc.scene.theme = ui::Theme::Options;
        ui::SceneBuilder scene(doc.scene.nodes);
        kit::Dim(scene, static_cast<float>(guiW), static_cast<float>(guiH), 122);
        const auto framed = [&](const Box& box, const char* border, const char* inside) {
            kit::Rect(scene, box.x, box.y, box.w, box.h, border);
            kit::Rect(scene, box.x + 1, box.y + 1, box.w - 2, box.h - 2, inside);
        };
        framed(l.frame, "#08090b", "#191b20ee");
        kit::Heading(scene, static_cast<float>(guiW), l.headingTop,
                     i18n::TrOr("perlin.report.picture.title", "Add a Picture"));
        framed(l.preview, "#47494f", "#0c0e11");
        const auto line = [&](float x, float y, float width, const std::string& text, const char* color) {
            Text(scene, static_cast<int>(x), static_cast<int>(y), static_cast<int>(width), text, color);
        };
        if (picture) {
            if (source.empty())
                source = screen.AddGalleryImage(picture.preview);
            const float room = l.preview.w - 2, tall = l.preview.h - 2;
            const float scale = std::min(room / static_cast<float>(picture.preview.width),
                                         tall / static_cast<float>(picture.preview.height));
            const float w = std::floor(static_cast<float>(picture.preview.width) * scale);
            const float h = std::floor(static_cast<float>(picture.preview.height) * scale);
            kit::Image(scene, l.preview.x + 1 + std::floor((room - w) / 2),
                       l.preview.y + 1 + std::floor((tall - h) / 2), w, h, source, "2");
        }
        const std::string note = Busy() ? i18n::TrOr("perlin.report.picture.busy", "One moment...")
                                 : !message.empty() ? message
                                 : !picture ? i18n::TrOr("perlin.report.picture.none", "No picture yet")
                                            : std::string();
        if (!note.empty())
            line(l.preview.x + 6, l.preview.y + 6, l.preview.w - 12, note,
                 message.empty() || Busy() ? "#a0a0a0" : "#ff5555");
        const auto button = [&](const char* id, const Box& box, const std::string& label, bool off = false) {
            if (box.w > 0)
                kit::Button(scene, id, box.x, box.y, box.w, kit::Plain(label), off);
        };
        button("reportshoot", l.shoot, i18n::TrOr("perlin.report.picture.shoot", "Take One Now"), Busy());
        button("reportfile", l.file, i18n::TrOr("perlin.report.picture.file", "Choose a File..."), Busy());
        for (size_t i = 0; i < l.notice.size(); ++i)
            line(l.preview.x, l.noticeTop + static_cast<float>(i) * kLine, l.preview.w, l.notice[i],
                 "#a0a0a0");
        button("reportremove", l.remove, i18n::TrOr("perlin.report.picture.remove", "Remove"));
        button("reportpicturedone", l.done, i18n::TrOr("gui.done", "Done"));
        return doc;
    }
}
