#include "client/systems/resources/SkinImport.hpp"

#include "client/systems/resources/SkinLoader.hpp"
#include "util/FileIo.hpp"
#include "util/JsonValue.hpp"
#include "util/Strings.hpp"
#include "util/ZipFile.hpp"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

namespace perlin {
    namespace fs = std::filesystem;

    namespace {
        constexpr std::string_view kSkinList = "skins.json";
        constexpr std::string_view kClassic = "geometry.humanoid.custom";
        constexpr std::string_view kSlim = "geometry.humanoid.customSlim";
        constexpr const char* kPictureSize = "Skins are PNG files of 64x32, 64x64 or 128x128";
        constexpr const char* kNotSaved = "Could not save the skin";
        constexpr size_t kMaxPicture = 4u << 20;
        constexpr size_t kMaxText = 8u << 20;
        constexpr size_t kMaxSkins = 500;

        class PackFiles {
        public:
            explicit PackFiles(const fs::path& path) : open(OpenZipReader(zip, path, file)) {
                if (open)
                    FindRoot();
            }
            PackFiles(const PackFiles&) = delete;
            PackFiles& operator=(const PackFiles&) = delete;
            ~PackFiles() {
                if (open)
                    mz_zip_reader_end(&zip);
                if (file)
                    std::fclose(file);
            }

            bool HasSkins() const {
                return root.has_value();
            }
            // A path from the folder of the list of skins.
            std::optional<std::string> Read(std::string_view name, size_t limit) {
                const std::string path = root.value_or("") + std::string(name);
                const int index = mz_zip_reader_locate_file(&zip, path.c_str(), nullptr, 0);
                mz_zip_archive_file_stat stat;
                if (index < 0 || !mz_zip_reader_file_stat(&zip, static_cast<mz_uint>(index), &stat) ||
                    stat.m_uncomp_size > limit)
                    return std::nullopt;
                std::string data(static_cast<size_t>(stat.m_uncomp_size), '\0');
                if (!mz_zip_reader_extract_to_mem(&zip, static_cast<mz_uint>(index), data.data(), data.size(),
                                                  0))
                    return std::nullopt;
                return data;
            }

        private:
            void FindRoot() {
                const auto depth = [](const std::string& path) {
                    return std::ranges::count(path, '/');
                };
                for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
                    std::string name;
                    if (!ZipFileName(zip, i, name) || !str::Lower(name).ends_with(kSkinList))
                        continue;
                    name.resize(name.size() - kSkinList.size());
                    if ((name.empty() || name.back() == '/') && (!root || depth(name) < depth(*root)))
                        root = std::move(name);
                }
            }

            mz_zip_archive zip{};
            FILE* file = nullptr;
            bool open = false;
            std::optional<std::string> root;
        };

        std::string TextOf(const json::Value& object, std::string_view key) {
            const json::Value* value = object.Find(key);
            return value ? value->StringOr("") : std::string();
        }

        std::string Translation(std::string_view lang, const std::string& key) {
            std::string found;
            str::ForEachSplit(lang, '\n', [&](std::string_view line) {
                if (found.empty() && line.starts_with(key) && line.substr(key.size()).starts_with('='))
                    found = str::Trim(line.substr(key.size() + 1, line.find('\t') - key.size() - 1));
            });
            return str::StripFormatting(found);
        }

        std::string FileStem(std::string_view name) {
            constexpr std::string_view reserved = "<>:\"/\\|?*.";
            std::string stem;
            for (const char c : name)
                if (c >= ' ' && c <= '~' && !reserved.contains(c))
                    stem += c;
            stem = str::Trim(stem.substr(0, 48));
            return stem.empty() ? "skin" : stem;
        }

        fs::path FreePath(const fs::path& folder, const fs::path& stem) {
            std::error_code ec;
            for (int i = 1;; ++i) {
                fs::path path = folder / stem;
                if (i > 1)
                    path += "_" + std::to_string(i);
                path += ".png";
                if (!fs::exists(path, ec) && !fs::exists(SkinModelPath(path), ec))
                    return path;
            }
        }

        void Discard(const fs::path& skin) {
            std::error_code ec;
            fs::remove(skin, ec);
            fs::remove(SkinModelPath(skin), ec);
        }

        std::expected<LoadedSkin, std::string> SaveSkin(const fs::path& path, std::string_view png,
                                                        std::string_view model) {
            if (!file::Write(path, png) || (!model.empty() && !file::Write(SkinModelPath(path), model))) {
                Discard(path);
                return std::unexpected(kNotSaved);
            }
            SkinConfig config;
            config.skinPath = path.string();
            config.autoSlim = true;
            LoadedSkin loaded;
            std::string error;
            if (!LoadSkinConfig(config, loaded, error)) {
                Discard(path);
                return std::unexpected(kPictureSize);
            }
            return loaded;
        }

        bool SaveCape(const fs::path& path, std::string_view png) {
            SkinConfig config;
            config.capePath = path.string();
            LoadedSkin loaded;
            std::string error;
            if (file::Write(path, png) && LoadSkinConfig(config, loaded, error))
                return true;
            std::error_code ec;
            fs::remove(path, ec);
            return false;
        }

        // Empty for a skin on the usual player.
        std::expected<std::string, std::string> ModelBeside(const fs::path& png) {
            std::error_code ec;
            for (const char* suffix : {".geo.json", ".geometry.json", ".json"}) {
                fs::path path = png.parent_path() / png.stem();
                path += suffix;
                if (!fs::is_regular_file(path, ec))
                    continue;
                const std::string text = file::Read(path);
                if (!text.contains("geometry"))
                    continue;
                auto model = ReadSkinModel(text);
                if (!model)
                    return std::unexpected(model.error());
                return std::move(model->json);
            }
            const fs::path shared = png.parent_path() / "geometry.json";
            if (fs::is_regular_file(shared, ec))
                if (auto model = ReadSkinModel(file::Read(shared)))
                    return std::move(model->json);
            return std::string();
        }
    }

    bool IsSkinPack(const fs::path& file) {
        return PackFiles(file).HasSkins();
    }

    std::expected<AddedPack, std::string> AddSkinPack(const fs::path& file, const fs::path& skins,
                                                      const fs::path& capes) {
        PackFiles pack(file);
        json::Value list;
        std::string error;
        const auto text = pack.HasSkins() ? pack.Read(kSkinList, kMaxText) : std::nullopt;
        if (!text)
            return std::unexpected("There are no skins in this pack");
        const std::string_view body = str::StripPrefix(*text, "\xEF\xBB\xBF");
        // The packs of the store are encrypted.
        if (!json::Value::Parse(body, list, error) || !list.Find("skins"))
            return std::unexpected("This skin pack is protected or damaged");

        const std::string geometry = pack.Read("geometry.json", kMaxText).value_or("");
        const std::string lang = pack.Read("texts/en_US.lang", kMaxText).value_or("");
        const std::string series = TextOf(list, "serialize_name");
        AddedPack added;
        std::set<std::string> triedCapes;
        const auto refuse = [&added](const std::string& reason) {
            ++added.refused;
            added.refusal = reason;
        };
        for (const json::Value& entry : list.Find("skins")->ArrayOrEmpty()) {
            if (added.skins.size() == kMaxSkins)
                break;
            const auto png = pack.Read(TextOf(entry, "texture"), kMaxPicture);
            if (!png) {
                refuse("The picture of a skin is missing");
                continue;
            }
            const std::string shape = TextOf(entry, "geometry");
            const bool usual =
                shape.empty() || shape == "geometry.humanoid" || shape == kClassic || shape == kSlim;
            std::string model;
            if (!usual) {
                auto read = ReadSkinModel(geometry.empty() ? "{}" : geometry, shape);
                if (!read) {
                    refuse(read.error());
                    continue;
                }
                model = std::move(read->json);
            }
            const std::string id = TextOf(entry, "localization_name");
            std::string name = Translation(lang, "skin." + series + "." + id);
            if (name.empty())
                name = id;
            const fs::path path = FreePath(skins, FileStem(name));
            const auto loaded = SaveSkin(path, *png, model);
            if (!loaded) {
                refuse(loaded.error());
                continue;
            }
            AddedSkin& skin = added.skins.emplace_back(AddedSkin{path, name, std::nullopt});
            if (usual && loaded->slimArms != (shape == kSlim))
                skin.slim = shape == kSlim;

            const std::string cape = TextOf(entry, "cape");
            if (cape.empty() || !triedCapes.insert(cape).second)
                continue;
            const auto picture = pack.Read(cape, kMaxPicture);
            if (picture && SaveCape(FreePath(capes, FileStem(name)), *picture))
                ++added.capes;
        }
        if (added.skins.empty())
            return std::unexpected(added.refused ? added.refusal : "There are no skins in this pack");
        return added;
    }

    std::expected<fs::path, std::string> AddSkin(const fs::path& png, const fs::path& skins) {
        const auto model = ModelBeside(png);
        if (!model)
            return std::unexpected(model.error());
        std::error_code ec;
        fs::path path = skins / png.stem();
        path += ".png";
        // Picked from the folder of the skins itself.
        if (fs::equivalent(png, path, ec)) {
            if (!model->empty() && !file::Write(SkinModelPath(path), *model))
                return std::unexpected(kNotSaved);
            SkinConfig config;
            config.skinPath = path.string();
            LoadedSkin loaded;
            std::string error;
            if (!LoadSkinConfig(config, loaded, error))
                return std::unexpected(kPictureSize);
            return path;
        }
        path = FreePath(skins, png.stem());
        const auto saved = SaveSkin(path, file::Read(png), *model);
        if (!saved)
            return std::unexpected(saved.error());
        return path;
    }

    std::expected<void, std::string> GiveSkinModel(const fs::path& skin, const fs::path& model) {
        const auto read = ReadSkinModel(file::Read(model));
        if (!read)
            return std::unexpected(read.error());
        if (!file::Write(SkinModelPath(skin), read->json))
            return std::unexpected("Could not save the model");
        return {};
    }
}
