#include "client/features/mods/PackCatalog.hpp"
#include "client/systems/mods/ModSupport.hpp"
#include "client/systems/resources/ServerPacks.hpp"
#include "client/systems/resources/TexturePack.hpp"
#include "util/PackPath.hpp"
#include "util/Paths.hpp"
#include "util/Strings.hpp"

#include <algorithm>
#include <fstream>

namespace perlin::mods {
    namespace {
        namespace fs = std::filesystem;
        constexpr size_t kMaxFile = 8u << 20;
        constexpr size_t kMaxCounted = 50000; // files of one folder
        constexpr auto kMeasurePause = std::chrono::seconds(30);

        fs::path LocalPath(const std::string& name) {
            fs::path out;
            std::string error;
            paths::TryPack(paths::DataDir() + "/texturepacks", name, error, [&](const fs::path& path) {
                out = path;
                return true;
            });
            return out;
        }

        std::vector<std::string> ServerFolders() {
            const auto& packs = ServerPacks::Instance();
            auto folders = packs.Directories();
            std::erase_if(folders, [&](const std::string& folder) {
                return !packs.Extracted(folder);
            });
            std::ranges::reverse(folders);
            return folders;
        }

        std::string ServerId(const std::string& folder) {
            return "server/" + paths::PackName(paths::PackPath(folder).filename());
        }

        bool ReadFile(const fs::path& root, const fs::path& relative, std::vector<uint8_t>& out) {
            std::error_code ec;
            const fs::path file = root / relative;
            // No link may lead out of the pack.
            const fs::path real = fs::weakly_canonical(file, ec);
            const fs::path base = ec ? fs::path() : fs::weakly_canonical(root, ec);
            if (ec || std::ranges::mismatch(base, real).in1 != base.end())
                return false;
            if (!fs::is_regular_file(real, ec) || fs::file_size(real, ec) > kMaxFile || ec)
                return false;
            std::ifstream in(real, std::ios::binary);
            out.assign(std::istreambuf_iterator<char>(in), {});
            return in.good() || in.eof();
        }

        std::string Stamp(const fs::path& path) {
            std::error_code ec;
            const fs::path file = fs::is_directory(path, ec) ? path / "manifest.json" : path;
            const auto size = fs::file_size(file, ec);
            const auto time = fs::last_write_time(file, ec);
            return std::to_string(size) + ":" +
                   std::to_string(static_cast<long long>(time.time_since_epoch().count()));
        }
    }

    std::vector<PackCatalog::Pack> PackCatalog::List(const std::vector<std::string>& active, bool installed) {
        std::vector<Pack> out;
        for (const std::string& folder : ServerFolders())
            out.push_back({ServerId(folder), paths::PackPath(folder), true, true});
        for (const std::string& name : active)
            out.push_back({name, LocalPath(name), true, false});
        if (!installed)
            return out;
        std::vector<std::string> rest;
        std::error_code ec;
        fs::directory_iterator it(paths::PackPath(paths::DataDir() + "/texturepacks"), ec), end;
        for (; !ec && it != end; it.increment(ec))
            try {
                std::string name = paths::PackName(it->path().filename());
                const std::string kind = str::Lower(paths::PackName(it->path().extension()));
                std::error_code fileEc;
                if ((it->is_directory(fileEc) || kind == ".zip" || kind == ".mcpack") &&
                    !std::ranges::contains(active, name))
                    rest.push_back(std::move(name));
            } catch (const std::system_error&) {
                continue;
            }
        std::ranges::sort(rest);
        for (std::string& name : rest) {
            auto path = LocalPath(name);
            out.push_back({std::move(name), std::move(path), false, false});
        }
        return out;
    }

    PackMeta PackCatalog::Meta(const Pack& pack, const std::string& language) {
        std::lock_guard lock(mutex);
        Known& entry = known[pack.path];
        std::string stamp = Stamp(pack.path) + language;
        if (entry.stamp != stamp) {
            entry.meta = ReadPackMeta(pack.path, language);
            entry.stamp = std::move(stamp);
        }
        return entry.meta;
    }

    uint64_t PackCatalog::Bytes(const Pack& pack) {
        std::error_code ec;
        if (!fs::is_directory(pack.path, ec)) {
            const auto size = fs::file_size(pack.path, ec);
            return ec ? 0 : size;
        }
        std::lock_guard lock(mutex);
        Known& entry = known[pack.path];
        const auto now = std::chrono::steady_clock::now();
        if (entry.measured != decltype(now){} && now - entry.measured < kMeasurePause)
            return entry.bytes;
        entry.measured = now;
        entry.bytes = 0;
        size_t count = 0;
        fs::recursive_directory_iterator it(pack.path, ec), end;
        for (; !ec && it != end && count < kMaxCounted; it.increment(ec), ++count) {
            std::error_code fileEc;
            if (it->is_regular_file(fileEc))
                if (const auto size = it->file_size(fileEc); !fileEc)
                    entry.bytes += size;
        }
        return entry.bytes;
    }

    std::optional<PackCatalog::File> PackCatalog::Read(const TexturePack& stack, const std::string& path,
                                                       const std::string& base) {
        fs::path relative;
        if (!support::SafeRelative(path, relative))
            return std::nullopt;
        File out;
        for (const std::string& folder : ServerFolders())
            if (ReadFile(paths::PackPath(folder), relative, out.data)) {
                out.pack = ServerId(folder);
                return out;
            }
        const auto [version, layers] = stack.AssetLayers();
        for (uint32_t i = 0; i < layers.size(); ++i)
            if (stack.AssetRead(version, i, path, out.data, kMaxFile)) {
                out.pack = layers[i].name;
                return out;
            }
        if (!base.empty() && ReadFile(paths::PackPath(base), relative, out.data))
            return out;
        return std::nullopt;
    }
}
