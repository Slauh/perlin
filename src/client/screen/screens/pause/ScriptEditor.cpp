#include "ScriptEditor.hpp"
#include "util/FileIo.hpp"
#include <algorithm>
#include <chrono>

namespace perlin::screen::mod_panel {
    namespace fs = std::filesystem;

    void ScriptEditor::Index() {
        ++revision;
        lines.clear();
        lines.push_back(0);
        for (size_t i = 0; i < text.size(); ++i)
            if (text[i] == '\n')
                lines.push_back(i + 1);
        cursor = std::min(cursor, text.size());
        reveal = true;
    }
    int ScriptEditor::Row() const {
        return int(std::upper_bound(lines.begin(), lines.end(), cursor) - lines.begin()) - 1;
    }
    std::string_view ScriptEditor::Line(int row) const {
        auto start = lines[row];
        auto end = row + 1 < int(lines.size()) ? lines[row + 1] - 1 : text.size();
        if (end > start && text[end - 1] == '\r')
            --end;
        return std::string_view(text).substr(start, end - start);
    }
    void ScriptEditor::Vertical(int delta) {
        int row = Row(), next = std::clamp(row + delta, 0, int(lines.size()) - 1);
        cursor = lines[next] + std::min(cursor - lines[row], Line(next).size());
        while (cursor > lines[next] && cursor < text.size() && (text[cursor] & 0xc0) == 0x80)
            --cursor;
        reveal = true;
    }
    bool ScriptEditor::Open(const std::string& name, const std::string& file) {
        *this = {};
        id = name;
        std::error_code ec;
        if (fs::file_size(file, ec) > limit || ec || fs::is_symlink(file, ec) || !file::Read(file, saved) ||
            saved.size() > limit) {
            message = "Cannot edit this file here. Use an external editor.";
            Index();
            return false;
        }
        path = file;
        text = saved;
        Index();
        return true;
    }
    bool ScriptEditor::Save() {
        std::string disk;
        std::error_code ec;
        if (path.empty() || fs::is_symlink(path, ec) || ec || !file::Read(path, disk) || disk != saved) {
            message = "File changed on disk. Copy your edits before reopening.";
            return false;
        }
        // An editor or the mod scanner must never see a partially written script.
        const fs::path dest(path);
        const auto tmp =
            dest.parent_path() /
            (".perlin-edit-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::ofstream out(tmp, std::ios::binary | std::ios::noreplace);
        if (!out) {
            message = "Cannot create temporary file.";
            return false;
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (out)
            fs::rename(tmp, dest, ec);
        if (!out || ec) {
            fs::remove(tmp, ec);
            message = "Save failed. Original file unchanged.";
            return false;
        }
        ++revision;
        saved = text;
        message = "Saved";
        discard = false;
        return true;
    }
}
