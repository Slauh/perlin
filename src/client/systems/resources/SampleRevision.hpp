#pragma once
#include "client/systems/resources/AssetJobs.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace perlin::samples {
    inline bool ValidRevision(std::string_view value) {
        return value.size() == 40 && std::ranges::all_of(value, [](char c) {
                   return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
               });
    }

    inline std::string ReadRevision(const std::filesystem::path& repo) {
        std::string revision;
        std::ifstream in(repo / ".upstream-revision");
        in >> revision;
        return ValidRevision(revision) ? revision : std::string{};
    }

    inline bool WriteRevision(const std::filesystem::path& repo, std::string_view revision) {
        if (!ValidRevision(revision))
            return false;
        std::ofstream out(repo / ".upstream-revision", std::ios::trunc);
        out << revision << '\n';
        out.close();
        return static_cast<bool>(out);
    }

    // What keeps this device from storing the files, if anything.
    inline assets::Problem StorageProblem(const std::filesystem::path& dir, std::string* reason = nullptr) {
        namespace fs = std::filesystem;
        constexpr std::uintmax_t needed = std::uintmax_t{600} << 20; // the archive and its files
        std::error_code ec;
        fs::create_directories(dir, ec);
        const auto space = fs::space(dir, ec);
        if (!ec && space.available < needed)
            return assets::Problem::DiskFull;
        const auto probe = dir / ".write-test";
        errno = 0;
        std::ofstream out(probe, std::ios::binary | std::ios::trunc);
        out << std::string(4096, 'x');
        out.close();
        const bool written = static_cast<bool>(out);
        if (!written && reason)
            *reason = std::generic_category().message(errno);
        fs::remove(probe, ec);
        return written ? assets::Problem::None : assets::Problem::NotWritable;
    }

    inline bool NeedsRefresh(bool complete, std::string_view cached, std::string_view upstream) {
        return !complete || (ValidRevision(upstream) && cached != upstream);
    }

    // A startup interrupted between the two directory renames can recover its old cache.
    inline bool Recover(const std::filesystem::path& root) {
        namespace fs = std::filesystem;
        std::error_code ec;
        const bool repoExists = fs::exists(root / "repo", ec);
        if (ec)
            return false;
        if (repoExists)
            return true;
        const bool previousExists = fs::exists(root / ".previous-repo", ec);
        if (ec)
            return false;
        if (previousExists)
            fs::rename(root / ".previous-repo", root / "repo", ec);
        return !ec;
    }

    // The caller validates and stamps the staging tree before publishing it.
    inline bool Publish(const std::filesystem::path& root, const std::filesystem::path& staged) {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!Recover(root) || !fs::is_directory(staged, ec) || ec)
            return false;
        const auto repo = root / "repo";
        const auto backup = root / ".previous-repo";
        const bool hadRepo = fs::exists(repo, ec);
        if (ec)
            return false;
        if (hadRepo) {
            // Never recursively delete a large tree on the startup thread.
            if (fs::exists(backup, ec) || ec)
                return false;
            fs::rename(repo, backup, ec);
            if (ec)
                return false;
        }
        fs::rename(staged, repo, ec);
        if (ec) {
            if (hadRepo) {
                std::error_code rollback;
                fs::rename(backup, repo, rollback);
            }
            return false;
        }
        // Leave the old tree for a background menu-only cleanup.
        return true;
    }
}
