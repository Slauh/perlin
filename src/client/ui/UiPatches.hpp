#pragma once
#include "util/JsonValue.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// JSON UI files and bindings of plugins. They lie over all packs, by the rules of pack files.
namespace perlin::ui::patches {
    using TimePoint = std::chrono::steady_clock::time_point;
    inline constexpr size_t kMaxText = 1 << 20, kMaxPatches = 64, kMaxBindings = 512;

    // The path of a pack UI file below "ui/", or nothing for one that is not allowed.
    std::optional<std::string> FileName(std::string_view file);
    // A binding value from text: true and false, a number, or the text itself.
    json::Value BindingValue(const std::string& text);

    enum class Result { Ok, Bad, Full, Failed };
    // Empty text removes the patch. A patch without an end stays until it is removed.
    Result Set(const std::string& owner, const std::string& id, std::string_view file,
               const std::string& text, std::optional<TimePoint> until);
    Result SetBinding(const std::string& owner, const std::string& name, const std::string& value);
    void Drop(const std::string& owner);
    void Expire(TimePoint now);

    // Puts the patches before the roots of the packs, the newest first. Returns how many came in.
    size_t AddRoots(std::vector<std::string>& roots);
    bool Binding(const std::string& name, json::Value& out);
    // Grows when the files have to be read again.
    uint32_t Revision();
    // Grows when a binding changed.
    uint32_t BindingRevision();
}
