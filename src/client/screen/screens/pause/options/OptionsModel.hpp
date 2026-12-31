#pragma once

#include "client/systems/config/Options.hpp"
#include "client/systems/i18n/Lang.hpp"
#include "SettingsPanel.hpp"
#ifdef __ANDROID__
#include "util/AndroidFramePacing.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace perlin::ui {
    class SceneBuilder;
}

namespace perlin::screen {
    namespace options_detail {
        constexpr int PageKey(int view, int page) {
            constexpr int kPageStride = 100;
            return view * kPageStride + page;
        }

        inline std::string Percent(float v) {
            return std::to_string(static_cast<int>(std::lround(v * 100.0f))) + "%";
        }
        inline std::string OnOff(bool on) {
            return on ? i18n::TrOr("options.on", "ON") : i18n::TrOr("options.off", "OFF");
        }
        inline float Snap(float f, float steps) {
            return std::round(std::clamp(f, 0.0f, 1.0f) * steps) / steps;
        }
        inline constexpr int kGuiScales[] = {0, 1, 2, 3, 4};
    }

    struct OptRow {
        OptRow(std::string label, std::string value, float fraction, std::function<void(float, bool)> apply,
               bool header = false, bool locked = false, bool wide = false, int tab = 0,
               std::string icon = {}, bool formatted = false)
            : label(std::move(label)), value(std::move(value)), fraction(fraction), apply(std::move(apply)),
              header(header), locked(locked), wide(wide), tab(tab), icon(std::move(icon)),
              formatted(formatted) {}

        std::string label, value;
        float fraction;
        std::function<void(float, bool)> apply;
        bool header;
        bool locked;
        bool wide;
        int tab;
        std::string icon;
        bool formatted;
        bool numericInput = true;
        // Takes a typed number as it is. Without it the slider step with the closest label is searched.
        std::function<void(double)> setNumber;
        std::string numberRange;
        settings::Page category = settings::Page::Video;
        // The description appears only on request. The note is always on the page: a state or an error.
        std::string section, description, note, keywords;
        bool alert = false, restart = false;
        std::vector<std::string> titleLines, noteLines;
        bool action = false, reset = false;
        bool toggle = false, choice = false;
        int stops = 0;
        std::vector<std::string> items;
        std::function<void(int)> select;
        std::function<void()> resetKey, clearKey, addKey, configure;
        std::function<void(ui::SceneBuilder&, int, int, int)> drawPreview;
        bool stackCaption = false;
        int packIndex = -1;
        bool selection = false, selected = false;

        // The query is folded. Descriptions count, although the list does not show them.
        bool Matches(const std::string& query) const {
            if (query.empty())
                return true;
            const auto& page = settings::categories[static_cast<size_t>(category)];
            const auto* group = &page;
            while (!*group->group)
                --group;
            return settings::Matches(query, std::string(group->group) + " " + page.name + " " + section +
                                                " " + label + " " + keywords + " " + description + " " +
                                                note);
        }
        std::string Key() const {
            return std::to_string(int(category)) + "|" + section + "|" + label + "|" + keywords;
        }
    };

    struct OptionsModel {
        std::vector<OptRow> rows;
        int columns = 2;
        std::string title = i18n::TrOr("options.title", "Options");
        std::function<void(int)> navigate;

        // Group tags are independent of localized text and invisible to the classic layout.
        bool panel = false;
        void Group(settings::Page page, const char* name) {
            if (panel) {
                Header(name);
                rows.back().category = page;
                rows.back().section = name;
            }
        }
        void Header(const std::string& label) {
            OptRow row{label, "", -1.0f, [](float, bool) {}};
            row.header = true;
            rows.push_back(std::move(row));
        }
        void Nav(const std::string& label, int page) {
            rows.push_back({label, "", -1.0f, [go = navigate, page](float, bool click) {
                                if (click)
                                    go(page);
                            }});
            rows.back().action = true;
        }
        void Toggle(const std::string& label, bool& ref) {
            rows.push_back({label, options_detail::OnOff(ref), -1.0f, [&ref](float, bool click) {
                                if (click)
                                    ref = !ref;
                            }});
            rows.back().toggle = true;
        }
        void Slider(const std::string& label, const std::string& value, float fraction,
                    std::function<void(float)> set) {
            rows.push_back({label, value, fraction, [set = std::move(set)](float f, bool) {
                                set(f);
                            }});
        }
        void FrameRateControls(settings::State& state, bool& sync, int& fps, int& away, bool frameGen) {
            auto* draft = panel ? &state.pendingLimits : nullptr;
            const bool vsync = draft ? draft->vsync.value_or(sync) : sync;
            const int cap = draft ? draft->foreground.value_or(fps) : fps;
#ifndef __ANDROID__
            const int background = draft ? draft->background.value_or(away) : away;
#else
            (void)away;
#endif
            const auto label = i18n::TrOr("options.vsync", "VSync");
            rows.emplace_back(label, options_detail::OnOff(vsync), -1.0f, [draft, &sync](float, bool click) {
                if (!click)
                    return;
                if (draft)
                    draft->vsync = !draft->vsync.value_or(sync);
                else
                    sync = !sync;
            });
            rows.back().toggle = true;
            Group(settings::Page::Video, "Display");

            // Unlimited is the right end of the slider.
#ifdef __ANDROID__
            constexpr int highestCap = 300;
            const float position = platform::AndroidFrameCapPosition(cap);
#else
            constexpr int highestCap = 1000;
            const float position = cap > 0 ? (std::clamp(cap, 10, 250) - 10) / 250.0f : 1.0f;
#endif
            const auto typed = [](std::optional<int>* pending, int& applied, int lowest, int highest) {
                return [pending, &applied, lowest, highest](double number) {
                    const int value = number > 0 ? std::max(lowest, static_cast<int>(std::lround(
                                                                        std::min<double>(number, highest))))
                                                 : 0;
                    (pending ? pending->emplace() : applied) = value;
                };
            };
            Slider(frameGen ? "Max Real Framerate" : i18n::TrOr("options.framerateLimit", "Max Framerate"),
                   cap > 0 ? std::to_string(cap) + " fps"
                   : vsync ? label
                           : i18n::TrOr("options.framerateLimit.max", "Unlimited"),
                   position, [draft, &fps](float f) {
#ifdef __ANDROID__
                       const int value = platform::AndroidFrameCap(f);
#else
                       const int steps = static_cast<int>(std::lround(std::clamp(f, 0.0f, 1.0f) * 25.0f));
                       const int value = steps >= 25 ? 0 : 10 + steps * 10;
#endif
                       if (draft)
                           draft->foreground = value;
                       else
                           fps = value;
                   });
            rows.back().setNumber = typed(draft ? &draft->foreground : nullptr, fps, 10, highestCap);
            rows.back().numberRange = "10 to " + std::to_string(highestCap) + ", or 0 for unlimited";
#ifndef __ANDROID__
            constexpr int highestAway = 240;
            Slider("Background FPS",
                   background == 0 ? "Same as focused" : std::to_string(background) + " fps",
                   background > 0 ? (std::clamp(background, 5, 115) - 5) / 115.0f : 1.0f,
                   [draft, &away](float f) {
                       const int steps = static_cast<int>(std::lround(std::clamp(f, 0.0f, 1.0f) * 23.0f));
                       const int value = steps >= 23 ? 0 : 5 + steps * 5;
                       if (draft)
                           draft->background = value;
                       else
                           away = value;
                   });
            rows.back().setNumber = typed(draft ? &draft->background : nullptr, away, 5, highestAway);
            rows.back().numberRange =
                "5 to " + std::to_string(highestAway) + ", or 0 for the same as focused";
#endif
        }

        void RenderDistanceSlider(settings::State& state, int& applied, int granted, int maximum) {
            // The session and autosave both read the applied distance, even with the panel open.
            auto* draft = panel ? &state.pendingRenderDistance : nullptr;
            const int chunks = draft ? draft->value_or(applied) : applied;
            const float fraction = static_cast<float>(chunks - 2) / static_cast<float>(maximum - 2);
            auto label = std::to_string(chunks) + " " + i18n::TrOr("options.chunks", "chunks");
            if (granted > 0 && granted < chunks)
                label += " (server: " + std::to_string(granted) + ")";
            Slider(i18n::TrOr("options.renderDistance", "Render Distance"), label,
                   std::sqrt(std::clamp(fraction, 0.0f, 1.0f)), [draft, &applied, maximum](float f) {
                       f = std::clamp(f, 0.0f, 1.0f);
                       const int distance =
                           2 + static_cast<int>(std::lround(f * f * static_cast<float>(maximum - 2)));
                       if (draft)
                           *draft = distance;
                       else
                           applied = distance;
                   });
            rows.back().setNumber = [draft, &applied, maximum](double number) {
                (draft ? draft->emplace() : applied) =
                    static_cast<int>(std::lround(std::clamp<double>(number, 2, maximum)));
            };
            rows.back().numberRange = "2 to " + std::to_string(maximum);
        }
        // Squared, so that the slow half of the slider stays precise.
        void TouchSensitivitySlider(float& sensitivity) {
            static constexpr float slowest = Options::kMinTouchSensitivity,
                                   fastest = Options::kMaxTouchSensitivity;
            Slider("Look Sensitivity", options_detail::Percent(sensitivity), std::sqrt(sensitivity / fastest),
                   [&sensitivity](float f) {
                       sensitivity =
                           std::round(std::clamp(f * f * fastest, slowest, fastest) * 100.0f) / 100.0f;
                   });
        }
        void AnimationStyle(Options& options) {
            const std::vector<std::string> names{"Java", "Bedrock", "Beta 1.7.3"};
            const int current = static_cast<int>(options.ShownAnimations());
            const auto select = [&options](int index) {
                options.ChooseAnimations(static_cast<Options::AnimationStyle>(index));
            };
            rows.push_back({"Animation Style", names[static_cast<size_t>(current)], -1.0f,
                            [select, current](float, bool click) {
                                if (click)
                                    select((current + 1) % 3);
                            }});
            rows.back().choice = true;
            if (panel) {
                rows.back().items = names;
                rows.back().select = select;
            }
        }
        void Choice(const std::string& label, std::string& ref,
                    std::vector<std::pair<std::string, std::string>> values) {
            std::string shown = ref;
            for (const auto& [id, name] : values)
                if (id == ref)
                    shown = name;
            rows.push_back({label, shown, -1.0f, [&ref, values](float, bool click) {
                                if (!click)
                                    return;
                                size_t at = 0;
                                for (size_t i = 0; i < values.size(); i++)
                                    if (values[i].first == ref)
                                        at = i;
                                ref = values[(at + 1) % values.size()].first;
                            }});
            rows.back().choice = true;
            if (panel) {
                for (const auto& item : values)
                    rows.back().items.push_back(item.second);
                rows.back().select = [&ref, values = std::move(values)](int i) {
                    ref = values.at(i).first;
                };
            }
        }
        void Volume(const char* key, const char* fallback, float& ref) {
            Slider(i18n::TrOr(key, fallback),
                   ref <= 0.001f ? i18n::TrOr("options.off", "OFF") : options_detail::Percent(ref), ref,
                   [&ref](float f) {
                       ref = options_detail::Snap(f, 100.0f);
                   });
        }
    };

}
