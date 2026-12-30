#include "client/ui/UiPatches.hpp"

#include "util/FileIo.hpp"
#include "util/Log.hpp"
#include "util/Paths.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>

namespace perlin::ui::patches {
    namespace {
        namespace fs = std::filesystem;

        struct Patch {
            std::string owner, id, root;
            std::optional<TimePoint> until;
        };
        struct Value {
            std::string owner, text;
            json::Value value;
        };
        struct {
            std::mutex mutex;
            std::vector<Patch> patches; // the newest last
            std::map<std::string, Value, std::less<>> bindings;
            bool cleaned = false;
        } state;
        std::atomic<uint32_t> revision{0}, bindingRevision{0};

        // A loaded library may still read its files, so a folder is never written twice.
        std::optional<std::string> Store(const std::string& file, const std::string& text) {
            const fs::path base = fs::path(paths::DataDir()) / "cache" / "plugin_ui";
            std::error_code ec;
            if (!std::exchange(state.cleaned, true))
                fs::remove_all(base, ec);
            static uint32_t next = 0;
            const fs::path root = base / std::to_string(next++);
            const fs::path target = root / file;
            fs::create_directories(target.parent_path(), ec);
            if (ec || !file::Write(target.string(), text))
                return std::nullopt;
            return root.string();
        }

        template <class Match> void Remove(Match&& match) {
            if (std::erase_if(state.patches, match))
                ++revision;
        }
    }

    std::optional<std::string> FileName(std::string_view file) {
        if (file.starts_with("ui/"))
            file.remove_prefix(3);
        const bool plain = std::ranges::all_of(file, [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '/' ||
                   c == '.';
        });
        // The list of files belongs to the packs. Every patch is read without it.
        if (!plain || file.size() > 128 || !file.ends_with(".json") || file.size() == 5 ||
            file.starts_with('/') || file.contains("//") || file.contains("..") || file.contains("/.") ||
            file.starts_with('.') || file == "_ui_defs.json")
            return std::nullopt;
        return std::string(file);
    }

    json::Value BindingValue(const std::string& text) {
        if (text == "true" || text == "false")
            return json::Value(text == "true");
        double number = 0;
        const auto end = text.data() + text.size();
        if (const auto read = std::from_chars(text.data(), end, number);
            !text.empty() && read.ec == std::errc{} && read.ptr == end && std::isfinite(number))
            return json::Value(number);
        return json::Value(text);
    }

    Result Set(const std::string& owner, const std::string& id, std::string_view file,
               const std::string& text, std::optional<TimePoint> until) {
        const auto mine = [&](const Patch& patch) {
            return patch.owner == owner && patch.id == id;
        };
        std::lock_guard lock(state.mutex);
        if (text.empty()) {
            Remove(mine);
            return Result::Ok;
        }
        const auto name = FileName(file);
        json::Value parsed;
        std::string error;
        if (!name || text.size() > kMaxText || !json::Value::Parse(text, parsed, error) || !parsed.IsObject())
            return Result::Bad;
        const auto known = std::ranges::find_if(state.patches, mine);
        if (known == state.patches.end() && state.patches.size() >= kMaxPatches)
            return Result::Full;
        const auto root = Store(*name, text);
        if (!root) {
            Log("ui", "plugin UI file {} could not be written", *name);
            return Result::Failed;
        }
        if (known != state.patches.end())
            *known = {owner, id, *root, until};
        else
            state.patches.push_back({owner, id, *root, until});
        ++revision;
        return Result::Ok;
    }

    Result SetBinding(const std::string& owner, const std::string& name, const std::string& value) {
        if (name.size() < 2 || name.size() > 128 || !name.starts_with('#') || value.size() > 4096)
            return Result::Bad;
        std::lock_guard lock(state.mutex);
        const auto known = state.bindings.find(name);
        if (known == state.bindings.end() && state.bindings.size() >= kMaxBindings)
            return Result::Full;
        if (known != state.bindings.end() && known->second.text == value) {
            known->second.owner = owner;
            return Result::Ok;
        }
        state.bindings.insert_or_assign(name, Value{owner, value, BindingValue(value)});
        ++bindingRevision;
        return Result::Ok;
    }

    void Drop(const std::string& owner) {
        std::lock_guard lock(state.mutex);
        Remove([&](const Patch& patch) {
            return patch.owner == owner;
        });
        if (std::erase_if(state.bindings, [&](const auto& entry) {
                return entry.second.owner == owner;
            }))
            ++bindingRevision;
    }

    void Expire(TimePoint now) {
        std::lock_guard lock(state.mutex);
        Remove([&](const Patch& patch) {
            return patch.until && *patch.until <= now;
        });
    }

    size_t AddRoots(std::vector<std::string>& roots) {
        std::lock_guard lock(state.mutex);
        std::vector<std::string> own;
        for (auto it = state.patches.rbegin(); it != state.patches.rend(); ++it)
            own.push_back(it->root);
        roots.insert(roots.begin(), own.begin(), own.end());
        return own.size();
    }

    bool Binding(const std::string& name, json::Value& out) {
        if (bindingRevision == 0)
            return false;
        std::lock_guard lock(state.mutex);
        const auto found = state.bindings.find(name);
        if (found == state.bindings.end())
            return false;
        out = found->second.value;
        return true;
    }

    uint32_t Revision() {
        return revision;
    }
    uint32_t BindingRevision() {
        return bindingRevision;
    }
}
