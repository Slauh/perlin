#pragma once
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/SlotMoves.hpp"
#include "client/ui/ItemTooltip.hpp"
#include "client/ui/ScreenPlace.hpp"

#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace perlin {
    // What plugins asked of screens, slots and tooltips.
    struct ModHost::ModScreensState {
        using Clock = std::chrono::steady_clock;

        GameSession* session = nullptr;
        std::map<std::string, std::vector<int>> locks;
        mods::SlotMoves moves;

        // The containers that this session opened last: any other one, and the ender chest.
        std::optional<abi::EventContainerContent> container, enderChest;
        uint64_t contentsSeen = 0;
        bool containerOpen = false;
        Clock::time_point nextContainerRead{}, nextActorSweep{};

        std::unordered_set<std::string> itemNames;
        Clock::time_point itemNamesAt{};

        // Set while plugins are asked about a tooltip.
        std::optional<ui::TooltipExtra> tooltip;
        std::vector<std::pair<std::string, abi::TooltipStyle>> tooltipStyles;
        ui::HudItem tooltipItem;
        ui::TooltipExtra tooltipShown;
        Clock::time_point tooltipAt{};
        // Keys of gfx textures that the interface has a copy of, by plugin and id.
        std::map<std::pair<std::string, uint32_t>, std::string> images;
        std::vector<std::string> oldImages;

        // What plugins want of the open screen, the newest one last.
        struct Transition {
            std::string plugin;
            std::vector<abi::Screen> screens; // empty is all
            ui::ScreenMotion motion;
        };
        std::vector<Transition> transitions;
        struct View {
            std::string plugin;
            abi::ScreenView view;
            std::optional<Clock::time_point> until;
        };
        std::vector<View> views;
        std::map<std::string, std::vector<abi::Screen>> movement;
        std::string bookPlugin; // whose search the recipe book has
        bool bookLeft = false;  // it ended, and the search still has to go

        // The screen of the last frame, for the events.
        abi::EventScreenTransition shown;

        struct Press {
            std::string plugin, id, route; // the route that was open
            int step = 0;
            float backX = 0, backY = 0;
        };
        std::vector<Press> presses;

        struct Drag {
            float x = 0, y = 0, width = 0, height = 0;
            bool active = false;
            float startX = 0, startY = 0, dx = 0, dy = 0;
        };
        std::map<std::pair<std::string, std::string>, Drag> drags;
        bool pointerDown = false;

        // The open screen, the title screen included.
        static abi::Screen Now(const ModHost& host);

        // Plugins that ended. What they left goes before the next frame or call uses any of it.
        std::mutex stoppedMutex;
        std::vector<std::string> stopped;
        std::atomic<bool> hasStopped{false};
        void DropStopped(ModHost& host);
        void Drop(ModHost& host, const std::string& plugin);
        void ClearBook(ModHost& host);
        static abi::Status FindWidget(ModHost& host, const std::string& id, abi::ScreenWidgetRect& out);
        void StepPress(ModHost& host, std::string_view route, float scale);
        template <class Handler> void On(ModHost& host, abi::Op op, Handler handler) {
            host.scope.Register(op, [this, &host, handler = std::move(handler)](
                                        mods::CallContext& ctx, abi::Reader& r, abi::Writer& w) {
                DropStopped(host);
                return handler(ctx, r, w);
            });
        }
        void Register(ModHost& host);
        void Pump(ModHost& host);

        void ApplyLocks() const {
            if (!session)
                return;
            auto& locked = session->Carried().lockedSlots;
            locked.clear();
            for (const auto& [plugin, slots] : locks)
                locked.insert(locked.end(), slots.begin(), slots.end());
        }
        void ApplyTooltipStyle() const {
            if (tooltipStyles.empty())
                return ui::SetTooltipLook({});
            const auto& style = tooltipStyles.back().second;
            ui::SetTooltipLook({style.scale, style.scrollX, style.scrollY, style.alpha,
                                static_cast<int>(style.wrapWidth), style.custom, style.background,
                                style.border, style.borderEnd});
        }
    };
}
