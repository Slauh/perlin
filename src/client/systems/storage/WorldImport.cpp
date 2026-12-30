#include "client/systems/storage/WorldImport.hpp"

#include "util/LevelDat.hpp"
#include "util/ZipFile.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace perlin::storage {
    namespace fs = std::filesystem;

    namespace {
        constexpr std::string_view kLevelFile = "level.dat";
        constexpr const char* kDamaged = "The world file is damaged";
        constexpr uint64_t kMaxSmallFile = 16u << 20; // of the files that are read into memory here
        constexpr size_t kMaxName = 64;

        class Archive {
        public:
            explicit Archive(const fs::path& path) : open(OpenZipReader(zip, path, file)) {}
            Archive(const Archive&) = delete;
            Archive& operator=(const Archive&) = delete;
            ~Archive() {
                if (open)
                    mz_zip_reader_end(&zip);
                if (file)
                    std::fclose(file);
            }

            bool Open() const {
                return open;
            }
            mz_uint Count() {
                return mz_zip_reader_get_num_files(&zip);
            }
            // Empty for a name that cannot be read whole.
            std::string Name(mz_uint index) {
                std::string name;
                if (!ZipFileName(zip, index, name) || name.size() + 1 >= MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE)
                    return {};
                std::ranges::replace(name, '\\', '/');
                return name;
            }
            mz_zip_archive& Zip() {
                return zip;
            }

        private:
            mz_zip_archive zip{};
            FILE* file = nullptr;
            bool open = false;
        };

        // The folder of the level.dat nearest to the top, with its slash.
        std::optional<std::string> WorldRoot(Archive& archive) {
            std::optional<std::string> root;
            const auto depth = [](const std::string& path) {
                return std::ranges::count(path, '/');
            };
            for (mz_uint i = 0; i < archive.Count(); ++i) {
                std::string name = archive.Name(i);
                if (!name.ends_with(kLevelFile))
                    continue;
                name.resize(name.size() - kLevelFile.size());
                if ((name.empty() || name.back() == '/') && (!root || depth(name) < depth(*root)))
                    root = std::move(name);
            }
            return root;
        }

        bool SafeEntry(std::string_view path) {
            if (std::ranges::any_of(path, [](unsigned char c) {
                    return c < 0x20 || c == 0x7f || c == ':';
                }))
                return false;
            while (true) {
                const size_t slash = path.find('/');
                const std::string_view part = path.substr(0, slash);
                if (part.empty() || part == "." || part == "..")
                    return false;
                if (slash == std::string_view::npos)
                    return true;
                path.remove_prefix(slash + 1);
            }
        }

        struct Output {
            std::ofstream file;
            const std::function<bool()>& stopped;
        };

        size_t WriteOutput(void* opaque, mz_uint64, const void* data, size_t size) {
            auto& out = *static_cast<Output*>(opaque);
            if (out.stopped())
                return 0;
            out.file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
            return out.file ? size : 0;
        }

        bool Extract(Archive& archive, mz_uint index, const fs::path& target,
                     const std::function<bool()>& stopped) {
            std::error_code ec;
            fs::create_directories(target.parent_path(), ec);
            if (ec)
                return false;
            Output out{std::ofstream(target, std::ios::binary | std::ios::trunc), stopped};
            // Checks the size and the checksum of the entry too.
            if (!out.file || !mz_zip_reader_extract_to_callback(&archive.Zip(), index, WriteOutput, &out, 0))
                return false;
            out.file.close();
            return !out.file.fail();
        }

        // Worlds of the marketplace are encrypted, and a cut file has lost its list of tables.
        bool ReadableDatabase(const fs::path& db) {
            std::ifstream in(db / "CURRENT", std::ios::binary);
            std::string manifest;
            std::error_code ec;
            return std::getline(in, manifest) && manifest.starts_with("MANIFEST-") && SafeEntry(manifest) &&
                   fs::is_regular_file(db / manifest, ec);
        }

        // The first version with the biomes and the height that the local server reads.
        bool CurrentFormat(const nbt::Value& level) {
            constexpr std::pair<int64_t, int64_t> oldest{1, 18};
            const nbt::Value* version = level.Find("lastOpenedWithVersion");
            return version && version->type == nbt::List && version->list.size() >= 2 &&
                   std::pair(version->list[0].integer, version->list[1].integer) >= oldest;
        }

        struct Entry {
            mz_uint index = 0;
            std::string path;
        };

        std::expected<std::vector<Entry>, std::string> Plan(Archive& archive, const fs::path& folder,
                                                            const WorldImportLimits& limits) {
            const auto root = WorldRoot(archive);
            if (!root)
                return std::unexpected("There is no world in this file");
            std::vector<Entry> entries;
            uint64_t bytes = 0;
            bool database = false, regions = false;
            for (mz_uint i = 0; i < archive.Count(); ++i) {
                const std::string name = archive.Name(i);
                if (name.empty())
                    return std::unexpected(kDamaged);
                if (!name.starts_with(*root) || name.ends_with('/'))
                    continue;
                std::string path = name.substr(root->size());
                mz_zip_archive_file_stat stat;
                if (!mz_zip_reader_file_stat(&archive.Zip(), i, &stat))
                    return std::unexpected(kDamaged);
                if (!SafeEntry(path))
                    return std::unexpected("The world file has unsafe paths");
                if (entries.size() >= limits.files || stat.m_uncomp_size > limits.bytes - bytes)
                    return std::unexpected("The world is too large to import");
                if (stat.m_uncomp_size > kMaxSmallFile &&
                    (path == kLevelFile || path == "levelname.txt" || path == "db/CURRENT"))
                    return std::unexpected(kDamaged);
                bytes += stat.m_uncomp_size;
                database |= path == "db/CURRENT";
                regions |= path.ends_with(".mca") || path.ends_with(".mcr");
                entries.push_back({i, std::move(path)});
            }
            if (!database)
                return std::unexpected(regions ? "Only Bedrock worlds can be imported, not Java ones"
                                               : kDamaged);
            std::error_code ec;
            const fs::space_info disk = fs::space(folder.parent_path(), ec);
            if (!ec && disk.available < bytes)
                return std::unexpected("There is not enough free disk space");
            return entries;
        }

        std::expected<std::string, std::string> Unpack(const fs::path& source, const fs::path& folder,
                                                       const std::function<bool()>& stopped,
                                                       const WorldImportLimits& limits) {
            Archive archive(source);
            if (!archive.Open())
                return std::unexpected(kDamaged);
            const auto entries = Plan(archive, folder, limits);
            if (!entries)
                return std::unexpected(entries.error());
            for (const Entry& entry : *entries)
                if (!Extract(archive, entry.index, folder / fs::path(entry.path), stopped))
                    return std::unexpected(kDamaged);

            nbt::Value level;
            uint32_t storageVersion = 0;
            if (!ReadLevelDat(folder / kLevelFile, level, storageVersion) || !ReadableDatabase(folder / "db"))
                return std::unexpected(kDamaged);
            if (!CurrentFormat(level))
                return std::unexpected("This world is older than Minecraft 1.18 and cannot be imported");
            std::string name = level.String("LevelName");
            if (name.empty()) {
                std::ifstream in(folder / "levelname.txt");
                std::getline(in, name);
            }
            if (name.empty())
                name = source.stem().string();
            if (name.size() > kMaxName) {
                size_t end = kMaxName;
                while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80)
                    --end;
                name.resize(end);
            }
            return name;
        }
    }

    bool IsWorldArchive(const fs::path& path) {
        Archive archive(path);
        return archive.Open() && WorldRoot(archive);
    }

    std::expected<std::string, std::string> UnpackWorld(const fs::path& archive, const fs::path& folder,
                                                        const std::function<bool()>& stopped,
                                                        const WorldImportLimits& limits) {
        std::error_code ec;
        fs::remove_all(folder, ec);
        fs::create_directories(folder, ec);
        if (ec)
            return std::unexpected("The world folder cannot be written");
        std::expected<std::string, std::string> result = std::unexpected(kDamaged);
        try {
            result = Unpack(archive, folder, stopped, limits);
        } catch (const std::system_error&) {
            // A name in the archive is no path of this system.
        }
        if (!result)
            fs::remove_all(folder, ec);
        return result;
    }
}
