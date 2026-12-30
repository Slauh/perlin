#pragma once
#include "client/systems/config/Options.hpp"
#include "perlin/abi.hpp"

#include <any>
#include <chrono>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace perlin::mods {
    // One option as plugins read and change it.
    struct OptionAccess {
        std::string key;
        std::function<std::string()> get;
        std::function<bool(const std::string&)> set; // empty when plugins only read it
        abi::SettingKind kind = abi::SettingKind::Choice;
        double low = 0, high = 0, step = 0;
        std::vector<std::string> choices{};
        // The value as it is stored, for putting it back exactly.
        std::function<std::any()> own;
        std::function<void(const std::any&)> put;

        void Range(abi::SettingKind wanted, double from, double to, double by) {
            kind = wanted;
            low = from;
            high = to;
            step = by;
        }
    };

    // Works on the options it is given, which have to outlive the table.
    std::vector<OptionAccess> OptionTable(Options& options, std::string_view requested = {});

    // "sound.muteUnfocused" as "Mute Unfocused".
    std::string OptionLabel(std::string_view key);

    // Values that plugins lay over the player's own. The last plugin wins. When the player changes
    // the option meanwhile, that choice stays and the override is gone.
    class OptionOverrides {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;

        // An empty value takes the override of this plugin away.
        abi::Status Set(Options& options, const std::string& plugin, const std::string& key,
                        const std::string& value, TimePoint until);
        void Drop(Options& options, const std::string& plugin);
        void Expire(Options& options, TimePoint now);
        // The player's own values, for a copy that is about to be saved.
        void RestoreOwn(Options& copy) const;
        bool Empty() const {
            return entries.empty();
        }

    private:
        struct Layer {
            std::string plugin, value;
            TimePoint until;
        };
        struct Entry {
            std::any own;
            std::string shown;
            std::vector<Layer> layers;
        };
        // False when nothing is left of the entry.
        static bool Show(OptionAccess& option, Entry& entry);
        template <class Gone> void Remove(Options& options, Gone&& gone);

        std::map<std::string, Entry> entries;
    };
}
