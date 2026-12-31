#pragma once
#include <filesystem>
#include <string>

namespace perlin::util {
    // For paths that come from mods and archives: true when the path stays inside the folder it is
    // appended to, on every system. On Windows "/x" and "C:x" are not absolute and still leave it.
    inline bool SafeRelative(const std::string& text, std::filesystem::path& out) {
        if (text.empty() || text.size() > 240 || text.contains('\\') || text.contains(':') ||
            text.contains('\0'))
            return false;
        const std::filesystem::path path = std::filesystem::path(text).lexically_normal();
        if (path.has_root_path())
            return false;
        for (const auto& part : path)
            if (part == "..")
                return false;
        out = path;
        return true;
    }
}
