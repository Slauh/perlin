#include "client/ui/ReplayControls.hpp"
#include "util/TextMetrics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "client/ui/SceneKit.hpp"
#include "client/ui/TextFieldRuns.hpp"

namespace perlin::ui {
    namespace {
        std::string N(int v) {
            return std::to_string(v);
        }
        void Button(SceneBuilder& d, const std::string& id, float x, float y, float w,
                    const std::string& label, bool on = false, bool off = false) {
            SceneNode& n = kit::Button(d, id, x, y, w, kit::Plain(label), off);
            if (on)
                n.cls += " on";
        }

        void Rect(SceneBuilder& d, float x, float y, float w, float h, const std::string& color, int z = 6) {
            kit::Rect(d, x, y, std::max(w, 0.0f), std::max(h, 0.0f), color, N(z));
        }

        void Text(SceneBuilder& d, float x, float y, float w, const std::string& text,
                  const std::string& cls = "", const std::string& align = "left") {
            std::string classes = "txt";
            if (!cls.empty())
                classes += " " + cls;
            if (align != "left")
                classes += " " + align;
            kit::Label(d, x, y, w, classes, kit::Plain(text), "6");
        }

        SceneDoc ReplayDoc(int, int) {
            SceneDoc doc;
            doc.scene.theme = Theme::Replay;
            return doc;
        }
    }

    PanelLayout ComputePanelLayout(const PanelModel& m, int guiW, int guiH) {
        PanelLayout l;
        l.w = static_cast<float>(std::max(1, std::min(guiW - 12, m.studio ? 590 : 340)));
        l.x = (static_cast<float>(guiW) - l.w) / 2;
        l.y = 4;
        l.h = static_cast<float>(guiH) - 8;
        l.rowsTop = l.y + (m.studio ? 30 : 14) + (m.tabs.empty() ? 0 : 24);
        const float footer = l.y + l.h - 24 - (m.progress >= 0 ? 12 : 0);
        l.visibleRows = std::max(1, static_cast<int>((footer - 4 - l.rowsTop) / l.rowH));
        return l;
    }

    SceneDoc BuildPanel(const PanelModel& m, int guiW, int guiH) {
        SceneDoc doc = ReplayDoc(guiW, guiH);
        SceneBuilder d(doc.scene.nodes);
        const PanelLayout l = ComputePanelLayout(m, guiW, guiH);
        if (m.exportLayer) {
            SceneNode marker;
            marker.z = "-999";
            marker.layer = "export";
            doc.scene.nodes.push_back(std::move(marker));
        }
        Rect(d, l.x, l.y, l.w, l.h, m.studio ? "#202020f5" : "#000000d0", 1);
        if (m.studio)
            Rect(d, l.x, l.y, l.w, 30, "#383838", 2);
        Rect(d, l.x, l.y, l.w, 1, "#ffffff66", 2);
        Rect(d, l.x, l.y + l.h - 1, l.w, 1, "#ffffff66", 2);
        Text(d, l.x + 6, l.y + 4, l.w - 12, m.title, m.studio ? "accent" : "yellow");
        if (!m.status.empty())
            Text(d, l.x + 6, l.y + (m.studio ? 17 : 4), l.w - 12, m.status, m.studio ? "gray" : "green",
                 m.studio ? "left" : "right");
        if (!m.tabs.empty()) {
            const float tw = (l.w - 8) / static_cast<float>(m.tabs.size());
            for (size_t i = 0; i < m.tabs.size(); i++)
                Button(d, std::string(kPanelTabPrefix) + N(static_cast<int>(i)),
                       l.x + 4 + tw * static_cast<float>(i), l.y + (m.studio ? 32 : 16), tw - 2, m.tabs[i],
                       static_cast<int>(i) == m.tab);
        }
        const float labelW = l.w * 0.38f;
        const float wx = l.x + 6 + labelW;
        const float ww = l.w - 12 - labelW;
        float y = l.rowsTop;
        const int total = static_cast<int>(m.rows.size());
        for (int i = m.scroll; i < total && i < m.scroll + l.visibleRows; i++, y += l.rowH) {
            const PanelRow& r = m.rows[static_cast<size_t>(i)];
            const std::string cls = r.enabled ? "" : "gray";
            switch (r.kind) {
            case PanelRow::Kind::Header:
                Text(d, l.x + 6, y + 8, l.w - 12, r.label, "yellow");
                Rect(d, l.x + 6, y + 19, l.w - 12, 1, "#ffffff33", 2);
                break;
            case PanelRow::Kind::Info:
                Text(d, l.x + 6, y + 6, l.w - 12, r.label + (r.value.empty() ? "" : ": " + r.value), "gray");
                break;
            case PanelRow::Kind::Cycle:
                Text(d, l.x + 6, y + 6, labelW, r.label, cls);
                Button(d, r.id + ":-", wx, y + 1, 16, "<", false, !r.enabled);
                Button(d, r.id + ":+", wx + 18, y + 1, ww - 36, r.value, false, !r.enabled);
                Button(d, r.id + ":n", wx + ww - 16, y + 1, 16, ">", false, !r.enabled);
                break;
            case PanelRow::Kind::Toggle:
                Text(d, l.x + 6, y + 6, labelW, r.label, cls);
                Button(d, r.id, wx, y + 1, ww, r.on ? "On" : "Off", r.on, !r.enabled);
                break;
            case PanelRow::Kind::Button:
                Button(d, r.id, l.x + 6, y + 1, l.w - 12, r.label, false, !r.enabled);
                break;
            case PanelRow::Kind::Field: {
                Text(d, l.x + 6, y + 6, labelW, r.label, cls);
                kit::Rect(d, wx, y + 1, ww, 20, r.focused ? "#ffffff" : "#666666", "5", "", r.id);
                Rect(d, wx + 1, y + 2, ww - 2, 18, "#000000", 6);
                std::string shown = r.value;
                const int maxPx = static_cast<int>(ww) - 8;
                while (!shown.empty() && text::DefaultTextWidth(shown) > maxPx) {
                    size_t cut = 1;
                    while (cut < shown.size() && (static_cast<unsigned char>(shown[cut]) & 0xC0) == 0x80)
                        cut++;
                    shown.erase(0, cut);
                }
                if (r.focused && shown == r.value)
                    kit::Label(d, wx + 4, y + 7, ww - 6, std::string("txt") + (r.enabled ? "" : " gray"),
                               TextFieldRuns(r.value, m.caret), "6");
                else
                    Text(d, wx + 4, y + 7, ww - 6, shown + (r.focused && m.caret ? "_" : ""),
                         r.enabled ? "" : "gray");
                break;
            }
            }
        }
        if (total > l.visibleRows) {
            const auto bar = PanelScrollbar(l, total, m.scroll);
            Rect(d, bar.x, bar.top, bar.w, bar.h, "#333333", 12);
            Rect(d, bar.x, bar.thumbY, bar.w, bar.thumbH, "#aaaaaa", 13);
        }
        float by = l.y + l.h - 24;
        if (m.progress >= 0) {
            Rect(d, l.x + 6, by - 10, l.w - 12, 6, "#333333", 3);
            Rect(d, l.x + 6, by - 10, (l.w - 12) * std::min(1.0f, m.progress), 6, "#55ff55", 4);
        }
        if (!m.buttons.empty()) {
            const float gap = 4;
            const float bw = (l.w - 12 - gap * static_cast<float>(m.buttons.size() - 1)) /
                             static_cast<float>(m.buttons.size());
            for (size_t i = 0; i < m.buttons.size(); i++)
                Button(d, m.buttons[i].id, l.x + 6 + (bw + gap) * static_cast<float>(i), by, bw,
                       m.buttons[i].label, false, !m.buttons[i].enabled);
        }
        if (m.exportLayer) {
            SceneNode marker;
            marker.z = "999";
            marker.layer = "gui";
            doc.scene.nodes.push_back(std::move(marker));
        }
        if (m.studio) {
            for (auto& node : doc.scene.nodes) {
                if (node.cls.find("btn") != std::string::npos) {
                    if (node.id == "ex_export")
                        node.cls += " on";
                } else if (node.cls.find("txt") != std::string::npos) {
                    node.cls += " studio_text";
                }
            }
        }
        return doc;
    }

}
