#include "client/ui/ReplayEditorParts.hpp"
#include "client/ui/TextFieldRuns.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace perlin::ui {
    using namespace studio;

    std::string FormatReplayTime(double ms) {
        if (ms < 0)
            ms = 0;
        const long long total = static_cast<long long>(ms / 1000.0);
        char buf[48];
        if (total >= 3600)
            std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld", total / 3600, (total / 60) % 60, total % 60);
        else
            std::snprintf(buf, sizeof buf, "%lld:%02lld", total / 60, total % 60);
        return buf;
    }

    std::string FormatReplayTimeMs(double ms) {
        if (ms < 0)
            ms = 0;
        const long long total = static_cast<long long>(ms);
        char buf[48];
        std::snprintf(buf, sizeof buf, "%lld:%02lld.%03lld", total / 60000, (total / 1000) % 60,
                      total % 1000);
        return buf;
    }

    std::string FormatReplayTenths(double ms) {
        const long long total = std::llround(std::max(0.0, ms) / 100);
        char buf[48];
        std::snprintf(buf, sizeof buf, "%lld:%02lld.%lld", total / 600, (total / 10) % 60, total % 10);
        return buf;
    }

    float EditorRow::Height() const {
        switch (kind) {
        case Kind::Slider:
            return kSliderHeight;
        case Kind::Header:
            return 16;
        case Kind::Info:
            return 11;
        default:
            return 18;
        }
    }

    float EditorRowHeight(const EditorLayout& l, const EditorRow& row) {
        const bool pressed = row.kind != EditorRow::Kind::Header && row.kind != EditorRow::Kind::Info;
        return row.Height() + (pressed ? l.grow : 0);
    }

    int EditorPanelMaxScroll(const EditorLayout& l, const std::vector<EditorRow>& rows) {
        float left = l.rowsBottom - l.rowsTop;
        int first = static_cast<int>(rows.size());
        while (first > 0 && EditorRowHeight(l, rows[static_cast<size_t>(first - 1)]) <= left)
            left -= EditorRowHeight(l, rows[static_cast<size_t>(--first)]);
        return std::min(first, std::max(0, static_cast<int>(rows.size()) - 1));
    }

    Scrollbar EditorSideScrollbar(const EditorLayout& l, const std::vector<EditorRow>& rows, int scroll) {
        float total = 0;
        for (const EditorRow& row : rows)
            total += EditorRowHeight(l, row);
        return MakeScrollbar(l.panelX + l.panelW - 6, l.rowsTop, l.rowsBottom - l.rowsTop, total,
                             static_cast<float>(scroll), static_cast<float>(EditorPanelMaxScroll(l, rows)), 8,
                             4);
    }

    const EditorHit* EditorBuilt::At(float x, float y, float reach) const {
        const auto wider = [&](const EditorHit& it) {
            const float dx = std::max(0.0f, reach - it.w / 2), dy = std::max(0.0f, reach - it.h / 2);
            return EditorHit{{}, it.x - dx, it.y - dy, it.w + 2 * dx, it.h + 2 * dy};
        };
        const auto hit = std::find_if(hits.rbegin(), hits.rend(), [&](const EditorHit& it) {
            return reach > 0 ? wider(it).Holds(x, y) : it.Holds(x, y);
        });
        return hit == hits.rend() ? nullptr : &*hit;
    }

    namespace {
        void DrawBar(EditorCanvas& c, const EditorModel& m, const EditorLayout& l) {
            constexpr float y = 3;
            const float h = l.barH - 6, text = (l.barH - 8) / 2;
            Fill(c.d, 0, 0, l.guiW, l.barH, kPanelColor, 2);
            Fill(c.d, 0, l.barH, l.guiW, 1, kEdgeColor, 3);
            c.Button("m_watch", 4, y, 20, h, "", {.icon = icon::kBack});
            const bool wide = l.guiW >= 380;
            float x = l.guiW - (wide ? 76.0f : 50.0f);
            c.Button("m_export", x, y, wide ? 72.0f : 46.0f, h, "Export",
                     {.icon = wide ? icon::kDown : nullptr, .primary = true});
            if (wide)
                c.Button("m_play_film", x -= 50, y, 46, h, "Watch");
            c.Button("m_redo", x -= wide ? 46.0f : 40.0f, y, 36, h, "Redo", {.off = !m.canRedo});
            c.Button("m_undo", x -= 38, y, 36, h, "Undo", {.off = !m.canUndo});

            const std::string saved = m.dirty ? "Not saved" : "Saved";
            const float room = x - 36, savedWidth = EditorTextWidth(saved);
            const bool showSaved = room > savedWidth + 60;
            const std::string title =
                Fit(m.title.empty() ? "Replay" : m.title, room - (showSaved ? savedWidth + 9 : 0));
            const float titleWidth = EditorTextWidth(title);
            Text(c.d, 30, text, titleWidth + 4, title);
            if (!showSaved)
                return;
            Text(c.d, 37 + titleWidth, text, savedWidth + 4, saved, kDimColor);
            if (m.dirty)
                c.Hit("m_save", 35 + titleWidth, 3, savedWidth + 6, h);
        }

        // The world shows through the picture, so only what lies around it is painted.
        void DrawPicture(EditorCanvas& c, const EditorModel& m, const EditorLayout& l) {
            const float top = l.barH + 1, right = l.previewX + l.previewW, bottom = l.previewY + l.previewH;
            Fill(c.d, 0, top, l.guiW, l.previewY - top, kBackColor, 2);
            Fill(c.d, 0, l.previewY, l.previewX, l.previewH, kBackColor, 2);
            Fill(c.d, right, l.previewY, l.guiW - right, l.previewH, kBackColor, 2);
            Fill(c.d, 0, bottom, l.guiW, l.dockY - bottom, kBackColor, 2);
            if (l.previewH < 1)
                return;
            Fill(c.d, l.previewX - 1, l.previewY - 1, l.previewW + 2, 1, kEdgeColor, 4);
            Fill(c.d, l.previewX - 1, bottom, l.previewW + 2, 1, kEdgeColor, 4);
            Fill(c.d, l.previewX - 1, l.previewY, 1, l.previewH, kEdgeColor, 4);
            Fill(c.d, right, l.previewY, 1, l.previewH, kEdgeColor, 4);
            const std::string help =
                m.touch ? "Tap the picture to fly" : "WASD flies, the right button looks";
            const bool helps = m.status.empty() && m.flying && EditorTextWidth(help) + 14 <= l.previewW;
            const std::string note = helps ? help : m.status;
            if (note.empty() || l.previewH < 24)
                return;
            const std::string shown = Fit(note, l.areaW - 18);
            const float w = EditorTextWidth(shown) + 10;
            const float x = std::floor((l.areaW - w) / 2), y = bottom - 17;
            Panel(c.d, x, y, w, 14, 25, true);
            Text(c.d, x + 5, y + 3, w - 6, shown, kTextColor, "left", 26);
        }

        void DrawTransport(EditorCanvas& c, const EditorModel& m, const EditorLayout& l) {
            const float viewW = 50, stepW = 20 + l.grow, playW = 26 + l.grow, zoomW = 15 + l.grow;
            const float buttons = stepW * 2 + playW + 4;
            const float y = l.transportY, h = l.transportH, text = y + std::floor((h - 8) / 2);
            c.Field("v_view", 6, y, viewW, h, m.view, m.menu.owner == "v_view");
            const std::string now = FormatReplayTime(m.timeMs), all = "/ " + FormatReplayTime(m.durationMs);
            const float nowW = EditorTextWidth(now) + 4, allW = EditorTextWidth(all) + 2;
            const float from = 6 + viewW + 6;
            float till = l.areaW - 4;
            if (till - from >= buttons + 8 + nowW + allW + 2 * zoomW + 8) {
                c.Button("t_zoomin", till -= zoomW, y, zoomW, h, "+");
                c.Button("t_zoomout", till -= zoomW + 1, y, zoomW, h, "-");
                till -= 6;
            }
            const bool whole = till - from >= buttons + 8 + nowW + allW;
            const float width = buttons + 8 + nowW + (whole ? allW : 0);
            float x = std::floor(std::clamp((l.areaW - width) / 2, from, std::max(from, till - width)));
            c.Button("t_back", x, y, stepW, h, "", {.icon = icon::kRewind});
            c.Button("t_play", x += stepW + 2, y, playW, h, "",
                     {.icon = m.paused || m.ended ? icon::kPlay : icon::kPause});
            c.Button("t_fwd", x += playW + 2, y, stepW, h, "", {.icon = icon::kForward});
            x += stepW + 8;
            Text(c.d, x, text, nowW, now, m.seeking ? kDimColor : kTextColor);
            if (whole)
                Text(c.d, x + nowW, text, allW, all, kDimColor);
        }

        void DrawInput(EditorCanvas& c, const EditorModel& m, const EditorRow& row, float x, float y, float w,
                       float grow) {
            Fill(c.d, x, y + 1, w, 16 + grow, row.on ? kLightGreen : kLineColor, 12);
            Fill(c.d, x + 1, y + 2, w - 2, 14 + grow, kEdgeColor, 12);
            c.Hit(row.id, x, y, w, 18 + grow);
            y += grow / 2;
            if (!row.on) {
                Text(c.d, x + 4, y + 5, w - 6, Fit(row.value, w - 9), kTextColor, "left", 13);
                return;
            }
            std::string tail = row.value;
            while (!tail.empty() && EditorTextWidth(tail) > w - 14) {
                size_t cut = 1;
                while (cut < tail.size() && (static_cast<unsigned char>(tail[cut]) & 0xC0) == 0x80)
                    ++cut;
                tail.erase(0, cut);
            }
            if (tail.size() == row.value.size())
                kit::Label(c.d, x + 4, y + 5, w - 6, "txt studio_text left",
                           TextFieldRuns(row.value, m.caret), "13");
            else
                Text(c.d, x + 4, y + 5, w - 6, tail + (m.caret ? "_" : ""), kTextColor, "left", 13);
        }

        void DrawRow(EditorCanvas& c, const EditorModel& m, const EditorRow& row, float x, float y, float w,
                     float grow) {
            using Kind = EditorRow::Kind;
            constexpr float labelW = 44;
            const float h = 16 + grow, stepW = 13 + grow / 2, text = y + 5 + grow / 2;
            switch (row.kind) {
            case Kind::Header:
                Text(c.d, x, y + 5, w, row.label, kLightGreen);
                break;
            case Kind::Info:
                Text(c.d, x, y + 2, w, Fit(row.label, w), kDimColor);
                break;
            case Kind::Choice:
                Text(c.d, x, text, labelW - 2, row.label, kDimColor);
                c.Field(row.id, x + labelW, y + 1, w - labelW, h, row.value, m.menu.owner == row.id);
                break;
            case Kind::Step:
                Text(c.d, x, text, labelW - 2, row.label, kDimColor);
                c.Button(row.id + ":-", x + labelW, y + 1, stepW, h, "-");
                Text(c.d, x + labelW + stepW, text, w - labelW - 2 * stepW, row.value, kTextColor, "center");
                c.Button(row.id + ":+", x + w - stepW, y + 1, stepW, h, "+");
                break;
            case Kind::Toggle:
                Checkbox(c.d, row.id, x, y + 3 + grow / 2, w, row.label, row.on);
                c.Hit(row.id, x, y + 2, w, 14 + grow);
                break;
            case Kind::Button:
                c.Button(row.id, x, y + 1, w, h, Fit(row.label, w - 6), {.on = row.on, .off = !row.enabled});
                break;
            case Kind::Slider:
                Slider(c.d, row.id, x, y + grow / 2, w, row.label, row.value, row.fraction);
                c.Hit(row.id, x, y + 11 - grow / 2, w, 13 + grow);
                break;
            case Kind::Input:
                DrawInput(c, m, row, x, y, w, grow);
                break;
            }
        }

        void DrawSettings(EditorCanvas& c, const EditorModel& m, const EditorLayout& l) {
            if (l.panelW <= 0 || l.panelH < 24)
                return;
            Panel(c.d, l.panelX, l.panelY, l.panelW, l.panelH, 5);
            const float x = l.panelX + 7, w = l.panelW - 13;
            const float detailW = m.detail.empty() ? 0 : EditorTextWidth(m.detail) + 2;
            Text(c.d, x, l.panelY + 6, w - detailW, Fit(m.heading, w - detailW - 3),
                 m.chosen ? kLightGreen : kTextColor);
            Text(c.d, x + w - detailW, l.panelY + 6, detailW, m.detail, kDimColor, "right");
            Fill(c.d, l.panelX + 2, l.panelY + 17, l.panelW - 4, 1, kLineColor, 6);

            const bool scrolls = EditorPanelMaxScroll(l, m.rows) > 0;
            const float rowW = scrolls ? w - 5 : w;
            float y = l.rowsTop;
            for (size_t i = static_cast<size_t>(std::max(0, m.sideScroll)); i < m.rows.size(); ++i) {
                const EditorRow& row = m.rows[i];
                const float height = EditorRowHeight(l, row);
                if (y + height > l.rowsBottom)
                    break;
                DrawRow(c, m, row, x, y, rowW, l.grow);
                y += height;
            }
            if (!scrolls)
                return;
            const Scrollbar bar = EditorSideScrollbar(l, m.rows, m.sideScroll);
            Fill(c.d, bar.x, bar.top, bar.w, bar.h, kEdgeColor, 12);
            Fill(c.d, bar.x + 1, bar.thumbY, bar.w - 2, bar.thumbH, kDimColor, 13);
        }

        void DrawMenu(EditorCanvas& c, const EditorModel& m, const EditorLayout& l) {
            if (m.menu.items.empty())
                return;
            const auto owner = std::ranges::find(c.hits, m.menu.owner, &EditorHit::id);
            if (owner == c.hits.end())
                return;
            const float pitch = 14 + l.grow;
            float w = owner->w;
            for (const auto& item : m.menu.items)
                w = std::max(w, EditorTextWidth(item.label) + 12);
            const float h = static_cast<float>(m.menu.items.size()) * pitch + 1;
            const float below = owner->y + owner->h;
            const bool right = owner->x + owner->w / 2 > l.guiW / 2;
            const float x =
                std::clamp(right ? owner->x + owner->w - w : owner->x, 2.0f, std::max(2.0f, l.guiW - w - 2));
            float y = below + h <= l.guiH - 2 ? below : std::max(2.0f, owner->y - h);
            c.Hit("menu_shade", 0, 0, l.guiW, l.guiH);
            for (const auto& item : m.menu.items) {
                c.Button(item.id, x, y, w, pitch + 1, item.label,
                         {.on = item.on, .off = !item.enabled, .z = 40});
                y += pitch;
            }
        }
    }

    EditorBuilt BuildEditor(const EditorModel& m, const EditorLayout& l) {
        EditorBuilt out;
        out.doc.scene.theme = Theme::Replay;
        EditorCanvas c{SceneBuilder(out.doc.scene.nodes), out.hits};
        DrawPicture(c, m, l);
        DrawBar(c, m, l);
        DrawTransport(c, m, l);
        DrawSettings(c, m, l);
        DrawEditorDock(c, m, l);
        DrawMenu(c, m, l);
        // The top layer is neither part of the picture nor of a video.
        for (auto& node : out.doc.scene.nodes)
            node.layer = "top";
        return out;
    }
}
