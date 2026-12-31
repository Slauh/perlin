#include "client/systems/config/Profiles.hpp"
#include "util/FileIo.hpp"
#include "util/PackPath.hpp"
#include "util/Paths.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <string_view>

#include <glaze/glaze.hpp>

namespace perlin::profiles {
    namespace {
        namespace fs = std::filesystem;
        using Fields = std::map<std::string, glz::raw_json>;

        constexpr const char* kKnownMods = "profileMods";
        constexpr const char* kDisabledMods = "disabledMods";
        // Never written to a profile, and ignored in one.
        constexpr auto kOwn = std::to_array<std::string_view>({
            "eulaAccepted",
            "server",
            "playerName",
            "resourcePackDir",
            "bedrockSamplesDir",
            "skin",
            "cape",
            "slimArms",
            "skinSlim",
            "onlineLogin",
            "wardrobe",
            "wardrobeFavorites",
            "wardrobeAuto",
            "language",
            "forceUnicode",
            "approvedMods",
            "favoriteMods",
            "renderer",
            "developer",
            "webTuned",
            "mobileTune",
            "autoUpdate",
            "versionMismatchNoAsk",
            "sendCrashReports",
            "reportSharing",
            "discordPresence",
            "discordShowServer",
            "discordJoin",
            "joinOlderServers",
            "useBetaVisuals",
            "emoteSlots",
            "inactiveShaderSettings",
        });

        bool Portable(const std::string& key) {
            return key != kDisabledMods && key != kKnownMods && !std::ranges::contains(kOwn, key);
        }

        std::vector<std::string> Names(const Fields& fields, const char* key) {
            std::vector<std::string> names;
            if (const auto it = fields.find(key); it != fields.end())
                if (glz::read_json(names, it->second.str))
                    names.clear();
            return names;
        }

        std::string Text(const Fields& fields) {
            std::string out;
            return glz::write<glz::opts{.prettify = true}>(fields, out) ? std::string() : out;
        }

        fs::path Folder() {
            return fs::path(paths::DataDir()) / "profiles";
        }
        fs::path PathOf(const std::string& name) {
            return Folder() / paths::PackPath(name + ".json");
        }
    }

    std::string Pack(const Options& options, const std::vector<std::string>& installedMods) {
        Fields all, kept;
        if (glz::read_json(all, options.ToJson()))
            return {};
        for (auto& [key, value] : all)
            if (Portable(key))
                kept.emplace(key, std::move(value));
        std::vector<std::string> disabled;
        for (const auto& mod : installedMods)
            if (std::ranges::contains(options.disabledMods, mod))
                disabled.push_back(mod);
        std::string known, off;
        if (glz::write_json(installedMods, known) || glz::write_json(disabled, off))
            return {};
        kept[kKnownMods] = known;
        kept[kDisabledMods] = off;
        return Text(kept);
    }

    std::optional<Options> Unpack(const std::string& text, const Options& current,
                                  const std::vector<std::string>& installedMods) {
        Fields all, profile;
        if (glz::read_json(all, current.ToJson()) || glz::read_json(profile, text))
            return std::nullopt;
        for (auto& [key, value] : profile)
            if (Portable(key) && all.contains(key))
                all[key] = std::move(value);
        auto loaded = Options::FromJson(Text(all));
        if (!loaded)
            return std::nullopt;
        loaded->showHud = current.showHud;

        const auto known = Names(profile, kKnownMods), off = Names(profile, kDisabledMods);
        loaded->disabledMods = current.disabledMods;
        for (const auto& mod : installedMods) {
            if (!std::ranges::contains(known, mod))
                continue;
            std::erase(loaded->disabledMods, mod);
            if (std::ranges::contains(off, mod))
                loaded->disabledMods.push_back(mod);
        }

        // The settings of a shader pack belong to the pack that is chosen now, until the other one is.
        if (loaded->shaderPack != current.shaderPack) {
            loaded->inactiveShaderSettings[loaded->shaderPack] = std::move(loaded->shaderSettings);
            loaded->shaderSettings = current.shaderSettings;
        }
        return loaded;
    }

    std::vector<std::string> List() {
        std::vector<std::string> names;
        std::error_code ec;
        for (fs::directory_iterator it(Folder(), ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".json")
                names.push_back(paths::PackName(it->path().stem()));
        std::ranges::sort(names);
        return names;
    }

    bool Save(const std::string& name, const Options& options,
              const std::vector<std::string>& installedMods) {
        const std::string text = Pack(options, installedMods);
        return !name.empty() && !text.empty() && file::Write(PathOf(name), text);
    }

    std::optional<Options> Load(const std::string& name, const Options& current,
                                const std::vector<std::string>& installedMods) {
        std::string text;
        if (!file::Read(PathOf(name), text))
            return std::nullopt;
        return Unpack(text, current, installedMods);
    }

    bool Rename(const std::string& from, const std::string& to) {
        std::error_code ec;
        const auto source = PathOf(from), target = PathOf(to);
        // Only the case can differ, on systems where both are the same file.
        if (to.empty() || (fs::exists(target, ec) && !fs::equivalent(source, target, ec)))
            return false;
        fs::rename(source, target, ec);
        return !ec;
    }

    bool Remove(const std::string& name) {
        std::error_code ec;
        return fs::remove(PathOf(name), ec);
    }
}
