#pragma once
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace perlin::mods::cull {
    using TimePoint = std::chrono::steady_clock::time_point;

    // One value per plugin that ends at a time, or stays while the plugin runs.
    template <class T> class Leases {
    public:
        void Set(const std::string& plugin, T value, TimePoint until) {
            entries.insert_or_assign(plugin, Entry{std::move(value), until});
        }
        bool Drop(const std::string& plugin) {
            return entries.erase(plugin) != 0;
        }
        // True when one of them ended.
        bool Expire(TimePoint now) {
            return std::erase_if(entries, [&](const auto& entry) {
                       return now >= entry.second.until;
                   }) != 0;
        }
        bool Clear() {
            const bool any = !entries.empty();
            entries.clear();
            return any;
        }
        bool Empty() const {
            return entries.empty();
        }
        // In the order of the plugin names.
        template <class Visit> void Each(Visit&& visit) const {
            for (const auto& [plugin, entry] : entries)
                visit(plugin, entry.value);
        }

    private:
        struct Entry {
            T value;
            TimePoint until;
        };
        std::map<std::string, Entry> entries;
    };

    struct ActorList {
        std::vector<uint64_t> ids;
        bool nameTags = false;
    };

    // The value says whether the name tag stays. It goes when one plugin wants it gone.
    inline std::unordered_map<uint64_t, bool> MergeActors(const Leases<ActorList>& lists) {
        std::unordered_map<uint64_t, bool> merged;
        lists.Each([&](const std::string&, const ActorList& list) {
            for (const uint64_t id : list.ids) {
                const auto [entry, added] = merged.try_emplace(id, list.nameTags);
                if (!added)
                    entry->second = entry->second && list.nameTags;
            }
        });
        return merged;
    }
}
