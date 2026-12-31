#include "client/ui/ReplayEditorParts.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace perlin::ui {
    using namespace studio;

    namespace {
        struct TrackLook {
            const char* name;
            const Glyph& glyph;
        };
        constexpr TrackLook kTracks[kEditorTrackCount] = {
            {"Speed", icon::kSpeedTile},       {"Music", icon::kMusicTile}, {"Text", icon::kTextTile},
            {"Daylight", icon::kDaylightTile}, {"Video", icon::kVideoTile}, {"Picture", icon::kPictureTile}};
        constexpr float kNameX = 8, kNameTextX = kNameX + 16;
        constexpr const char* kRangeColor = "#6b8f4e44";
        constexpr const char* kDeathColor = "#ff7a6e";
        constexpr float kLeastWidth = 7, kEdgeWidth = 5;

        class Dock {
        public:
            Dock(EditorCanvas& canvas, const EditorModel& model, const EditorLayout& layout)
                : c(canvas), m(model), l(layout) {}

            void Draw() {
                // Two more, for windows that are no whole number of GUI units high.
                Fill(c.d, 0, l.dockY, l.guiW, l.dockH + 2, kPanelColor, 5);
                Fill(c.d, 0, l.dockY, l.guiW, 1, kEdgeColor, 6);
                Rows();
                Shots();
                Strip();
                Playhead();
                Scroller();
            }

        private:
            struct Span {
                float x = 0, w = 0; // on the screen
                float before = 0;   // how much of it lies left of the screen
                float whole = 0;    // its width without the screen's edges
                bool startSeen = false, endSeen = false;
            };

            float At(double time) const {
                return std::round(EditorXAtTime(l, m, time));
            }
            bool Seen(float x) const {
                return x >= l.tlX0 && x <= l.tlX1;
            }
            Span Place(double start, double end) const {
                Span s;
                float a = At(start), b = At(end) - 1;
                if (b - a < kLeastWidth) {
                    a = std::min(a, At(m.durationMs) - kLeastWidth);
                    b = a + kLeastWidth;
                }
                const float left = std::max(a, l.tlX0), right = std::min(b, l.tlX1);
                s.x = left;
                s.w = std::max(0.0f, right - left);
                s.before = left - a;
                s.whole = b - a;
                s.startSeen = a >= l.tlX0;
                s.endSeen = b <= l.tlX1;
                return s;
            }

            void Strip() {
                c.Hit("ruler", l.tlX0, l.dockY - 1, l.tlX1 - l.tlX0, l.stripH + 3);
                if (m.inMs >= 0 || m.outMs >= 0) {
                    const float a = std::clamp(At(std::max(0.0, m.inMs)), l.tlX0, l.tlX1);
                    const float b = std::clamp(At(m.outMs >= 0 ? m.outMs : m.durationMs), l.tlX0, l.tlX1);
                    Fill(c.d, a, l.stripY, b - a, l.stripH, kRangeColor, 7);
                }
                for (const auto& mark : m.marks) {
                    const float x = At(mark.timeMs);
                    if (!Seen(x))
                        continue;
                    if (mark.name == "Kill" || mark.name == "Death")
                        Icon(c.d, x - 6, l.stripY, icon::kKill,
                             mark.name == "Kill" ? kKillColor : kDeathColor, 8);
                    else
                        Fill(c.d, x - 1, l.stripY + 3, 2, l.stripH - 4, kDimColor, 8);
                }
                Range("range_in", m.inMs);
                Range("range_out", m.outMs);
            }
            void Range(const char* id, double time) {
                const float x = At(time);
                if (time < 0 || !Seen(x))
                    return;
                Fill(c.d, x - 2, l.stripY, 5, l.stripH, kEdgeColor, 9);
                Fill(c.d, x - 1, l.stripY + 1, 3, l.stripH - 2, kLightGreen, 10);
                c.Hit(id, x - 4, l.stripY, 9, l.stripH);
            }

            void Playhead() {
                const float x = At(m.timeMs);
                if (!Seen(x))
                    return;
                Fill(c.d, x - 1, l.stripY, 3, l.scrollY - l.stripY - 1, kEdgeColor, 20);
                Fill(c.d, x - 3, l.stripY, 7, 4, kTextColor, 21);
                Fill(c.d, x, l.stripY, 1, l.scrollY - l.stripY - 1, kTextColor, 21);
            }

            void Shots() {
                const float addH = 15 + l.grow;
                if (l.cardH >= 13 + addH) {
                    const float y = l.cardsY + std::floor((l.cardH - addH - 13) / 2);
                    Icon(c.d, kNameX, y, icon::kShotsTile);
                    Text(c.d, kNameTextX, y + 2, l.tlX0 - kNameTextX - 3, "Shots");
                }
                Fill(c.d, l.tlX0 - 1, l.cardsY, l.tlX1 - l.tlX0 + 1, l.cardH, kBackColor, 6);
                c.Hit("cards", l.tlX0, l.cardsY, l.tlX1 - l.tlX0, l.cardH);
                c.Button("add", 6, l.cardsY + l.cardH - addH, l.tlX0 - 14, addH, "Add",
                         {.icon = &icon::kPlus, .on = m.menu.owner == "add", .primary = m.shots.empty()});
                if (m.shots.empty()) {
                    const float w = l.tlX1 - l.tlX0 - 8;
                    const std::string full =
                        m.touch ? "Tap the picture and fly to a view you like, then press Add."
                                : "Fly to a view you like (WASD and the right button), then press Add.";
                    const std::string hint =
                        EditorTextWidth(full) <= w ? full : "Find a nice view, then press Add.";
                    Text(c.d, l.tlX0 + 4, l.cardsY + std::floor((l.cardH - 8) / 2), w, Fit(hint, w),
                         kDimColor, "center");
                }
                for (size_t i = 0; i < m.shots.size(); ++i)
                    Card(static_cast<int>(i), m.shots[i]);
            }

            void Card(int index, const EditorModel::Shot& shot) {
                const Span s = Place(shot.start, shot.end);
                if (s.w <= 0)
                    return;
                const std::string id = "shot:" + std::to_string(index);
                Fill(c.d, s.x - 1, l.cardsY, s.w + 2, l.cardH, shot.chosen ? kGreen : kEdgeColor,
                     shot.chosen ? 9 : 7);
                const float y = l.cardsY + 1, h = l.cardH - 2;
                const int z = shot.chosen ? 10 : 8;
                if (shot.picture.empty())
                    Fill(c.d, s.x, y, s.w, h, kFieldColor, z);
                else
                    Film(s, y, h, shot.picture, z);
                const std::string number = std::to_string(index + 1);
                const float badge = EditorTextWidth(number) + 5;
                if (s.w >= badge) {
                    Fill(c.d, s.x, y, badge, 11, "#00000099", z + 1);
                    Text(c.d, s.x + 3, y + 2, badge, number, shot.chosen ? kLightGreen : kTextColor, "left",
                         z + 2);
                }
                if (shot.picture.empty() && s.w >= badge + 24)
                    Text(c.d, s.x + 3, y + h - 11, s.w - 5, Fit(shot.name, s.w - 7), kDimColor, "left",
                         z + 1);
                c.Hit("bar:" + id, s.x, l.cardsY, s.w, l.cardH);
                if (index > 0 && s.startSeen)
                    c.Hit("from:" + id, s.x - 3, l.cardsY, kEdgeWidth + 1, l.cardH);
            }

            // Long shots repeat their picture, so that it is never cut down to a thin slice.
            void Film(const Span& s, float y, float h, const std::string& picture, int z) {
                constexpr float aspect = kShotPictureW / static_cast<float>(kShotPictureH);
                const int count = std::max(1, static_cast<int>(std::lround(s.whole / (h * aspect * 1.5f))));
                const float tile = s.whole / static_cast<float>(count);
                const float shown = std::min(1.0f, h * aspect / tile); // part of the height of the picture
                const float cropW = std::min<float>(kShotPictureW, kShotPictureW * tile / (h * aspect));
                const float cropH = kShotPictureH * shown;
                const int first = std::clamp(static_cast<int>(s.before / tile), 0, count - 1);
                for (int i = first; i < count && tile * static_cast<float>(i) < s.before + s.w; ++i) {
                    const float a = std::max(s.before, std::round(tile * static_cast<float>(i)));
                    const float b = std::min(s.before + s.w, std::round(tile * static_cast<float>(i + 1)));
                    if (b <= a)
                        continue;
                    const float in = std::max(0.0f, a - tile * static_cast<float>(i));
                    char uv[96];
                    std::snprintf(uv, sizeof uv, "%.2f %.2f %.2f %.2f",
                                  static_cast<double>((kShotPictureW - cropW) / 2 + cropW * in / tile),
                                  static_cast<double>((kShotPictureH - cropH) / 2),
                                  static_cast<double>(cropW * (b - a) / tile), static_cast<double>(cropH));
                    kit::Image(c.d, s.x + a - s.before, y, b - a, h, picture, std::to_string(z)).uv = uv;
                }
            }

            void Rows() {
                for (int i = 0; i < kEditorTrackCount; ++i) {
                    const auto track = static_cast<EditorTrack>(i);
                    if (!l.Shows(track))
                        continue;
                    const float y = l.TrackY(track);
                    const float text = y + std::floor((l.trackH - 8) / 2);
                    const TrackLook& look = kTracks[i];
                    Icon(c.d, kNameX, y + std::floor((l.trackH - 12) / 2), look.glyph);
                    Text(c.d, kNameTextX, text, l.tlX0 - kNameTextX - 3, look.name);
                    Fill(c.d, l.tlX0 - 1, y, l.tlX1 - l.tlX0 + 1, l.trackH, kBackColor, 6);
                    c.Hit("row", l.tlX0, y, l.tlX1 - l.tlX0, l.trackH);
                    // The chosen one lies on top of what overlaps it.
                    for (const bool chosen : {false, true})
                        for (const EditorBar& bar : m.Track(track))
                            if (bar.chosen == chosen)
                                Bar(bar, y);
                }
            }

            void Bar(const EditorBar& bar, float y) {
                const Span s = Place(bar.start, bar.end);
                if (s.w <= 0)
                    return;
                const int z = bar.chosen ? 9 : 7;
                Fill(c.d, s.x, y, s.w, l.trackH, bar.chosen ? kLightGreen : kEdgeColor, z);
                Fill(c.d, s.x + 1, y + 1, s.w - 2, l.trackH - 2, bar.color, z);
                if (s.w >= 14)
                    Text(c.d, s.x + 4, y + std::floor((l.trackH - 8) / 2), s.w - 5, Fit(bar.label, s.w - 7),
                         kTextColor, "left", z + 1);
                c.Hit("bar:" + bar.id, s.x, y, s.w, l.trackH);
                if (s.whole < 3 * kEdgeWidth)
                    return;
                if (bar.startMoves && s.startSeen)
                    c.Hit("from:" + bar.id, s.x - 1, y, kEdgeWidth, l.trackH);
                if (bar.endMoves && s.endSeen)
                    c.Hit("till:" + bar.id, s.x + s.w - kEdgeWidth + 1, y, kEdgeWidth, l.trackH);
            }

            void Scroller() {
                const double hidden = m.durationMs - m.viewSpanMs;
                if (hidden < 1)
                    return;
                const float w = l.tlX1 - l.tlX0;
                const float thumb =
                    std::clamp(w * static_cast<float>(m.viewSpanMs / m.durationMs), std::min(14.0f, w), w);
                const float x =
                    l.tlX0 + (w - thumb) * static_cast<float>(std::clamp(m.viewStartMs / hidden, 0.0, 1.0));
                Fill(c.d, l.tlX0, l.scrollY, w, l.scrollH, "#101114", 6);
                Fill(c.d, x, l.scrollY + 1, thumb, l.scrollH - 2, "#858a92", 7);
                c.Hit("scroll", l.tlX0, l.scrollY - 1, w, l.scrollH + 3);
                c.Hit("thumb", x, l.scrollY - 1, thumb, l.scrollH + 3);
            }

            EditorCanvas& c;
            const EditorModel& m;
            const EditorLayout& l;
        };
    }

    void DrawEditorDock(EditorCanvas& c, const EditorModel& m, const EditorLayout& l) {
        Dock(c, m, l).Draw();
    }
}
