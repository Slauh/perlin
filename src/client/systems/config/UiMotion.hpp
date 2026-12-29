#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>

namespace perlin::motion {
    enum Field {
        Slide, Push, FromX, FadeIn, Backdrop, Lifetime, Exit, Size, ArrivalCurve, Width, MoveX,
        MoveY, FromY, StartSize, Settle, TextDelay, PushCurve, Stagger, MaxDelay, Rows, ExitCurve,
        EndSize, FadeStart, Wipe, Spacing, Left, Bottom, Fit, Opacity, Older, Shadow, AlphaCurve,
        Speedup, Reveal, Arc, Follow, StartAlpha, EndAlpha, Inset, Edge, FieldCount
    };
    struct Range {
        const char* name;
        int low, high;
        const char* unit;
        int group;
    };
    inline constexpr Range fields[] = {
        {"Slide time", 0, 850, " ms", 0},
        {"Push time", 0, 800, " ms", 1},
        {"From X", -100, 100, " px", 0},
        {"Fade in", 0, 500, " ms", 0},
        {"Backdrop", 0, 100, "%", 4},
        {"Visible for", 2, 35, " s", 2},
        {"Exit time", 0, 1100, " ms", 2},
        {"Text size", 65, 150, "%", 3},
        {"Easing", 0, 8, "", 0},
        {"Width", 25, 100, "%", 3},
        {"Move X", -120, 120, " px", 2},
        {"Move Y", -18, 18, " px", 2},
        {"From Y", -12, 24, " px", 0},
        {"Starting size", 65, 125, "%", 0},
        {"Settle distance", 0, 8, " px", 0},
        {"Text delay", 0, 140, " ms", 0},
        {"Easing", 0, 8, "", 1},
        {"Stagger in bursts", 0, 160, " ms", 1},
        {"Maximum delay", 0, 500, " ms", 1},
        {"Visible rows", 2, 18, "", 1},
        {"Easing", 0, 8, "", 2},
        {"End size", 55, 120, "%", 2},
        {"Fade starts", 0, 100, "%", 2},
        {"Wipe from right", 0, 100, "%", 2},
        {"Line spacing", 0, 8, " px", 3},
        {"Left margin", 0, 90, " px", 3},
        {"Bottom margin", 25, 110, " px", 3},
        {"Background width", 0, 1, "", 3},
        {"Text opacity", 20, 100, "%", 4},
        {"Older messages", 20, 100, "%", 4},
        {"Shadow", 0, 1, "", 4},
        {"Opacity curve", 0, 8, "", 4},
        {"Burst speedup", 0, 70, "%", 1},
        {"Reveal from left", 0, 100, "%", 0},
        {"Exit arc", -12, 12, " px", 2},
        {"Backdrop follows X", 0, 100, "%", 4},
        {"Start opacity", 0, 100, "%", 0},
        {"End opacity", 0, 100, "%", 2},
        {"Text inset", 1, 12, " px", 3},
        {"Top edge fade", 0, 100, "%", 1},
    };
    static_assert(std::size(fields) == FieldCount);
    inline constexpr const char* groups[] = {"Arrival", "Stack", "Exit", "Layout", "Opacity"};
    inline constexpr const char* curves[] = {"Linear", "Smoothstep", "Cubic out", "Quartic out", "Sine out", "Cubic in", "Sine in", "Exponential out", "Quintic smooth"};
    inline constexpr const char* chatNames[] = {"Smooth lift", "Quick chat", "Soft float", "Spring", "Side swipe", "Curtain", "Subtle", "Fade only", "Instant"};
    using Values = std::array<int, FieldCount>;
    inline constexpr Values presets[] = {
        // Smooth lift
        {275, 240, -13, 86, 50, 10, 340, 100, 3, 100, -28, -4, 2, 98, 1, 18, 2, 48, 155, 10, 6, 96,
         28, 35, 0, 0, 60, 0, 100, 100, 1, 1, 20, 0, -1, 45, 0, 0, 4, 45},
        // Quick chat
        {145, 124, -7, 55, 50, 10, 175, 100, 3, 100, -15, -2, 0, 100, 0, 0, 2, 24, 155, 10, 6, 100,
         28, 0, 0, 0, 60, 0, 100, 100, 1, 1, 20, 0, 0, 45, 0, 0, 4, 45},
        // Soft float
        {430, 370, 0, 180, 50, 10, 470, 100, 4, 100, 0, -10, 6, 100, 0, 18, 1, 48, 155, 10, 1, 100,
         28, 0, 0, 0, 60, 0, 100, 100, 1, 1, 20, 0, 0, 45, 0, 0, 4, 45},
        // Spring
        {360, 245, 18, 90, 50, 10, 255, 100, 3, 100, 24, -4, 5, 86, 4, 18, 2, 48, 155, 10, 6, 85, 28,
         0, 0, 0, 60, 0, 100, 100, 1, 1, 20, 0, -4, 45, 0, 0, 4, 45},
        // Side swipe
        {300, 200, -38, 110, 50, 10, 310, 100, 3, 100, -74, 0, 0, 100, 0, 18, 2, 48, 155, 10, 5, 100,
         28, 85, 0, 0, 60, 0, 100, 100, 1, 1, 20, 0, 0, 100, 0, 0, 4, 45},
        // Curtain
        {420, 255, 0, 40, 50, 10, 420, 100, 2, 100, 0, 0, 0, 100, 0, 18, 2, 48, 155, 10, 1, 100, 80,
         100, 0, 0, 60, 0, 100, 100, 1, 1, 20, 100, 0, 45, 0, 0, 4, 45},
        // Subtle
        {185, 165, -4, 100, 50, 10, 240, 100, 3, 100, -6, -2, 0, 100, 0, 18, 2, 48, 155, 10, 6, 100,
         28, 0, 0, 0, 60, 0, 100, 100, 1, 1, 20, 0, 0, 0, 0, 0, 4, 45},
        // Fade only
        {180, 0, 0, 180, 50, 10, 350, 100, 3, 100, 0, 0, 0, 100, 0, 0, 2, 0, 155, 10, 6, 100, 0, 0,
         0, 0, 60, 0, 100, 100, 1, 1, 20, 0, 0, 45, 0, 0, 4, 45},
        // Instant
        {0, 0, 0, 0, 50, 10, 0, 100, 3, 100, -28, -4, 0, 98, 0, 0, 2, 0, 155, 10, 6, 96, 28, 35, 0,
         0, 60, 0, 100, 100, 1, 1, 20, 0, -1, 45, 0, 0, 4, 45},
    };
    struct Chat {
        bool enabled = true, push = true;
        int style = 0;
        Values values = presets[0];
        void Select(int index) {
            style = std::clamp(index, 0, 8);
            values = presets[style];
            push = style < 7;
        }
        void Validate() {
            style = std::clamp(style, 0, 8);
            for (size_t i = 0; i < values.size(); ++i)
                values[i] = std::clamp(values[i], fields[i].low, fields[i].high);
        }
        bool operator==(const Chat&) const = default;
    };

    inline constexpr const char* panelNames[] = {"Inventory", "Creative", "Chest", "Server form", "Pause menu", "Emote wheel"};
    inline constexpr const char* styles[] = {"Spring pop", "Soft glide", "Quick snap", "Linear fade"};
    enum PanelField { OpenTime, CloseTime, StartScale, Overshoot, OffsetX, OffsetY, Dim, EndScale, OpenEase, CloseEase };
    // Overshoot is in half-percent steps to preserve the softer inventory preset.
    inline constexpr Range panelFields[] = {
        {"Open time",120,600," ms",0}, {"Close time",90,420," ms",0},
        {"Starting size",25,100,"%",0}, {"Overshoot",0,24,"%",0},
        {"X offset",-65,65," px",0}, {"Y offset",-65,65," px",0},
        {"Backdrop dim",0,90,"%",0}, {"Closing size",25,100,"%",0},
        {"Opening ease",120,400,"%",0}, {"Closing ease",120,400,"%",0}
    };
    using PanelValues = std::array<int, 10>;
    inline constexpr PanelValues panelPresets[] = {
        {330,185,56,10,0,23,72,76,235,175}, {360,230,88,2,0,28,65,90,190,145},
        {215,135,74,6,0,10,70,65,310,240}, {200,200,100,0,0,0,65,100,100,100}
    };
    struct Panel {
        bool enabled = true, lift = true;
        int style = 0;
        PanelValues values = panelPresets[0];
        void Select(int index, int screen) {
            style = std::clamp(index, 0, 3);
            lift = style != 3;
            values = panelPresets[style];
            if (screen < 2) {
                if (!style)
                    values = {310,180,62,3,0,19,72,76,235,175};
                values[Overshoot] = std::min(3, values[Overshoot]);
            }
        }
        void Validate() {
            style = std::clamp(style, 0, 3);
            for (size_t i = 0; i < values.size(); ++i)
                values[i] = std::clamp(values[i], panelFields[i].low, panelFields[i].high);
        }
        bool operator==(const Panel&) const = default;
    };
    inline Panel DefaultPanel(int screen) {
        Panel p;
        p.Select(0, screen);
        if (screen == 4)
            p.values = {245, 155, 88, 3, 0, 14, 64, 92, 245, 180};
        if (screen == 5)
            p.values = {215, 140, 72, 6, 0, 0, 72, 78, 260, 180};
        return p;
    }
    struct HudEffects {
        bool hotbar = true, item = true, action = true;
        int travel = 135, curve = 2, duration = 210, distance = 9, exitDistance = 5;
        bool operator==(const HudEffects&) const = default;
    };
    using Panels = std::array<Panel, 6>;
    struct Settings {
        Chat chat{};
        std::array<Panel, 4> panels{DefaultPanel(0), DefaultPanel(1), DefaultPanel(2), DefaultPanel(3)};
        // Keep the original four-element array readable in existing settings files.
        Panel pause = DefaultPanel(4), wheel = DefaultPanel(5);
        HudEffects hud{};
        Panel& Screen(int i) {
            return i == 4 ? pause : i == 5 ? wheel : panels.at(i);
        }
        Panels AllPanels() const {
            return {panels[0], panels[1], panels[2], panels[3], pause, wheel};
        }
        void Validate() {
            chat.Validate();
            chat.values[Left] = 0; // Reserved index in older presets.
            for (auto& p : panels)
                p.Validate();
            pause.Validate();
            wheel.Validate();
            hud.travel = std::clamp(hud.travel, 40, 450);
            hud.curve = std::clamp(hud.curve, 0, 8);
            hud.duration = std::clamp(hud.duration, 60, 500);
            hud.distance = std::clamp(hud.distance, 0, 24);
            hud.exitDistance = std::clamp(hud.exitDistance, 0, 18);
        }
        bool operator==(const Settings&) const = default;
    };
}
