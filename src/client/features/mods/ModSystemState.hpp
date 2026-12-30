#pragma once
#include "client/features/mods/ModHost.hpp"
#include "client/features/mods/ModOptions.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/features/mods/PackCatalog.hpp"

#include <algorithm>
#include <bitset>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace perlin {
    struct ModHost::ModSystemState {
        struct Steering {
            std::string plugin;
            MoveCommand command;
            TimePoint until;
        };
        struct TextField {
            float x = 0, y = 0, width = 0, height = 0;
        };
        struct Pointer {
            std::string plugin, shape;
            bool visible = true;
        };
        struct Music {
            std::string plugin, track;
            TimePoint asked;
            uint32_t fadeMs = 0;
            uint64_t voice = 0;
        };

        mutable std::mutex mutex;
        std::map<std::string, std::map<Action, TimePoint>> consumed, held;
        std::vector<Steering> steering; // the last one counts
        std::map<std::string, TextField> fields;
        std::optional<Pointer> pointer;
        std::map<int, std::string> rumbling, lit; // gamepads and the plugin that used them last
        std::shared_ptr<mods::PackCatalog> packs;

        mods::OptionOverrides overrides;
        std::map<std::string, std::string> optionValues; // as last reported
        TimePoint nextOptionCheck{};

        // The sound that SoundStarting is being asked about.
        audio::SoundSystem::Starting* starting = nullptr;
        uint64_t startingId = 0;

        std::optional<Music> music;
        std::map<uint64_t, TimePoint> fadingMusic; // voices to stop
        std::set<std::string> musicHolds;

        std::optional<abi::MediaState> media; // as last reported
        TimePoint nextMedia{};

        uint32_t watched = 0; // bits of the input events that have a hook
        bool soundsWatched = false;
        TimePoint started = Clock::now();
    };

    namespace mods {
        // The end of a lease. No ticks keep it until it is replaced.
        inline std::chrono::steady_clock::time_point LeaseEnd(int32_t ticks) {
            return ticks == 0 ? std::chrono::steady_clock::time_point::max()
                              : OverrideNow() + kHostTick * std::min(ticks, kMaxOverlayTicks);
        }

        // Accepts the name of an action with and without "key." in front.
        std::optional<Action> ParseAction(std::string_view name);

        void SetupSystemInput(ModHost& host);
        void PumpSystemInput(ModHost& host);
        void DropSystemInput(ModHost& host, const std::string& plugin);

        void SetupSystemDevices(ModHost& host);
        void PumpSystemDevices(ModHost& host);
        void DropSystemDevices(ModHost& host, const std::string& plugin);

        void SetupSystemPacks(ModHost& host);
        void SetupSystemPackets(ModHost& host);

        void SetupSystemOptions(ModHost& host);
        void PumpSystemOptions(ModHost& host);

        void SetupSystemSounds(ModHost& host);
        void PumpSystemSounds(ModHost& host);
        void DropSystemSounds(ModHost& host, const std::string& plugin);

        // A call that takes nothing.
        inline bool NoArguments(const abi::Reader& r) {
            return r.Ok() && !r.Remaining();
        }
    }
}
