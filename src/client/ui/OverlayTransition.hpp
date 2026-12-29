#pragma once
#include "client/ui/Scene.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <utility>

namespace perlin::ui {
    inline constexpr int kSlotDocument = 0, kSlotServer = 1, kSlotPlugin = 2, kSlotExit = 3, kSlotOverlay = 4;
    inline constexpr std::array<int, 4> kUiInputSlots{kSlotOverlay, kSlotPlugin, kSlotServer, kSlotDocument};
    inline constexpr std::array<int, 5> kUiDrawSlots{kSlotDocument, kSlotServer, kSlotPlugin, kSlotExit,
                                                     kSlotOverlay};

    // Connection screens can run without a HUD update, leaving the last world's
    // document and server controls cached beneath the overlay.
    constexpr bool SlotVisible(int slot, Theme overlay) {
        if (slot == kSlotOverlay || slot == kSlotPlugin)
            return true;
        return overlay != Theme::Loading && overlay != Theme::Download && overlay != Theme::Disconnect &&
               overlay != Theme::Title;
    }

    // An outgoing layer retains visuals only. The caller clears the previous
    // outgoing slot before moving the currently interactive document into it.
    template <class Slot> bool DetachOverlaySlot(Slot& active, Slot& exiting) {
        if (!active.current || exiting.current)
            return false;
        std::swap(active, exiting);
        return true;
    }
    struct ExitVisualLifetime {
        using Clock = std::chrono::steady_clock;
        Clock::time_point deadline{};
        bool Active(Clock::time_point now) const {
            return now < deadline;
        }
    };

    // The screens of a world that fade in and out: containers, server forms and in-game menus.
    constexpr bool ScreenFades(Theme theme) {
        return theme == Theme::Inventory || theme == Theme::Creative || theme == Theme::Chest ||
               theme == Theme::Form || theme == Theme::Hud || theme == Theme::Pause ||
               theme == Theme::EmoteWheel;
    }

    // How visible the screen is. A screen that replaces another one goes on from where that one was.
    class ScreenFade {
    public:
        using Clock = std::chrono::steady_clock;
        static constexpr std::chrono::milliseconds kDuration{200};
        void Open(Clock::time_point now) {
            Turn(true, now);
        }
        void Close(Clock::time_point now) {
            Turn(false, now);
        }
        float Opacity(Clock::time_point now) const {
            const float passed = std::chrono::duration<float>(now - since).count() /
                                 std::chrono::duration<float>(kDuration).count();
            return std::clamp(opening ? from + passed : from - passed, 0.0f, 1.0f);
        }

    private:
        void Turn(bool open, Clock::time_point now) {
            from = Opacity(now);
            opening = open;
            since = now;
        }
        Clock::time_point since{};
        float from = 0.0f;
        bool opening = false;
    };
}
