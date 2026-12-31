#include "client/ui/ReplayWatch.hpp"

#include "client/ui/PanelParts.hpp"
#include "client/ui/ReplayControls.hpp"
#include "client/ui/ReplayKit.hpp"
#include "util/TextMetrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace perlin::ui {
    namespace {
        using namespace studio;

        constexpr float kMargin = 8, kInset = 6, kGap = 7;
        constexpr float kTrackHeight = 4;
        constexpr const char* kDeathColor = "#ff7a6e";
        constexpr Segment kViews[] = {{"Player", 52, &icon::kPlayer},
                                      {"Behind", 53, &icon::kBehind},
                                      {"Free", 42, &icon::kCamera},
                                      {"Film", 42, &icon::kFilm}};
        constexpr float kViewIcon = 10; // what the pictures add to the width of a view

        struct Sizes {
            float row = 18, save = 90, speed = 32, icon = 24, step = 20, back = 20, edit = 46;
            std::vector<Segment> views;

            explicit Sizes(const WatchModel& m, bool pictures = true)
                : views(std::begin(kViews), std::end(kViews)) {
                if (!m.film)
                    views.pop_back();
                const float grow = m.touch.Grow();
                for (float* size : {&row, &save, &speed, &icon, &step, &back, &edit})
                    *size += grow;
                for (Segment& view : views) {
                    view.w += grow;
                    if (!pictures) {
                        view.w -= kViewIcon;
                        view.icon = nullptr;
                    }
                }
            }
        };

        float TextWidth(const std::string& text) {
            return static_cast<float>(text::DefaultTextWidth(text));
        }

        struct Row {
            float time, views, speed, right;
        };
        // Where the parts of the button row start when they all stand in one line.
        Row OneRow(const WatchModel& m, const Sizes& size, float left) {
            Row row{};
            row.time = left + size.icon + 2 + size.step + 2 + size.step + kGap;
            const float times =
                TextWidth(FormatReplayTime(m.durationMs) + " / " + FormatReplayTime(m.durationMs));
            row.views = row.time + times + kGap;
            row.speed = row.views + ChoiceWidth(size.views) + kGap;
            row.right = row.speed + size.speed + 2 + size.icon;
            return row;
        }

        bool InOneRow(const WatchModel& m, const Sizes& size, float left, float w) {
            return OneRow(m, size, left + kInset).right + kGap + size.save + kInset <= left + w;
        }
        // The pictures of the views give way before the row breaks.
        Sizes Fitting(const WatchModel& m, float left, float w) {
            const Sizes full(m);
            return InOneRow(m, full, left, w) ? full : Sizes(m, false);
        }

        const char* TipOf(const std::string& id) {
            constexpr std::pair<std::string_view, const char*> tips[] = {
                {watch::kBack, "Leave the replay"},
                {watch::kEdit, "Make a film: moving cameras, music, text"},
                {watch::kRewind, "5 seconds back"},
                {watch::kForward, "5 seconds on"},
                {watch::kStart, "Start of the clip"},
                {watch::kEnd, "End of the clip"},
                {"w_view:0", "Through the eyes of the player"},
                {"w_view:1", "From behind the player"},
                {"w_view:2", "Fly around: WASD, hold the right mouse button to look"},
                {"w_view:3", "Your own cameras"},
                {watch::kSpeed, "Speed"},
                {watch::kHud, "Hearts, hotbar and chat"},
                {watch::kSave, "Save the green part as a video"},
            };
            const auto* tip = std::ranges::find(tips, id, &std::pair<std::string_view, const char*>::first);
            return tip == std::end(tips) ? nullptr : tip->second;
        }

        void Note(SceneBuilder& d, float center, float y, const std::string& text, int guiW, int z) {
            const float w = std::min(TextWidth(text) + 11, static_cast<float>(guiW) - 4);
            const float x = std::clamp(std::floor(center - w / 2), 2.0f, static_cast<float>(guiW) - w - 2);
            // Like the hints of the settings.
            Fill(d, x, y, w, 14, kEdgeColor, z);
            Fill(d, x + 1, y + 1, w - 2, 12, "#646871", z);
            Fill(d, x + 2, y + 2, w - 4, 10, "#121418", z);
            Text(d, x + 6, y + 3, w - 10, text, "#dfe1e6", "left", z + 1);
        }

        void DrawTop(SceneBuilder& d, const WatchModel& m, int guiW) {
            constexpr int lines = 36;
            for (int i = 0; i < lines; ++i) {
                char color[16];
                std::snprintf(color, sizeof color, "#000000%02x", 0x90 * (lines - i) / lines);
                Fill(d, 0, static_cast<float>(i), static_cast<float>(guiW), 1, color, 2);
            }
            const Sizes size(m);
            const float left = 6 + m.touch.left, top = 6 + m.touch.top, middle = top + (size.row - 18) / 2;
            Button(d, watch::kBack, left, top, size.back, size.row, "", {.icon = &icon::kBack});
            const float edit = static_cast<float>(guiW) - 6 - m.touch.right - size.edit;
            const float text = left + size.back + 6;
            Text(d, text, middle, edit - text - 6, m.title.empty() ? "Replay" : m.title);
            Text(d, text, middle + 10, edit - text - 6, m.date, kDimColor);
            Button(d, watch::kEdit, edit, top, size.edit, size.row, "Edit", {.icon = &icon::kEdit});
        }

        void DrawTrack(SceneBuilder& d, const WatchModel& m, const WatchLayout& l) {
            const auto at = [&](double time) {
                return std::round(l.XAt(time, m.durationMs));
            };
            Fill(d, l.trackX - 1, l.trackY - 1, l.trackW + 2, kTrackHeight + 2, kEdgeColor, 12);
            Fill(d, l.trackX, l.trackY, l.trackW, kTrackHeight, "#51555e", 13);
            Fill(d, l.trackX + 1, l.trackY + 1, l.trackW - 2, kTrackHeight - 2, "#343841", 13);
            const float played = at(m.timeMs), start = at(m.startMs), end = at(m.endMs);
            Fill(d, l.trackX, l.trackY, played - l.trackX, kTrackHeight, "#ebeef2", 14);
            Fill(d, start, l.trackY, end - start, kTrackHeight, kGreen, 15);
            for (const auto& mark : m.marks) {
                if (mark.Fight())
                    Icon(d, at(mark.timeMs) - 6, l.trackY - 10, icon::kKill,
                         mark.name == "Kill" ? kKillColor : kDeathColor, 16);
                else
                    Fill(d, at(mark.timeMs) - 1, l.trackY - 4, 2, 3, kDimColor, 16);
            }
            const float slack = m.touch.on ? 7.0f : 0.0f;
            kit::Box(d, l.trackX - 4, l.trackY - 6 - slack / 2, l.trackW + 8, kTrackHeight + 10 + slack, "",
                     watch::kTrack, "17");
            panel_parts::Cap(d, played - 5, l.trackY - 3, 10, false, false, "18");
            const float reach = m.touch.on ? 11.0f : 4.0f, below = m.touch.on ? 8.0f : 0.0f;
            const auto handle = [&](const char* id, float x) {
                const bool hot = m.hover == id;
                Fill(d, x - 2, l.trackY - 4, 5, kTrackHeight + 8, kEdgeColor, 20);
                Fill(d, x - 1, l.trackY - 3, 3, kTrackHeight + 6, hot ? kTextColor : kLightGreen, 21);
                kit::Box(d, x - reach, l.trackY - 5 - below / 2, 2 * reach + 1, kTrackHeight + 10 + below, "",
                         id, "22");
            };
            handle(watch::kStart, start);
            handle(watch::kEnd, end);
        }

        void DrawButtons(SceneBuilder& d, const WatchModel& m, const WatchLayout& l) {
            const Sizes size = Fitting(m, l.x, l.w);
            const float left = l.x + kInset, text = (size.row - 8) / 2;
            const Row row = OneRow(m, size, left);
            float y = l.rowsY;
            const bool play = m.paused || m.ended;
            Button(d, watch::kPlay, left, y, size.icon, size.row, "",
                   {.icon = play ? &icon::kPlay : &icon::kPause});
            Button(d, watch::kRewind, left + size.icon + 2, y, size.step, size.row, "",
                   {.icon = &icon::kRewind});
            Button(d, watch::kForward, left + size.icon + size.step + 4, y, size.step, size.row, "",
                   {.icon = &icon::kForward});
            const std::string now = FormatReplayTime(m.timeMs);
            const float nowWidth = TextWidth(now + " ");
            Text(d, row.time, y + text, nowWidth + 2, now, m.seeking ? kDimColor : kTextColor);
            Text(d, row.time + nowWidth, y + text, row.views - row.time - nowWidth,
                 "/ " + FormatReplayTime(m.durationMs), kDimColor);
            const float speedX = l.twoRows ? l.x + l.w - kInset - size.icon - 2 - size.speed : row.speed;
            Button(d, watch::kSpeed, speedX, y, size.speed, size.row, SpeedText(m.speed),
                   {.on = m.speeds || m.speed != 1});
            Button(d, watch::kHud, speedX + size.speed + 2, y, size.icon, size.row, "",
                   {.icon = m.hud ? &icon::kEye : &icon::kEyeOff, .on = m.hud});
            if (l.twoRows)
                y += size.row + 3;
            Choice(d, watch::kView, l.twoRows ? left : row.views, y, size.row, size.views,
                   static_cast<int>(m.view));
            // Small screens have no room for the length of the clip.
            const bool narrow = l.twoRows && ChoiceWidth(size.views) + kGap + size.save > l.w - 2 * kInset;
            const float save = narrow ? size.save - 44 : size.save;
            Button(d, watch::kSave, l.x + l.w - kInset - save, y, save, size.row,
                   narrow ? "Save" : "Save clip " + FormatReplayTime(m.endMs - m.startMs),
                   {.icon = &icon::kClip, .off = m.endMs <= m.startMs, .primary = true});
            if (!m.speeds || m.speedSteps.empty())
                return;
            const float count = static_cast<float>(m.speedSteps.size());
            const float height = std::clamp(std::floor((l.y - 8) / count), 14.0f, m.touch.on ? 22.0f : 14.0f);
            float top = l.y - 4 - height * count;
            for (size_t i = 0; i < m.speedSteps.size(); ++i, top += height)
                Button(d, std::string(watch::kSpeedChoice) + ":" + std::to_string(i), speedX, top, size.speed,
                       height + 1, SpeedText(m.speedSteps[i]), {.on = m.speedSteps[i] == m.speed, .z = 28});
        }

        void DrawTip(SceneBuilder& d, const WatchModel& m, const WatchLayout& l, int guiW) {
            const float y = l.y - 16;
            const bool onTrack = m.hover == watch::kTrack ||
                                 (m.touch.on && (m.hover == watch::kStart || m.hover == watch::kEnd));
            if (onTrack && m.pointedMs >= 0) {
                std::string text = FormatReplayTime(m.pointedMs);
                const double reach = m.durationMs * 5 / std::max(1.0f, l.trackW);
                for (const auto& mark : m.marks)
                    if (std::abs(mark.timeMs - m.pointedMs) <= reach) {
                        text = FormatReplayTime(mark.timeMs) + "  " + mark.name;
                        break;
                    }
                Note(d, l.XAt(m.pointedMs, m.durationMs), y, text, guiW, 30);
                return;
            }
            // A finger covers what it points at, and nothing hovers.
            const char* tip = m.speeds || m.touch.on ? nullptr : TipOf(m.hover);
            if (!tip)
                return;
            if (m.hover == watch::kBack || m.hover == watch::kEdit)
                Note(d, m.hover == watch::kBack ? 0 : static_cast<float>(guiW), 28, tip, guiW, 30);
            else
                Note(d, l.x + l.w / 2, y, tip, guiW, 30);
        }

        void DrawStatus(SceneBuilder& d, const WatchModel& m, const WatchLayout& l, int guiW, int guiH) {
            if (m.status.empty())
                return;
            const float grow = m.touch.on ? 6.0f : 0.0f, folderWidth = 82, high = 22 + grow;
            const float extra = m.folder ? folderWidth + 4 : 0;
            const float w = std::min(TextWidth(m.status) + 14 + extra, static_cast<float>(guiW) - 16);
            const float x = std::floor((static_cast<float>(guiW) - w) / 2);
            const float bottom = m.shown ? l.y - 20 : static_cast<float>(guiH) - 18 - m.touch.bottom;
            const float y = bottom - high;
            Panel(d, x, y, w, high, 25);
            Text(d, x + 7, y + (high - 8) / 2, w - 13 - extra, m.status, kTextColor, "left", 26);
            if (m.folder)
                Button(d, watch::kFolder, x + w - folderWidth - 3, y + 3, folderWidth, 16 + grow,
                       m.gallery ? "Show" : "Open folder", {.icon = &icon::kFolder, .z = 27});
        }
    }

    std::string SpeedText(double speed) {
        char text[32];
        std::snprintf(text, sizeof text, "%gx", speed);
        return text;
    }

    double WatchLayout::TimeAt(float mouseX, double durationMs) const {
        return std::clamp(static_cast<double>((mouseX - trackX) / std::max(1.0f, trackW)), 0.0, 1.0) *
               durationMs;
    }

    float WatchLayout::XAt(double timeMs, double durationMs) const {
        return trackX + static_cast<float>(std::clamp(timeMs / std::max(1.0, durationMs), 0.0, 1.0)) * trackW;
    }

    WatchLayout LayoutWatch(const WatchModel& m, int guiW, int guiH) {
        WatchLayout l;
        l.x = std::max(kMargin, m.touch.left + 2);
        l.w = static_cast<float>(guiW) - l.x - std::max(kMargin, m.touch.right + 2);
        const Sizes size = Fitting(m, l.x, l.w);
        l.twoRows = !InOneRow(m, size, l.x, l.w);
        const float above = m.touch.on ? 15.0f : 10.0f, between = m.touch.on ? 16.0f : 13.0f;
        l.h = above + between + size.row + (l.twoRows ? size.row + 3 : 0) + 5;
        l.y = static_cast<float>(guiH) - l.h - std::max(6.0f, m.touch.bottom);
        l.trackX = l.x + 10;
        l.trackW = std::max(1.0f, l.w - 20);
        l.trackY = l.y + above;
        l.rowsY = l.trackY + between;
        return l;
    }

    void BuildWatch(SceneDoc& doc, const WatchModel& m, int guiW, int guiH) {
        doc.scene.theme = Theme::Replay;
        SceneBuilder d(doc.scene.nodes);
        const WatchLayout l = LayoutWatch(m, guiW, guiH);
        DrawStatus(d, m, l, guiW, guiH);
        if (!m.shown)
            return;
        DrawTop(d, m, guiW);
        Panel(d, l.x, l.y, l.w, l.h, 8, true);
        DrawTrack(d, m, l);
        DrawButtons(d, m, l);
        DrawTip(d, m, l, guiW);
    }

    void BuildClip(SceneDoc& doc, const ClipModel& m, int guiW, int guiH) {
        SceneBuilder d(doc.scene.nodes);
        kit::Rect(d, 0, 0, static_cast<float>(guiW), static_cast<float>(guiH), "#0000009e", "40", "",
                  "c_shade");
        const float grow = m.touch ? 6.0f : 0.0f;
        constexpr float w = 272, pictureW = 98, pictureH = 56;
        const float h = 172 + 4 * grow;
        const float x = std::floor((static_cast<float>(guiW) - w) / 2);
        const float y = std::floor((static_cast<float>(guiH) - h) / 2);
        Panel(d, x, y, w, h, 42);
        Icon(d, x + 10, y + 7, icon::kFilmTile, kTextColor, 45);
        Heading(d, x + 27, y + 10, w - 37, "Save clip", kTextColor, 45);

        const float px = x + 11, py = y + 31;
        Fill(d, px, py, pictureW, pictureH, kEdgeColor, 45);
        const float inW = pictureW - 2, inH = pictureH - 2;
        const float shownW = std::floor(std::min(inW, inH * m.pictureAspect));
        const float shownH = std::floor(std::min(inH, inW / m.pictureAspect));
        const float shownX = px + 1 + std::floor((inW - shownW) / 2);
        const float shownY = py + 1 + std::floor((inH - shownH) / 2);
        if (!m.picture.empty())
            kit::Image(d, shownX, shownY, shownW, shownH, m.picture, "46");
        else
            Fill(d, shownX, shownY, shownW, shownH, kBackColor, 46);
        const std::string length = FormatReplayTime(m.lengthMs);
        const float lengthWidth = static_cast<float>(text::DefaultTextWidth(length)) + 7;
        Fill(d, px + 1, py + pictureH - 11, lengthWidth, 10, "#0000008c", 47);
        Text(d, px + 5, py + pictureH - 10, lengthWidth, length, kTextColor, "left", 48);

        constexpr int z = 50;
        Button(d, watch::kClipPlay, px + 39, py + 19, 20, 18, "", {.icon = &icon::kPlay, .z = z});
        char size[40];
        const bool large = m.megabytes >= 1000;
        std::snprintf(size, sizeof size, large ? "About %.1f GB" : "About %.0f MB",
                      large ? m.megabytes / 1000 : std::max(1.0, m.megabytes));
        Text(d, px, y + 93, pictureW, size, kDimColor, "center", z);
        Toggle(d, watch::kClipSound, x + 11, y + 106, 100, "Sound", m.sound, z);
        if (m.touch) {
            kit::Box(d, x + 8, y + 104, 112, 20, "", watch::kClipSound, "52");
            kit::Box(d, x + 8, y + 126, 112, 20, "", watch::kClipHud, "52");
        }
        Toggle(d, watch::kClipHud, x + 11, y + 125 + grow, 100, "HUD", m.hud, z);

        constexpr float choiceW = 47, choicesX = 122;
        const auto row = [&](float top, const char* name, const char* id, std::span<const Segment> choices,
                             int chosen) {
            Text(d, x + choicesX, y + top, 140, name, kDimColor, "left", z);
            Choice(d, id, x + choicesX, y + top + 10, 16 + grow, choices, chosen, z);
        };
        constexpr Segment shapes[] = {{"16:9", choiceW}, {"9:16", choiceW}, {"1:1", choiceW}};
        constexpr Segment qualities[] = {{"720p", choiceW}, {"1080p", choiceW}, {"4K", choiceW}};
        constexpr Segment rates[] = {{"30", choiceW}, {"60", choiceW}, {"120", choiceW}};
        row(28, "Shape", watch::kClipShape, shapes, m.shape);
        row(60 + grow, "Quality", watch::kClipQuality, qualities, m.quality);
        row(92 + 2 * grow, "Frames per second", watch::kClipRate, rates, m.rate);

        Fill(d, x + 2, y + h - 28 - grow, w - 4, 1, kLineColor, 45);
        Button(d, watch::kClipCancel, x + 10, y + h - 23 - grow, 80, 17 + grow, "Cancel", {.z = z});
        Button(d, watch::kClipSave, x + w - 120, y + h - 23 - grow, 110, 17 + grow, "Save video",
               {.icon = &icon::kExport, .primary = true, .z = z});
        if (!m.status.empty())
            Note(d, static_cast<float>(guiW) / 2, y + h + 4, m.status, guiW, 60);
    }
}
