#include "client/screen/screens/pause/options/SettingsIcons.hpp"
#include "client/screen/screens/pause/options/SettingsView.hpp"
#include "client/ui/GuiScale.hpp"
#include "client/ui/Scrollbar.hpp"
#include "client/ui/draw/Text.hpp"
#include "client/systems/config/ParticleDensity.hpp"

#include <gtest/gtest.h>

TEST(SettingsPanel, SearchMatchesFoldedText) {
    using namespace perlin::screen::settings;
    EXPECT_TRUE(Matches(Fold("  FPS max"), "Video Settings Max Framerate fps"));
    EXPECT_TRUE(Matches(Fold("anti alias"), "Quality Anti-aliasing"));
    EXPECT_TRUE(Matches(Fold("chat   size"), "Chat Text Size"));
    EXPECT_FALSE(Matches(Fold("audio size"), "Chat Text Size"));
    EXPECT_TRUE(Matches(Fold(""), "Anything"));
    EXPECT_TRUE(Matches(Fold("日本語"), "Language 日本語"));
    static_assert(int(Page::Resources) + 2 == int(Page::Storage));
    static_assert(int(Page::Storage) + 1 == int(Page::Developer));
    static_assert(int(Page::Developer) + 1 == int(Page::Perlin));
    static_assert(int(Page::Perlin) + 1 == int(Page::Profiles));
    EXPECT_EQ(tiles[int(Page::Developer)], "ui/settings/developer.png");
    EXPECT_EQ(tiles[int(Page::Mouse)], "ui/settings/keyboard_mouse.png");
    EXPECT_EQ(std::string_view(categories[int(Page::Resources)].group), "Content");
    EXPECT_EQ(std::string_view(categories[int(Page::Storage)].group), "System");
}

TEST(SettingsPanel, RenderDistanceStaysInThePanelUntilConfirmed) {
    using namespace perlin::screen;
    for (const int maximum : {16, 128}) {
        settings::State state;
        int applied = 8;
        OptionsModel model;
        model.panel = true;
        const auto refresh = [&] {
            model.rows.clear();
            model.RenderDistanceSlider(state, applied, 4, maximum);
        };
        refresh();
        model.rows.front().apply(0.0f, true);
        EXPECT_EQ(state.pendingRenderDistance, 2);
        model.rows.front().apply(1.0f, false);
        refresh();
        EXPECT_FLOAT_EQ(model.rows.front().fraction, 1.0f);
        EXPECT_TRUE(model.rows.front().value.starts_with(std::to_string(maximum)));
        EXPECT_EQ(applied, 8);

        for (const auto& [typed, chunks] : {std::pair<double, int>{11, 11}, {1, 2}, {300, maximum}}) {
            model.rows.front().setNumber(typed);
            EXPECT_EQ(state.pendingRenderDistance, chunks);
            EXPECT_EQ(applied, 8);
        }

        // A reload discards the panel, leaving autosave and the live session on the old distance.
        state = {};
        refresh();
        EXPECT_TRUE(model.rows.front().value.starts_with("8 "));
        model.rows.front().apply(1.0f, true);
        state.ApplyRenderDistance(applied);
        EXPECT_EQ(applied, maximum);
        EXPECT_FALSE(state.pendingRenderDistance);

        model.rows.front().apply(0.0f, true);
        state.pendingRenderDistance.reset();
        state.ApplyRenderDistance(applied);
        EXPECT_EQ(applied, maximum);

        model.panel = false;
        refresh();
        model.rows.front().apply(0.0f, true);
        EXPECT_EQ(applied, 2);
        EXPECT_FALSE(state.pendingRenderDistance);
    }
}

TEST(SettingsPanel, FrameLimitsRequireConfirmationAndAcceptTypedRates) {
    using namespace perlin::screen;
    settings::State state;
    OptionsModel model;
    bool sync = false;
    int fps = 0, away = 30;
    model.panel = true;
    const auto refresh = [&] {
        model.rows.clear();
        model.FrameRateControls(state, sync, fps, away, false);
    };
    refresh();
    ASSERT_EQ(model.rows.size(), 4u);
    model.rows[0].apply(0, true);
    ASSERT_TRUE(model.rows[2].setNumber);
    model.rows[2].setNumber(123);
    refresh();
    EXPECT_EQ(model.rows[2].value, "123 fps") << "a typed limit is not rounded to a step of the slider";
    model.rows[2].setNumber(3);
    model.rows[3].setNumber(100000);
    refresh();
    EXPECT_EQ(model.rows[2].value, "10 fps");
    EXPECT_EQ(model.rows[3].value, "240 fps");
    model.rows[2].setNumber(60);
    model.rows[3].setNumber(0);
    refresh();
    EXPECT_EQ(model.rows[2].value, "60 fps");
    EXPECT_EQ(model.rows[3].value, "Same as focused");
    EXPECT_FALSE(sync);
    EXPECT_EQ(fps, 0);
    EXPECT_EQ(away, 30);

    state.pendingLimits = {};
    refresh();
    EXPECT_EQ(model.rows[2].fraction, 1.f);
    EXPECT_EQ(model.rows[3].value, "30 fps");
    model.rows[0].apply(0, true);
    model.rows[2].setNumber(144);
    away = 15;
    state.pendingLimits.Apply(sync, fps, away);
    EXPECT_TRUE(sync);
    EXPECT_EQ(fps, 144);
    EXPECT_EQ(away, 15);
    EXPECT_FALSE(state.pendingLimits.foreground.has_value());

    refresh();
    model.rows[0].apply(0, true);
    model.rows[2].apply(1.f, true);
    state.pendingLimits.Apply(sync, fps, away);
    EXPECT_FALSE(sync);
    EXPECT_EQ(fps, 0);

    model.panel = false;
    refresh();
    ASSERT_EQ(model.rows.size(), 3u);
    model.rows[1].setNumber(75);
    EXPECT_EQ(fps, 75);
    model.rows[1].setNumber(-5);
    EXPECT_EQ(fps, 0);
    EXPECT_FALSE(state.pendingLimits.foreground.has_value());
}

TEST(SettingsPanel, TouchSensitivityKeepsEverySavedSpeed) {
    perlin::screen::OptionsModel model;
    float speed = 0;
    for (int percent = 10; percent <= 1000; ++percent) {
        speed = static_cast<float>(percent) / 100.0f;
        model.rows.clear();
        model.TouchSensitivitySlider(speed);
        model.rows.front().apply(model.rows.front().fraction, false);
        EXPECT_FLOAT_EQ(speed, static_cast<float>(percent) / 100.0f);
    }
    model.rows.front().apply(0, false);
    EXPECT_FLOAT_EQ(speed, 0.1f);
    model.rows.front().apply(1, false);
    EXPECT_FLOAT_EQ(speed, 10.0f);
}

TEST(SettingsPanel, FrameRateSlider) {
    using namespace perlin::screen::settings;
    for (int rate : {0, 5, 25, 50, 100, 125, 200}) {
        perlin::particle::Density density{rate};
        int emitted = 0;
        for (int i = 0; i < 100; ++i)
            emitted += density.Emit();
        EXPECT_EQ(emitted, rate);
        EXPECT_EQ(density.Emit(100), rate);
    }
}

TEST(SettingsPanel, PacksMoveAroundThePinnedPack) {
    using namespace perlin::screen::settings;
    State state;
    state.pendingResources = {"a", "b", "c"};
    state.MovePack(2, 0);
    EXPECT_EQ(state.pendingResources, (std::vector<std::string>{"c", "a", "b"}));
    state.MovePack(0, 3);
    state.MovePack(0, -1);
    EXPECT_EQ(state.pendingResources.front(), "c");
    state.MovePack(0, 2);
    EXPECT_EQ(state.pendingResources.back(), "c");
    const std::string art(perlin::programmerart::kFileName);
    state.pendingResources = {"a", art, "b"};
    perlin::programmerart::PinLast(state.pendingResources);
    EXPECT_EQ(state.MovableCount(), 2);
    state.MovePack(2, 0);
    state.MovePack(1, 2);
    EXPECT_EQ(state.pendingResources, (std::vector<std::string>{"a", "b", art}));
    state.MovePack(0, 1);
    EXPECT_EQ(state.pendingResources, (std::vector<std::string>{"b", "a", art}));
}

TEST(SettingsPanel, BackReturnsThroughTheShaderEditor) {
    using namespace perlin::screen::settings;
    State state;
    float depth = 0;
    state.shaderEditor = true;
    state.libraryScroll = 91;
    state.shaderPath = {{"Lighting", 23}, {"Shadows", 41}};
    state.Back(depth);
    EXPECT_EQ(depth, 41);
    EXPECT_TRUE(state.shaderEditor);
    EXPECT_EQ(state.shaderPath.size(), 1);
    state.Back(depth);
    EXPECT_EQ(depth, 23);
    EXPECT_TRUE(state.shaderEditor);
    EXPECT_TRUE(state.shaderPath.empty());
    state.Back(depth);
    EXPECT_EQ(depth, 91);
    EXPECT_FALSE(state.shaderEditor);
}

TEST(SettingsPanel, BackRestoresTheSearch) {
    using namespace perlin::screen::settings;
    State state;
    float scroll = 54;
    state.search = "pack";
    state.Open(Page::Resources, scroll);
    EXPECT_EQ(scroll, 0);
    EXPECT_TRUE(state.back);
    state.Back(scroll);
    EXPECT_EQ(state.search, "pack");
    EXPECT_EQ(Popup::Place(0, 100, 20, 26, 0, 0).visible, 0);
    EXPECT_EQ(state.page, Page::Video);
    EXPECT_EQ(scroll, 54);
    EXPECT_FALSE(state.back);
}

TEST(SettingsPanel, StorageKeepsItsSelectionWhileShown) {
    using namespace perlin::screen::settings;
    State state;
    EXPECT_FALSE(state.ShowsStorage());
    float scroll = 0;
    state.Open(Page::Storage, scroll);
    EXPECT_TRUE(state.ShowsStorage());
    state.search = "cache";
    EXPECT_FALSE(state.ShowsStorage());
}

TEST(SettingsPanel, LayoutFitsEveryScreen) {
    using namespace perlin::screen::settings;
    for (int i = 0; i < count; ++i) {
        auto icon = Icon(i);
        EXPECT_EQ(icon.width, 12);
        EXPECT_EQ(icon.height, 12);
        EXPECT_EQ(icon.pixels.size(), 576);
        for (int j = 0; j < i; ++j)
            EXPECT_NE(Icon(j).pixels, icon.pixels);
    }
    for (const int w : {320, 426, 640, 960, 1920}) {
        Layout l(w, w * 9 / 16);
        for (int row : {l.top + 2, l.top + l.viewport() / 2, l.bottom - 26})
            for (int total : {1, 3, 8, 100}) {
                auto popup = Popup::Place(l.top + 2, l.bottom - 2, row, 26, total, 200);
                EXPECT_GE(popup.y, l.top + 2);
                EXPECT_LE(popup.y + Popup::step * popup.visible, l.bottom - 2);
                EXPECT_EQ(popup.first + popup.visible, total);
                EXPECT_GE(popup.first, 0);
            }
        EXPECT_LT(l.slider, l.control);
        EXPECT_GT(l.slider, 12);
        auto below = Popup::Place(0, 200, 10, 20, 3, 0);
        auto above = Popup::Place(0, 200, 170, 20, 3, 0);
        EXPECT_EQ(below.y, 30);
        EXPECT_EQ(above.y + above.visible * Popup::step, 170);
        EXPECT_GT(l.viewport(), 0);
        EXPECT_GT(l.slider, 8);
        EXPECT_LE(l.left + std::max(l.button, 62), l.right - 3 * l.button - 8);
        for (int i = 0; i < count; ++i) {
            EXPECT_TRUE(*categories[i].name);
            if (i)
                EXPECT_GE(l.nav[i], l.nav[i - 1] + l.step);
            l.Add(true);
            l.Add(false);
            l.Add(false, 60);
        }
        EXPECT_EQ(l.height, l.firstHead + (count - 1) * l.head + count * (l.line + 60));
        EXPECT_EQ(l.nav.back() + l.step + l.inset, l.sideHeight);
        const float max = l.height - l.viewport();
        auto bar = perlin::ui::MakeScrollbar(l.right - 6, l.top + 2, l.viewport(), l.height, 0, max, 12, 5);
        EXPECT_TRUE(bar.Contains(bar.x + 1, bar.thumbY + 1));
        EXPECT_EQ(bar.ScrollFor(l.bottom, bar.Grab(bar.top)), max);
        EXPECT_EQ(bar.ScrollFor(l.top, 1), 0);
    }
}

namespace {
    using perlin::screen::OptRow;
    namespace panel = perlin::screen::settings;

    float Measure(std::string_view text) {
        static const auto face = perlin::ui::draw::FaceFromFamily("minecraft", 8, false, false);
        return perlin::ui::draw::ExactStringWidth(face, text);
    }
    struct Size {
        int w, h;
    };
    // GUI units, from phones and the smallest window to 1080p at scale 2.
    constexpr Size sizes[] = {{320, 180}, {320, 240}, {427, 240}, {480, 270},
                              {568, 320}, {640, 360}, {960, 540}};

    OptRow Slider(std::string label, std::string value) {
        return {std::move(label), std::move(value), .5f, nullptr};
    }
    std::vector<OptRow> EveryKindOfRow() {
        std::vector<OptRow> rows;
        rows.push_back(OptRow("Graphics", "", -1, nullptr, true));
        rows.push_back(Slider("Maximale Bildwiederholrate im Hintergrund", "Unbegrenzt"));
        rows.push_back(Slider("Bulan\u0131kl\u0131k", "50%"));
        rows.push_back(
            OptRow("Ayn\u0131 anda y\u00fcklenen b\u00f6l\u00fcmler ve \u0131\u015f\u0131kland\u0131rma",
                   "ON", -1, nullptr));
        rows.back().toggle = true;
        rows.push_back(OptRow("Graphics API", "Vulkan", -1, nullptr));
        rows.back().items = {"Vulkan", "OpenGL"};
        rows.back().note = "Restart to apply.";
        rows.push_back(OptRow("Shader error", "", -1, nullptr));
        rows.back().note = "composite1.fsh: 214: 'texture2DLod' : no matching overloaded function found";
        rows.back().alert = true;
        rows.push_back(OptRow("Linke Maustaste gedr\u00fcckt halten", "Mouse Button 4", -1, nullptr));
        rows.back().clearKey = rows.back().resetKey = [] {};
        rows.push_back(OptRow("A resource pack with a very long name indeed", "Disable", -1, nullptr));
        rows.back().icon = "textures/blocks/stone";
        rows.back().packIndex = 0;
        rows.push_back(OptRow("ComplementaryReimagined_r5.4.zip", "Select", -1, nullptr));
        rows.back().selection = true;
        rows.back().configure = [] {};
        for (const int order : {-1, 1}) {
            rows.push_back(
                OptRow("A resource pack with subpacks", order < 0 ? "Enable" : "Disable", -1, nullptr));
            rows.back().icon = "textures/blocks/stone";
            rows.back().packIndex = order;
            rows.back().configure = [] {};
        }
        return rows;
    }

    std::string TextsOf(const std::vector<perlin::ui::SceneNode>& nodes) {
        std::string all;
        for (const auto& node : nodes) {
            for (const auto& run : node.runs)
                all += run.text + " ";
            all += TextsOf(node.children);
        }
        return all;
    }

    int ImagesOf(const std::vector<perlin::ui::SceneNode>& nodes, std::string_view image) {
        int count = 0;
        for (const auto& node : nodes)
            count += (node.src == image) + ImagesOf(node.children, image);
        return count;
    }
}

TEST(SettingsPanel, PanelFollowsTheGuiScaleAndTheWindow) {
    struct Drawn {
        int scale;
        panel::Layout l;
    };
    const auto at = [](int w, int h, int option) {
        const int scale = perlin::ui::JavaGuiScale(w, h, option);
        return Drawn{scale, panel::Layout(perlin::ui::ScaledGuiExtent(w, scale),
                                          perlin::ui::ScaledGuiExtent(h, scale))};
    };
    const auto rows = [](const Drawn& d) {
        return d.l.viewport() / d.l.line;
    };
    constexpr Size windows[] = {{640, 480},  {854, 480},   {1024, 600},  {1280, 720},
                                {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
    for (const auto [w, h] : windows)
        for (int option : {0, 1, 2, 3, 4}) {
            const auto d = at(w, h, option);
            const auto& l = d.l;
            SCOPED_TRACE(std::to_string(w) + "x" + std::to_string(h) + " at " + std::to_string(option));
            EXPECT_GE(l.left, 0);
            EXPECT_LE(l.right * d.scale, w);
            EXPECT_LE((l.footer + 20) * d.scale, h);
            EXPECT_LT(l.End(), l.right);
            EXPECT_GE(rows(d), 5);
            // A row was 26 units, or 34 with its description below the title.
            EXPECT_GE(l.line, 26);
            EXPECT_LE(l.line, 34);
        }
    // Every step of the GUI Scale setting that the window allows makes the panel larger.
    for (const auto [w, h] : {Size{1920, 1080}, Size{2560, 1440}})
        for (int option = 2; option <= 4; ++option) {
            const auto less = at(w, h, option - 1), more = at(w, h, option);
            EXPECT_EQ(more.scale, option);
            EXPECT_GT(more.l.line * more.scale, less.l.line * less.scale);
            EXPECT_GT(more.l.step * more.scale, less.l.step * less.scale);
            EXPECT_LT(rows(more), rows(less));
        }
    // At one setting a larger window has roomier rows, and more of them.
    for (size_t i = 1; i < std::size(windows); ++i) {
        const auto less = at(windows[i - 1].w, windows[i - 1].h, 2), more = at(windows[i].w, windows[i].h, 2);
        EXPECT_GE(more.l.line, less.l.line);
        EXPECT_GE(more.l.pad, less.l.pad);
        EXPECT_GE(rows(more), rows(less));
    }
    EXPECT_GT(rows(at(1920, 1080, 2)), rows(at(1280, 720, 2)));
}

TEST(SettingsPanel, SidebarNamesFit) {
    for (const auto [w, h] : sizes) {
        const panel::Layout l(w, h);
        for (const auto& category : panel::categories)
            EXPECT_LE(Measure(category.name), l.split - l.left - 8 - l.NavText())
                << w << ' ' << category.name;
    }
}

TEST(SettingsPanel, TitlesAreNeverCutOff) {
    for (const auto [w, h] : sizes) {
        panel::View v(w, h);
        auto rows = EveryKindOfRow();
        v.Arrange(rows);
        EXPECT_GE(v.layout.TextX(), v.layout.start + v.layout.pad);
        for (int i = 1; i < int(rows.size()); ++i) {
            const auto& r = rows[i];
            const int width = v.ControlLeft(r) - v.TitleX(r);
            std::string joined;
            for (const auto& line : r.titleLines) {
                EXPECT_LE(Measure(line), width) << w << ' ' << r.label;
                joined += line;
            }
            std::string title = r.packIndex < 0 ? r.label : std::to_string(r.packIndex + 1) + ". " + r.label;
            std::erase(title, ' ');
            std::erase(joined, ' ');
            EXPECT_EQ(joined, title) << w;
            EXPECT_LE(v.ControlLeft(r), v.layout.End());
            int text = int(r.titleLines.size() + r.noteLines.size()) * 11 + (v.Stacked(r) ? 22 : 0);
            EXPECT_GE(v.Height(i), text + 4) << w << ' ' << r.label;
            EXPECT_GE(v.Height(i), v.layout.line);
        }
    }
}

TEST(SettingsPanel, PacksWithChoicesHaveAGear) {
    for (const auto [w, h] : sizes) {
        panel::View v(w, h);
        perlin::screen::OptionsModel model;
        model.rows = EveryKindOfRow();
        v.Arrange(model.rows);
        for (const auto& r : model.rows)
            if (v.Gear(r)) {
                EXPECT_LE(v.GearOffset(r), v.ToolsWidth()) << "the gear lies in the row at " << w;
                EXPECT_GE(v.GearOffset(r) - v.gear, r.packIndex < 0 ? v.packButton : v.packTools)
                    << "the gear covers no other button";
                if (!v.Stacked(r))
                    EXPECT_LE(v.ControlLeft(r), v.layout.End() - v.GearOffset(r));
            }
        std::vector<perlin::ui::SceneNode> nodes;
        perlin::ui::SceneBuilder builder(nodes);
        v.layout.bottom = v.layout.top + v.layout.height + 4;
        panel::DrawRows(builder, model, panel::State{}, v);
        EXPECT_EQ(ImagesOf(nodes, "textures/ui/settings_glyph_color_2x"), 2) << w;
    }
}

TEST(SettingsPanel, DescriptionsTakeNoRoomInTheList) {
    for (const auto [w, h] : sizes) {
        panel::View plain(w, h), described(w, h);
        auto a = EveryKindOfRow(), b = EveryKindOfRow();
        for (auto& r : b)
            r.description = std::string(400, 'x') + " a long description";
        plain.Arrange(a);
        described.Arrange(b);
        EXPECT_EQ(plain.layout.row, described.layout.row);
        EXPECT_EQ(plain.layout.height, described.layout.height);
        // A note, unlike a description, has to be on the page.
        EXPECT_FALSE(a[4].noteLines.empty());
        EXPECT_FALSE(a[5].noteLines.empty());
    }
}

TEST(SettingsPanel, WrappedTextKeepsEveryWord) {
    const auto width = [](std::string_view s) {
        return float(s.size());
    };
    using Lines = std::vector<std::string>;
    EXPECT_EQ(panel::WrapLines("one two three", 7, 9, width), (Lines{"one two", "three"}));
    EXPECT_EQ(panel::WrapLines("one\ntwo", 20, 9, width), (Lines{"one", "two"}));
    EXPECT_EQ(panel::WrapLines("abcdefgh ij", 3, 9, width), (Lines{"abc", "def", "gh", "ij"}));
    EXPECT_EQ(panel::WrapLines("one two three four", 8, 2, width), (Lines{"one two", "three..."}));
    EXPECT_TRUE(panel::WrapLines("", 5, 3, width).empty());
    // A character is never split, however narrow the row is.
    EXPECT_EQ(panel::WrapLines("\u0131\u015f\u0131k", 1, 9, width),
              (Lines{"\u0131", "\u015f", "\u0131", "k"}));
}

TEST(SettingsPanel, HintBoxStaysOnScreenAndOffTheRow) {
    std::string endless;
    while (endless.size() < 1000)
        endless += "description ";
    const std::string longest =
        "When Perlin crashes, the next start sends us perlin.log of the crashed session with your system, "
        "graphics card and game version. The log contains your player name, server addresses, chat and "
        "commands. We delete reports after 90 days.";
    for (const auto& text : {std::string("Short."), longest, endless}) {
        for (const auto [w, h] : sizes) {
            const panel::View v(w, h);
            const auto& l = v.layout;
            for (int top = l.top; top + l.line <= l.bottom; top += 3) {
                const int bottom = top + l.line;
                const auto box = panel::HintBox::Place(text, top, bottom, l.TextX() - panel::HintBox::padX,
                                                       v.ControlX() - 8, w, h, l.margin, Measure);
                EXPECT_FALSE(box.lines.empty());
                EXPECT_GE(box.x, l.margin);
                EXPECT_LE(box.x + box.w, w - l.margin);
                EXPECT_GE(box.y, l.margin);
                EXPECT_LE(box.y + box.h, h - l.margin);
                EXPECT_TRUE(box.y >= bottom || box.y + box.h <= top) << w << 'x' << h << ' ' << top;
                for (const auto& line : box.lines)
                    EXPECT_LE(Measure(line), box.w - 2 * panel::HintBox::padX);
                // The longest description Perlin ships is shown in full.
                if (text != endless && h >= 240)
                    EXPECT_NE(box.lines.back().substr(std::max<size_t>(3, box.lines.back().size()) - 3),
                              "...")
                        << w << 'x' << h << ' ' << top;
            }
        }
    }
}

TEST(SettingsPanel, HintBoxFollowsThePointer) {
    const std::string text =
        "Synchronizes frames to prevent screen tearing. Turn it off for the lowest delay.";
    for (const auto [w, h] : sizes) {
        const int margin = panel::View(w, h).layout.margin;
        const auto at = [&](int x, int y) {
            return panel::HintBox::Follow(text, x, y, w, h, margin, Measure);
        };
        const auto first = at(margin, margin);
        for (int y = 0; y <= h; y += 7) {
            for (int x = 0; x <= w; x += 7) {
                const auto box = at(x, y);
                EXPECT_EQ(box.lines, first.lines);
                EXPECT_GE(box.x, margin);
                EXPECT_LE(box.x + box.w, w - margin);
                EXPECT_GE(box.y, margin);
                EXPECT_LE(box.y + box.h, h - margin);
                // Never under the pointer, or it would hide what it points at.
                const bool beside = x < box.x || x >= box.x + box.w || y < box.y || y >= box.y + box.h;
                EXPECT_TRUE(beside) << w << 'x' << h << " at " << x << ',' << y;
            }
        }
        const auto start = at(margin + 5, margin + 5), moved = at(margin + 8, margin + 9);
        EXPECT_EQ(moved.x - start.x, 3);
        EXPECT_EQ(moved.y - start.y, 4);
    }
}

namespace {
    using Hint = panel::RowHint;
    using std::chrono::milliseconds;
    const Hint::Clock::time_point start{std::chrono::hours(1)};
}

TEST(SettingsPanel, SearchFindsDescriptionsAndNotes) {
    OptRow row("Use VSync", "ON", -1, nullptr);
    row.category = panel::Page::Quality;
    row.section = "Display";
    row.description = "Synchronizes frames to prevent screen tearing.";
    row.note = "Restart to apply.";
    const auto found = [&](const char* text) {
        return row.Matches(panel::Fold(text));
    };
    EXPECT_TRUE(found(""));
    EXPECT_TRUE(found("vsync"));
    EXPECT_TRUE(found("Tearing"));
    EXPECT_TRUE(found("screen display"));
    EXPECT_TRUE(found("restart"));
    // The page and its group.
    EXPECT_TRUE(found("graphics quality"));
    EXPECT_FALSE(found("particles"));
}

TEST(SettingsPanel, HintWaitsForThePointerToRest) {
    Hint hint;
    // The menu opened with the pointer already on a row.
    hint.Update(start, {.row = "a", .x = 5, .y = 5});
    hint.Update(start + milliseconds(900), {.row = "a", .x = 5, .y = 5});
    EXPECT_EQ(hint.Shown(), "");
    auto now = start + milliseconds(1000);
    // Crossing rows faster than the delay shows nothing.
    for (int i = 0; i < 20; ++i, now += milliseconds(100)) {
        hint.Update(now, {.row = i % 2 ? "a" : "b", .x = 5, .y = 10.f + i});
        EXPECT_EQ(hint.Shown(), "");
    }
    hint.Update(now, {.row = "c", .x = 5, .y = 50});
    EXPECT_EQ(hint.Due(), now + Hint::delay);
    hint.Update(now + Hint::delay - milliseconds(1), {.row = "c", .x = 5, .y = 51});
    EXPECT_EQ(hint.Shown(), "");
    hint.Update(now + Hint::delay, {.row = "c", .x = 5, .y = 52});
    EXPECT_EQ(hint.Shown(), "c");
    EXPECT_EQ(hint.Due(), Hint::Clock::time_point::max());
    // Moving within the row, or using its control, keeps it.
    hint.Update(now + milliseconds(500), {.row = "c", .x = 90, .y = 52, .press = true, .down = true});
    EXPECT_EQ(hint.Shown(), "c");
    hint.Update(now + milliseconds(600), {.row = "d", .x = 90, .y = 70});
    EXPECT_EQ(hint.Shown(), "");
}

TEST(SettingsPanel, HintHidesWhileScrollingAndDragging) {
    Hint hint;
    const auto show = [&] {
        hint = {};
        hint.Update(start, {});
        hint.Update(start, {.row = "a", .x = 1});
        hint.Update(start + Hint::delay, {.row = "a", .x = 1});
        EXPECT_EQ(hint.Shown(), "a");
    };
    const auto later = start + Hint::delay * 2;
    show();
    hint.Update(later, {.row = "a", .x = 1, .scroll = 22});
    EXPECT_EQ(hint.Shown(), "");
    show();
    hint.Update(later, {.row = "a", .x = 1, .down = true, .blocked = true});
    EXPECT_EQ(hint.Shown(), "");
    show();
    hint.Update(later, {});
    EXPECT_EQ(hint.Shown(), "");
}

TEST(SettingsPanel, TouchAsksForTheHint) {
    const auto at = [](std::string row, bool press, bool down, bool label, bool whole = false) {
        return Hint::Pointer{.row = std::move(row),
                             .touch = true,
                             .press = press,
                             .down = down,
                             .label = label,
                             .whole = whole};
    };
    Hint hint;
    // The pointer stays where the last touch ended. That is not a request.
    EXPECT_FALSE(hint.Update(start, at("a", false, false, true)));
    EXPECT_FALSE(hint.Update(start + Hint::delay * 3, at("a", false, false, true)));
    EXPECT_EQ(hint.Shown(), "");
    EXPECT_FALSE(hint.Update(start, at("a", true, true, true)));
    EXPECT_FALSE(hint.Update(start, at("a", false, false, true)));
    EXPECT_EQ(hint.Shown(), "a");
    // Another title replaces it, a control or an empty place hides it, the same title closes it.
    hint.Update(start, at("b", true, true, true));
    EXPECT_EQ(hint.Shown(), "b");
    hint.Update(start, at("b", true, true, false));
    EXPECT_EQ(hint.Shown(), "");
    hint.Update(start, at("b", true, true, true));
    hint.Update(start, at("", true, true, false));
    EXPECT_EQ(hint.Shown(), "");
    hint.Update(start, at("b", true, true, true));
    hint.Update(start, at("b", true, true, true));
    EXPECT_EQ(hint.Shown(), "");
}

TEST(SettingsPanel, TouchRunsARowWithoutAControlOnlyAsATap) {
    const auto at = [](bool press, bool down, std::string row = "run") {
        return Hint::Pointer{
            .row = std::move(row), .touch = true, .press = press, .down = down, .label = true, .whole = true};
    };
    Hint hint;
    EXPECT_FALSE(hint.Update(start, at(true, true)));
    EXPECT_FALSE(hint.Update(start + milliseconds(50), at(false, true)));
    EXPECT_TRUE(hint.Update(start + milliseconds(100), at(false, false)));
    EXPECT_FALSE(hint.Update(start + milliseconds(120), at(false, false)));
    // Held: explains, and lifting runs nothing.
    EXPECT_FALSE(hint.Update(start, at(true, true)));
    EXPECT_FALSE(hint.Update(start + Hint::delay, at(false, true)));
    EXPECT_EQ(hint.Shown(), "run");
    EXPECT_FALSE(hint.Update(start + Hint::delay * 2, at(false, false)));
    EXPECT_EQ(hint.Shown(), "run");
    // Slid off the row, or turned into a scroll: runs nothing.
    hint.Hide();
    EXPECT_FALSE(hint.Update(start, at(true, true)));
    EXPECT_FALSE(hint.Update(start + milliseconds(50), at(false, true, "")));
    EXPECT_FALSE(hint.Update(start + milliseconds(100), at(false, false)));
}

TEST(SettingsPanel, HoveredRowIsExplained) {
    panel::View v(640, 360);
    auto rows = EveryKindOfRow();
    rows[2].description = "Blurs the world behind menus.";
    v.Arrange(rows);
    Hint hint;
    const float x = v.layout.TextX() + 4.f, y = v.RowY(2) + 5.f;
    v.Explain(hint, rows, start, {});
    v.hover = 2;
    v.Explain(hint, rows, start, {.x = x, .y = y});
    EXPECT_EQ(v.hint, -1);
    v.Explain(hint, rows, start + Hint::delay, {.x = x, .y = y});
    EXPECT_EQ(v.hint, 2);
    // The hint moves with the mouse, but not with a finger.
    EXPECT_EQ(v.pointer, std::pair(int(x), int(y)));
    v.Explain(hint, rows, start + Hint::delay, {.x = x + 6, .y = y + 1});
    EXPECT_EQ(v.pointer, std::pair(int(x) + 6, int(y) + 1));
    Hint finger;
    v.Explain(finger, rows, start, {.x = x, .y = y, .touch = true, .press = true, .down = true});
    EXPECT_EQ(v.hint, 2);
    EXPECT_FALSE(v.pointer);
    v.hover = 1; // has no description
    v.Explain(hint, rows, start + Hint::delay * 2, {.x = x, .y = y - 30});
    EXPECT_EQ(v.hint, -1);
    // On touch the title explains and the control works.
    v.hover = 2;
    EXPECT_TRUE(v.Asks(rows, x, y));
    EXPECT_FALSE(v.Asks(rows, v.ControlX() + 1.f, y));
    v.hover = 1;
    EXPECT_FALSE(v.Asks(rows, x, y));

    // Drawing the hint adds nodes on top and changes nothing else.
    panel::State state;
    perlin::screen::OptionsModel model;
    model.rows = std::move(rows);
    v.hover = 2;
    auto draw = [&] {
        perlin::ui::SceneDoc doc;
        perlin::ui::SceneBuilder b(doc.scene.nodes);
        panel::DrawRows(b, model, state, v);
        panel::DrawHint(b, model, v, 640, 360);
        return doc;
    };
    const auto before = draw();
    v.hint = 2;
    const auto after = draw();
    ASSERT_GT(after.scene.nodes.size(), before.scene.nodes.size());
    for (size_t i = 0; i < before.scene.nodes.size(); ++i)
        EXPECT_TRUE(before.scene.nodes[i] == after.scene.nodes[i]) << i;
    EXPECT_EQ(TextsOf(before.scene.nodes).find("Blurs"), std::string::npos);
    EXPECT_NE(TextsOf(after.scene.nodes).find("Blurs"), std::string::npos);
    EXPECT_NE(TextsOf(before.scene.nodes).find("Restart to apply."), std::string::npos);
}

TEST(SettingsPanel, FrameLimitsChangeOnlyAtTheirControls) {
    for (const auto [w, h] : sizes) {
        panel::SettingsView v(w, h);
        perlin::screen::OptionsModel model;
        bool vsync = false;
        model.Header("Display");
        model.Toggle("VSync", vsync);
        model.rows.back().description = "Synchronizes frames with the display.";
        model.rows.push_back(Slider("Max Framerate", "Unlimited"));
        model.rows.back().description = "Caps the number of frames per second.";
        v.Arrange(model.rows);
        v.scroll = 17;

        const auto& sync = model.rows[1];
        const int center = v.RowY(1) + v.Height(1) / 2;
        EXPECT_FALSE(v.HitControl(sync, v.layout.split + 16, center, 1));
        EXPECT_FALSE(v.HitControl(sync, v.PackEnd() - 8, v.RowY(1) + 1, 1));
        EXPECT_TRUE(v.HitControl(sync, v.PackEnd() - 26, center, 1));
        EXPECT_TRUE(v.HitControl(sync, v.PackEnd() - 8, center, 1));

        const auto& limit = model.rows[2];
        const int track = v.RowY(2) + v.Height(2) / 2 + (limit.stackCaption ? 6 : 0);
        EXPECT_FALSE(v.HitControl(limit, v.ControlX(), v.RowY(2) + 1, 2));
        EXPECT_FALSE(v.HitControl(limit, v.ControlX() - 1, track, 2));
        EXPECT_TRUE(v.HitControl(limit, v.ControlX(), track, 2));
        EXPECT_TRUE(v.HitControl(limit, v.ControlX() + v.layout.slider - 1, track, 2));
        EXPECT_FALSE(v.HitControl(limit, v.ControlX() + v.layout.slider, track, 2));

        const int middle = v.RowY(2) + v.Height(2) / 2;
        const int valueX = v.PackEnd() - 8, valueY = limit.stackCaption ? middle - 10 : middle;
        EXPECT_TRUE(v.HitValue(limit, valueX, valueY, 2)) << w;
        EXPECT_FALSE(v.HitValue(limit, v.ControlX() + 1, track, 2)) << "the slider does not ask";
        EXPECT_FALSE(v.HitValue(limit, v.ControlX() - 1, valueY, 2));
        EXPECT_FALSE(v.HitValue(sync, valueX, center, 1));
    }
}

TEST(SettingsPanel, AnotherKeyHasItsOwnButton) {
    for (const auto [w, h] : sizes) {
        const panel::SettingsView v(w, h);
        OptRow row("Jump", "Space", -1, nullptr);
        row.clearKey = [] {};
        const int plain = v.BindingWidth(row);
        row.addKey = [] {};
        const int bindingEnd = v.ToolsWidth() - v.BindingWidth(row);
        EXPECT_GE(v.BindingWidth(row), 50) << w;
        EXPECT_GT(plain, v.BindingWidth(row));
        // Counted from the end of the row: the binding, the new button, Clear and Reset.
        EXPECT_GT(bindingEnd, v.AddOffset());
        EXPECT_GT(v.AddOffset() - v.addWidth, v.ActionStep() + v.ActionWidth());
    }
}

TEST(SettingsPanel, InlineDescriptionsAndPackControls) {
    for (const auto [w, h] : sizes) {
        panel::SettingsView v(w, h);
        perlin::screen::OptionsModel model;
        model.rows = EveryKindOfRow();
        model.rows[2].description = "Blurs menus.";
        v.Arrange(model.rows);
        v.layout.bottom = v.layout.top + v.layout.height + 4;
        panel::State state;
        state.pendingResources = {"a", "b", "c"};
        const auto doc = panel::Draw(model, state, v, w, h, "");
        EXPECT_NE(TextsOf(doc.scene.nodes).find("Blurs"), std::string::npos);
        EXPECT_EQ(ImagesOf(doc.scene.nodes, "textures/ui/settings_glyph_color_2x"), 2);
        v.scroll = 17;
        for (int i = 0; i < int(model.rows.size()); ++i) {
            const auto& r = model.rows[i];
            const int left = v.PackEnd() - v.GearOffset(r);
            const int top = v.ToolY(v.RowY(i), v.Height(i));
            EXPECT_EQ(v.HitGear(r, left + 10, top + 10, i), bool(r.configure) && !r.selection);
            EXPECT_FALSE(v.HitGear(r, left + v.packStep, top + 10, i));
            EXPECT_FALSE(v.HitGear(r, left + 10, top + 20, i));
        }
    }
}
