#pragma once
#include "OptionsModel.hpp"
#include "client/systems/config/Options.hpp"
#include "client/ui/MotionPreview.hpp"

namespace perlin::screen {
    inline void AddMotionOptions(OptionsModel& m, Options& options, settings::State& panel, bool searching) {
        auto& config = options.uiMotion;
        auto& chat = config.chat;
        m.Group(settings::Page::Hud, "UI Animations");
        m.Toggle("Enable UI Animations", options.betterUiAnimations);
        m.rows.back().description = "Animate screens, chat and HUD elements. Your settings are kept when disabled.";

        const auto choice = [&](const std::string& name, int selected, std::vector<std::string> items,
                                std::function<void(int)> select) {
            const int count = static_cast<int>(items.size());
            m.rows.emplace_back(name, items.at(selected), -1.f, [select, selected, count](float, bool click) {
                if (click)
                    select((selected + 1) % count);
            });
            auto& row = m.rows.back();
            row.items = std::move(items);
            row.select = std::move(select);
            row.choice = true;
        };
        const auto action = [&](const std::string& name, const char* button, std::function<void()> apply) {
            m.rows.emplace_back(name, button, -1.f, [apply = std::move(apply)](float, bool click) {
                if (click)
                    apply();
            });
            m.rows.back().reset = true;
        };
        const auto slider = [&](const std::string& name, const motion::Range& range, int& value, bool half = false) {
            const int low = range.low, span = range.high - low;
            std::string caption = std::to_string(half ? value / 2 : value);
            if (half && value % 2)
                caption += ".5";
            m.Slider(name, caption + range.unit, float(value - low) / span, [&value, low, span](float t) {
                value = low + int(std::lround(std::clamp(t, 0.f, 1.f) * span));
            });
        };
        choice("Customize screen", panel.motionScreen, {"Chat", "Inventory", "Creative", "Chest", "Server form",
                                                        "Pause menu", "Emote wheel", "HUD effects"},
               [&panel](int i) { panel.motionScreen = i; });
        m.rows.back().action = true;
        if (panel.motionScreen == 0 || searching) {
            m.Toggle("Animate chat", chat.enabled);
            m.Toggle("Push older messages", chat.push);
            choice("Chat preset", chat.style, {std::begin(motion::chatNames), std::end(motion::chatNames)},
                   [&chat](int i) { chat.Select(i); });
            choice("Chat controls", panel.motionGroup, {std::begin(motion::groups), std::end(motion::groups)},
                   [&panel](int i) { panel.motionGroup = i; });
            m.rows.back().action = true;
            m.Toggle("Live chat preview", panel.motionPreview);
            if (panel.motionPreview && !searching && options.betterUiAnimations && chat.enabled) {
                m.rows.back().drawPreview = [&chat, &panel](ui::SceneBuilder& b, int x, int y, int width) {
                    using namespace std::chrono;
                    const auto elapsed = duration_cast<milliseconds>(steady_clock::now().time_since_epoch());
                    ui::DrawMotionPreview(b, chat, x, y, width, panel.motionGroup, int(elapsed.count() % 3300));
                };
            }
            for (int i = 0; i < motion::FieldCount; ++i) {
                if (i == motion::Left)
                    continue;
                const auto& def = motion::fields[i];
                if (!searching && def.group != panel.motionGroup)
                    continue;
                const std::string name = std::string(motion::groups[def.group]) + " / " + def.name;
                if (i == motion::ArrivalCurve || i == motion::ExitCurve || i == motion::AlphaCurve ||
                    i == motion::PushCurve) {
                    choice(name, chat.values[i], {std::begin(motion::curves), std::end(motion::curves)},
                           [&chat, i](int index) { chat.values[i] = index; });
                } else if (i == motion::Fit || i == motion::Shadow) {
                    choice(name, chat.values[i], i == motion::Fit ? std::vector<std::string>{"Full", "Fit message"}
                                                                  : std::vector<std::string>{"Off", "On"},
                           [&chat, i](int index) { chat.values[i] = index; });
                } else {
                    slider(name, def, chat.values[i]);
                }
                m.rows.back().keywords = "chat animation";
            }
            action("Reset chat section", "Reset", [&chat, &panel] {
                for (int i = 0; i < motion::FieldCount; ++i)
                    if (motion::fields[i].group == panel.motionGroup)
                        chat.values[i] = motion::presets[chat.style][i];
                if (panel.motionGroup == 1)
                    chat.push = chat.style < 7;
            });
            action("Reset chat animations", "Reset", [&chat] { chat = {}; });
        }
        if (panel.motionScreen == 7 || searching) {
            auto& h = config.hud;
            m.Toggle("Smooth hotbar selection", h.hotbar);
            slider("Hotbar travel time", {"", 40, 450, " ms", 0}, h.travel);
            choice("Hotbar easing", h.curve, {std::begin(motion::curves), std::end(motion::curves)},
                   [&h](int i) { h.curve = i; });
            m.Toggle("Slide held item names", h.item);
            m.Toggle("Slide action bar messages", h.action);
            slider("Text slide time", {"", 60, 500, " ms", 0}, h.duration);
            slider("Text rise", {"", 0, 24, " px", 0}, h.distance);
            slider("Text exit lift", {"", 0, 18, " px", 0}, h.exitDistance);
            action("Reset HUD effects", "Reset", [&h] { h = {}; });
        }
        for (int i = 0; i < int(std::size(motion::panelNames)); ++i) {
            if (!searching && panel.motionScreen != i + 1)
                continue;
            auto& screen = config.Screen(i);
            const std::string name = motion::panelNames[i];
            m.Toggle("Animate " + name, screen.enabled);
            choice(name + " preset", screen.style, {std::begin(motion::styles), std::end(motion::styles)},
                   [&screen, i](int index) { screen.Select(index, i); });
            if (screen.style != 3)
                m.Toggle(name + " / Lift before closing", screen.lift);
            for (size_t j = 0; j < screen.values.size(); ++j) {
                if (screen.style == 3 && j > 1 && j != motion::Dim)
                    continue;
                const auto& field = motion::panelFields[j];
                slider(name + " / " + field.name, field, screen.values[j], j == motion::Overshoot);
            }
            action("Reset " + name, "Reset", [&screen, i] { screen = motion::DefaultPanel(i); });
        }
    }
}
