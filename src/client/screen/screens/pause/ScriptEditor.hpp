#pragma once
#include <string>
#include <vector>
#include <string_view>

namespace perlin::screen::mod_panel {
    struct ScriptEditor {
        static constexpr size_t limit = 256 * 1024;
        std::string id, path, text, saved, message;
        size_t cursor = 0, revision = 0;
        int first = 0;
        bool save = false, close = false, discard = false, reveal = true;
        std::vector<size_t> lines;
        bool Open(const std::string& name, const std::string& file);
        bool Save();
        void Index();
        int Row() const;
        std::string_view Line(int row) const;
        void Vertical(int delta);
    };
}
