#pragma once
#include "client/ui/Scrollbar.hpp"
#include "client/ui/Scene.hpp"
#include "client/ui/ReplayEditorLayout.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace perlin::ui {
    std::string FormatReplayTime(double ms);

    struct PanelRow {
        enum class Kind { Header, Cycle, Field, Toggle, Button, Info } kind = Kind::Info;
        std::string id, label, value;
        bool enabled = true, focused = false, on = false;
    };
    struct PanelButton {
        std::string id, label;
        bool enabled = true;
    };
    struct PanelModel {
        std::string title, status;
        std::vector<std::string> tabs;
        int tab = 0;
        std::vector<PanelRow> rows;
        std::vector<PanelButton> buttons;
        int scroll = 0;
        bool caret = false;
        float progress = -1;
        bool exportLayer = false;
        bool studio = false;
    };
    struct PanelLayout {
        float x = 0, y = 0, w = 0, h = 0;
        float rowsTop = 0, rowH = 22;
        int visibleRows = 1;
    };
    PanelLayout ComputePanelLayout(const PanelModel& m, int guiW, int guiH);
    inline Scrollbar PanelScrollbar(const PanelLayout& l, int total, int scroll) {
        return MakeScrollbar(l.x + l.w - 7, l.rowsTop, l.visibleRows * l.rowH, total * l.rowH,
                             static_cast<float>(scroll),
                             static_cast<float>(std::max(0, total - l.visibleRows)), 8);
    }
    SceneDoc BuildPanel(const PanelModel& m, int guiW, int guiH);
    inline constexpr const char* kPanelTabPrefix = "pn_tab";

    struct EditorRow {
        enum class Kind { Header, Info, Cycle, Toggle, Button } kind = Kind::Info;
        std::string id, label, value;
        bool on = false, enabled = true;
    };
    struct EditorModel {
        double timeMs = 0, durationMs = 1, viewStartMs = 0, viewSpanMs = 1, inMs = -1, outMs = -1;
        bool paused = false, ended = false, catching = false;
        std::string cameraLabel, status, title;
        bool hideHud = true;
        std::vector<double> keyMs[3];
        std::vector<double> markerMs;
        struct Clip {
            int kind;
            double start, end;
            std::string label;
        };
        std::vector<Clip> clips;
        int inspectorTab = static_cast<int>(ReplayInspector::Help), mediaSelection = -1;
        bool dirty = false, canUndo = false, canRedo = false;
        bool hasRange = false, showAdvanced = false, fitPreview = true, inspector = true;
        int selTrack = -1, selIndex = -1;
        std::vector<EditorRow> rows;
        int sideScroll = 0;
        int dragKind = static_cast<int>(ReplayDrag::Idle);
    };
    inline Scrollbar EditorSideScrollbar(const EditorLayout& l, int total, int scroll) {
        return MakeScrollbar(l.guiW - 7, l.rowsTop, l.sideVisibleRows * l.rowH, total * l.rowH,
                             static_cast<float>(scroll),
                             static_cast<float>(std::max(0, total - l.sideVisibleRows)), 8);
    }
    struct EditorHit {
        std::string id;
        float x = 0, y = 0, w = 0, h = 0;
    };
    struct EditorBuilt {
        SceneDoc doc;
        std::vector<EditorHit> hits;
    };
    EditorBuilt BuildEditor(const EditorModel& m, const EditorLayout& l);
    inline EditorBuilt BuildEditor(const EditorModel& m, int guiW, int guiH) {
        return BuildEditor(m, ComputeEditorLayout(guiW, guiH, {}, kAllEditorTracks));
    }
    std::string FormatReplayTimeMs(double ms);
    inline double EditorTimeAtX(const EditorLayout& l, const EditorModel& m, float x) {
        return m.viewStartMs +
               static_cast<double>((x - l.tlX0) / std::max(1.0f, l.tlX1 - l.tlX0)) * m.viewSpanMs;
    }
    inline float EditorXAtTime(const EditorLayout& l, const EditorModel& m, double t) {
        return l.tlX0 +
               static_cast<float>((t - m.viewStartMs) / std::max(1.0, m.viewSpanMs)) * (l.tlX1 - l.tlX0);
    }
}
