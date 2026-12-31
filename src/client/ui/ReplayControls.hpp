#pragma once
#include "client/ui/Scrollbar.hpp"
#include "client/ui/Scene.hpp"
#include "client/ui/ReplayEditorLayout.hpp"

#include <algorithm>
#include <array>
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
        enum class Kind { Header, Info, Keys, Step, Toggle, Button, Slider, Choice, Input } kind = Kind::Info;
        std::string id, label, value; // of Keys: what they do, and the keys in lines
        bool on = false, enabled = true;
        float fraction = 0;

        float Height() const;
    };
    struct EditorMenu {
        struct Item {
            std::string id, label;
            bool on = false, enabled = true;
        };
        std::string owner; // the button it hangs from, empty while no menu is open
        std::vector<Item> items;
    };
    // The size of the pictures of the shots.
    inline constexpr int kShotPictureW = 160, kShotPictureH = 90;
    // Something on a row of the time line, such as a speed or a text.
    struct EditorBar {
        std::string id;
        double start = 0, end = 0;
        std::string label;
        const char* color = "";
        bool chosen = false;
        bool startMoves = true, endMoves = false;
    };
    struct EditorModel {
        bool touch = false;
        double timeMs = 0, durationMs = 1, viewStartMs = 0, viewSpanMs = 1, inMs = -1, outMs = -1;
        bool paused = false, ended = false, seeking = false, flying = false;
        bool dirty = false, canUndo = false, canRedo = false;
        std::string title, status, view;
        struct Shot {
            double start = 0, end = 0;
            std::string name, picture;
            bool chosen = false;
        };
        std::vector<Shot> shots;
        std::array<std::vector<EditorBar>, kEditorTrackCount> tracks;
        struct Mark {
            double timeMs = 0;
            std::string name;
        };
        std::vector<Mark> marks;

        std::string heading, detail; // of the settings
        int page = 0;                // of the settings while nothing is chosen
        float keysWidth = 0;         // room for the keys, so that the texts beside them line up
        bool chosen = false;
        std::vector<EditorRow> rows;
        int sideScroll = 0;
        bool caret = false;
        EditorMenu menu;

        std::vector<EditorBar>& Track(EditorTrack track) {
            return tracks[static_cast<size_t>(track)];
        }
        const std::vector<EditorBar>& Track(EditorTrack track) const {
            return tracks[static_cast<size_t>(track)];
        }
    };
    float EditorRowHeight(const EditorLayout& l, const EditorRow& row);
    // The first row that may stand at the top of the settings when they are scrolled to the end.
    int EditorPanelMaxScroll(const EditorLayout& l, const std::vector<EditorRow>& rows);
    Scrollbar EditorSideScrollbar(const EditorLayout& l, const std::vector<EditorRow>& rows, int scroll);
    struct EditorHit {
        std::string id;
        float x = 0, y = 0, w = 0, h = 0;
        bool Holds(float px, float py) const {
            return px >= x && px < x + w && py >= y && py < y + h;
        }
    };
    struct EditorBuilt {
        SceneDoc doc;
        std::vector<EditorHit> hits; // the last one that holds the pointer is on top
        // A finger that lands within `reach` of something small means it.
        const EditorHit* At(float x, float y, float reach = 0) const;
    };
    EditorBuilt BuildEditor(const EditorModel& m, const EditorLayout& l);
    std::string FormatReplayTimeMs(double ms);
    std::string FormatReplayTenths(double ms);
    inline double EditorTimeAtX(const EditorLayout& l, const EditorModel& m, float x) {
        return m.viewStartMs +
               static_cast<double>((x - l.tlX0) / std::max(1.0f, l.tlX1 - l.tlX0)) * m.viewSpanMs;
    }
    inline float EditorXAtTime(const EditorLayout& l, const EditorModel& m, double t) {
        return l.tlX0 +
               static_cast<float>((t - m.viewStartMs) / std::max(1.0, m.viewSpanMs)) * (l.tlX1 - l.tlX0);
    }
}
