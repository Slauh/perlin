#pragma once
#include "OptionsModel.hpp"
#include "client/ui/Scene.hpp"
#include "client/ui/Scrollbar.hpp"
#include <cmath>
#include <optional>
#include <utility>

namespace perlin::screen::settings {
    struct PackControls {
        static constexpr int packButton = 56, packStep = 24, packTools = packButton + 2 * packStep;
        static constexpr int gear = 20;
        static bool Gear(const OptRow& r) {
            return r.configure && !r.selection && !r.clearKey;
        }
        // Where the gear begins, counted from the end of the row.
        static int GearOffset(const OptRow& r) {
            return (r.packIndex >= 0 ? packTools : packButton) + packStep;
        }
        static int PackWidth(const OptRow& r) {
            return Gear(r) ? GearOffset(r) : (r.packIndex >= 0 ? packTools : packButton);
        }
    };

    struct View : PackControls {
        Layout layout;
        int dropX = 0, dropY = 0, dropW = 0, visible = 0, hot = -1;
        int scroll, side, hover = -1, navHover = -1, hint = -1;
        std::optional<std::pair<int, int>> pointer;
        ui::Scrollbar bar, sideBar;
        bool reset = false, down = false, mod = false;
        explicit View(int w, int h) : layout(w, h), scroll(0), side(0) {}
        // Places the rows and breaks their titles and notes into lines.
        void Arrange(std::vector<OptRow>& rows);
        int RowY(int i) const {
            return layout.top + 2 + layout.row[i] - scroll;
        }
        int ControlX() const {
            return layout.End() - layout.control;
        }
        bool Tools(const OptRow& r) const {
            return r.clearKey || (!mod && !r.icon.empty());
        }
        bool StackTools(bool binding = false) const {
            return layout.End() - layout.TextX() < (binding ? 340 : 230);
        }
        bool Stacked(const OptRow& r) const {
            return Tools(r) && StackTools(bool(r.clearKey));
        }
        int ToolsWidth() const {
            return std::min(240, layout.End() - layout.TextX());
        }
        int ActionWidth() const {
            return ToolsWidth() < 216 ? 40 : 52;
        }
        int ActionStep() const {
            return ActionWidth() + 6;
        }
        int BindingWidth() const {
            return ToolsWidth() - 2 * ActionStep();
        }
        int ToolY(int y, int height, bool binding = false) const {
            return StackTools(binding) ? y + height - 25 : y + height / 2 - 10;
        }
        int Height(int i) const {
            return (i + 1 < int(layout.row.size()) ? layout.row[i + 1] : layout.height - layout.tail) -
                   layout.row[i];
        }
        int TitleX(const OptRow& r) const {
            return layout.TextX() + (r.icon.empty() ? 0 : 34);
        }
        // Where the control of a row begins, and its title has to end.
        int ControlLeft(const OptRow& r) const;
        bool Switch(const OptRow& r) const {
            return r.toggle ||
                   (!mod && r.fraction < 0 && !r.action && !r.choice && !r.selection && !Tools(r) &&
                    (r.value == options_detail::OnOff(true) || r.value == options_detail::OnOff(false)));
        }
        // Nothing to aim at: a tap anywhere on such a row runs it.
        bool Whole(const OptRow& r) const {
            return r.fraction < 0 && r.value.empty() && !(mod && r.action) && !r.toggle && !r.selection &&
                   !Tools(r) && r.items.empty();
        }
        // A finger has no hover. On the title it asks for the description, elsewhere it uses the control.
        bool OnLabel(int i, const OptRow& r, float x, float y) const {
            if (Stacked(r))
                return y < ToolY(RowY(i), Height(i), bool(r.clearKey));
            return Whole(r) || x < (Switch(r) ? ControlX() : ControlLeft(r));
        }
        // Picks the row to explain. Returns true when a finger lifted from a row that runs as a whole.
        bool Explain(RowHint& state, const std::vector<OptRow>& rows, RowHint::Clock::time_point now,
                     RowHint::Pointer pointer);
        // The touch asked for the description of the hovered row and must not change the setting.
        bool Asks(const std::vector<OptRow>& rows, float x, float y) const {
            return hover >= 0 && !rows[hover].description.empty() && OnLabel(hover, rows[hover], x, y);
        }
        float Fraction(float x) const {
            return std::clamp((x - ControlX() - 6.f) / (layout.slider - 12.f), 0.f, 1.f);
        }
    };

    void DrawSwitch(ui::SceneBuilder&, int, int, bool, bool, bool);
    void DrawRows(ui::SceneBuilder&, const OptionsModel&, const State&, const View&);
    void DrawHint(ui::SceneBuilder&, const OptionsModel&, const View&, int w, int h);

    struct SettingsPopup {
        int y, visible, first;
        static SettingsPopup Place(int top, int bottom, int row, int height, int total, int first) {
            if (total <= 0)
                return {top, 0, 0};
            const int below = bottom - row - height;
            const int above = row - top;
            const int n = std::clamp(std::min(total, std::max(above, below) / 18), 1, 8);
            const int y = below >= n * 18 ? row + height : row - n * 18;
            return {std::clamp(y, top, std::max(top, bottom - n * 18)), n, std::clamp(first, 0, total - n)};
        }
    };
    struct SettingsLayout {
        int margin, left, split, right, top, bottom, footer, control, slider, button;
        std::array<int, count> nav{};
        int sideHeight = 0;
        std::vector<int> row;
        int height = 0;
        SettingsLayout(int w, int h) {
            margin = w >= 550 ? 12 : 5;
            left = margin;
            right = w - margin;
            split = left + std::clamp(w / 4, std::min(112, w / 3), 160);
            top = margin + 25;
            footer = h - margin - 20;
            bottom = footer - 5;
            const int space = right - split - 22;
            control = std::max(50, std::min(space / 2, std::max(92, space * 39 / 100)));
            // Keep the thumb range stable as digits change during a drag.
            slider = control < 132 ? control - 2 : control - 76;
            button = std::clamp(w / 6, 53, 112);
            for (int i = 0; i < count; ++i) {
                if (*categories[i].group)
                    sideHeight += 19;
                nav[i] = sideHeight;
                sideHeight += 19;
            }
        }
        int viewport() const {
            return bottom - top - 4;
        }
        void Add(bool header, bool description) {
            row.push_back(height);
            height += header ? 20 : description ? 34 : 26;
        }
    };
    struct SettingsView : PackControls {
        SettingsLayout layout;
        int dropX = 0, dropY = 0, dropW = 0, visible = 0, hot = -1;
        int scroll, side, hover = -1, navHover = -1;
        ui::Scrollbar bar, sideBar;
        bool reset = false, down = false;
        explicit SettingsView(int w, int h) : layout(w, h), scroll(0), side(0) {}
        int RowY(int i) const {
            return layout.top + 2 + layout.row[i] - scroll;
        }
        int ControlX() const {
            return layout.right - 12 - layout.control;
        }
        int PackEnd() const {
            return layout.right - 12;
        }
        static constexpr int switchWidth = 34;
        static int TrackY(const OptRow& row, int middle) {
            return middle + (row.stackCaption ? 6 : 0);
        }
        // Inline descriptions can span several lines. Only the control starts a change.
        bool HitControl(const OptRow& row, float x, float y, int i) const {
            const int middle = RowY(i) + Height(i) / 2;
            if (row.toggle)
                return x >= PackEnd() - switchWidth - 2 && x < PackEnd() + 2 && std::abs(y - middle) < 10;
            if (row.fraction >= 0)
                return x >= ControlX() && x < ControlX() + layout.slider &&
                       std::abs(y - TrackY(row, middle)) < 10;
            return true;
        }
        // The number beside or above a slider. A click on it asks for another one.
        bool HitValue(const OptRow& row, float x, float y, int i) const {
            if (row.fraction < 0 || !row.numericInput || row.locked || row.category == Page::World ||
                x >= PackEnd() + 2)
                return false;
            const int middle = RowY(i) + Height(i) / 2;
            return row.stackCaption ? x >= ControlX() && y >= middle - 18 && y <= middle - 4
                                    : x >= ControlX() + layout.slider + 4 && std::abs(y - middle) < 10;
        }
        bool StackTools(bool binding = false) const {
            return layout.right - layout.split < (binding ? 390 : 265);
        }
        int ToolsWidth() const {
            return std::min(240, layout.right - layout.split - 28);
        }
        bool HitGear(const OptRow& r, float x, float y, int i) const {
            const int left = PackEnd() - GearOffset(r);
            const int top = ToolY(RowY(i), Height(i));
            return Gear(r) && x >= left && x < left + gear && y >= top && y < top + 20;
        }
        void Arrange(std::vector<OptRow>& rows);
        int ActionWidth() const {
            return ToolsWidth() < 216 ? 40 : 52;
        }
        int ActionStep() const {
            return ActionWidth() + 6;
        }
        int BindingWidth() const {
            return ToolsWidth() - 2 * ActionStep();
        }
        // The button that gives an action another key ends where the binding would.
        static constexpr int addWidth = 20, addStep = addWidth + 4;
        int BindingWidth(const OptRow& r) const {
            return BindingWidth() - (r.addKey ? addStep : 0);
        }
        int AddOffset() const {
            return 2 * ActionStep() + addWidth;
        }
        int ToolY(int y, int height, bool binding = false) const {
            return StackTools(binding) ? y + height - 26 : y + height / 2 - 10;
        }
        int Height(int i) const {
            return (i + 1 < int(layout.row.size()) ? layout.row[i + 1] : layout.height) - layout.row[i];
        }
        float Fraction(float x) const {
            return std::clamp((x - ControlX() - 6.f) / (layout.slider - 12.f), 0.f, 1.f);
        }
    };

    void DrawRows(ui::SceneBuilder&, const OptionsModel&, const State&, const SettingsView&);
    ui::SceneDoc Draw(const OptionsModel& model, const State& state, const SettingsView& view, int w, int h,
                      const std::string& searchText);
}
