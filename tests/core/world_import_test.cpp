#include "client/screen/screens/title/WorldLibrary.hpp"
#include "client/systems/storage/WorldImport.hpp"
#include "util/LevelDat.hpp"

#include "../support/TempDirectory.hpp"

#include <gtest/gtest.h>
#include <miniz.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace perlin;

namespace {
    using Files = std::vector<std::pair<std::string, std::string>>;

    class WorldImport : public testing::Test {
    protected:
        std::string levelDat(int minor) const {
            nbt::Value level = nbt::Value::Make(nbt::Compound);
            level.SetString("LevelName", "Castle: One");
            nbt::Value version = nbt::Value::Make(nbt::List);
            version.listType = nbt::Int;
            for (const int part : {1, minor, 0, 0, 0}) {
                nbt::Value number = nbt::Value::Make(nbt::Int);
                number.integer = part;
                version.list.push_back(number);
            }
            level.Set("lastOpenedWithVersion", std::move(version));
            const fs::path path = temp.Path() / "level.dat";
            EXPECT_TRUE(WriteLevelDat(path, level, 10));
            std::ifstream in(path, std::ios::binary);
            return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        }
        Files bedrockWorld(const std::string& root = {}) const {
            return {{root + "level.dat", levelDat(21)},
                    {root + "db/CURRENT", "MANIFEST-000004\n"},
                    {root + "db/MANIFEST-000004", "tables"},
                    {root + "db/000005.ldb", std::string(5000, 'x')}};
        }
        fs::path archive(const Files& files) const {
            const fs::path path = temp.Path() / "world.mcworld";
            fs::remove(path);
            mz_zip_archive zip{};
            EXPECT_TRUE(mz_zip_writer_init_file(&zip, path.string().c_str(), 0));
            for (const auto& [name, data] : files)
                EXPECT_TRUE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(),
                                                  MZ_DEFAULT_COMPRESSION))
                    << name;
            EXPECT_TRUE(mz_zip_writer_finalize_archive(&zip));
            mz_zip_writer_end(&zip);
            return path;
        }
        auto unpack(const fs::path& path, const storage::WorldImportLimits& limits = {}) const {
            return storage::UnpackWorld(
                path, target,
                [] {
                    return false;
                },
                limits);
        }

        test::TempDirectory temp;
        fs::path target = temp.Path() / "out" / "world-import";
    };
}

TEST_F(WorldImport, UnpacksABedrockWorldFromAnyFolder) {
    for (const std::string root : {"", "backups/My World/"}) {
        const fs::path path = archive(bedrockWorld(root));
        EXPECT_TRUE(storage::IsWorldArchive(path));
        const auto name = unpack(path);
        ASSERT_TRUE(name) << name.error();
        EXPECT_EQ(*name, "Castle: One");
        EXPECT_EQ(fs::file_size(target / "db" / "000005.ldb"), 5000u);
    }
}

TEST_F(WorldImport, RefusesPathsOutsideTheFolder) {
    for (const std::string bad :
         {"../outside.txt", "db/../../outside.txt", "C:/outside.txt", "/outside.txt"}) {
        Files files = bedrockWorld();
        files.push_back({bad, "data"});
        const fs::path path = temp.Path() / "world.mcworld";
        // The writer refuses a name with a leading slash, so it is changed afterwards.
        const bool absolute = bad.front() == '/';
        if (absolute)
            files.back().first = "#outside.txt";
        archive(files);
        if (absolute) {
            std::ifstream in(path, std::ios::binary);
            std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
            in.close();
            for (size_t at = 0; (at = bytes.find("#outside.txt", at)) != std::string::npos;)
                bytes[at] = '/';
            std::ofstream(path, std::ios::binary) << bytes;
        }
        EXPECT_FALSE(unpack(path)) << bad;
        EXPECT_FALSE(fs::exists(target)) << bad;
        EXPECT_FALSE(fs::exists(temp.Path() / "outside.txt")) << bad;
        EXPECT_FALSE(fs::exists(temp.Path() / "out" / "outside.txt")) << bad;
    }
}

TEST_F(WorldImport, RefusesWorldsThatAreTooLarge) {
    const fs::path path = archive(bedrockWorld());
    EXPECT_FALSE(unpack(path, {.bytes = 4000}));
    EXPECT_FALSE(unpack(path, {.files = 3}));
    EXPECT_FALSE(fs::exists(target));
    EXPECT_TRUE(unpack(path, {.files = 4}));
}

TEST_F(WorldImport, RefusesDamagedFiles) {
    const fs::path path = archive(bedrockWorld());
    fs::resize_file(path, fs::file_size(path) / 2);
    EXPECT_FALSE(unpack(path));

    Files noManifest = bedrockWorld();
    std::erase_if(noManifest, [](const auto& file) {
        return file.first == "db/MANIFEST-000004";
    });
    EXPECT_FALSE(unpack(archive(noManifest)));

    std::ofstream(path, std::ios::binary) << "no zip at all";
    EXPECT_FALSE(storage::IsWorldArchive(path));
    EXPECT_FALSE(unpack(path));
    EXPECT_FALSE(fs::exists(target));
}

TEST_F(WorldImport, NamesWhatCannotBeRead) {
    const auto java = unpack(archive({{"World/level.dat", "gzip"}, {"World/region/r.0.0.mca", "data"}}));
    ASSERT_FALSE(java);
    EXPECT_NE(java.error().find("Java"), std::string::npos);

    Files old = bedrockWorld();
    old.front().second = levelDat(16);
    const auto before = unpack(archive(old));
    ASSERT_FALSE(before);
    EXPECT_NE(before.error().find("1.18"), std::string::npos);
}

TEST_F(WorldImport, AddsTheWorldToTheList) {
    const fs::path worlds = temp.Path() / "singleplayer" / "worlds";
    fs::create_directories(worlds / "Castle_ One");
    ui::TitleModel model;
    screen::WorldLibrary library({model, [] {}, [](const std::string&) {}, [](const auto&) {},
                                  [&] {
                                      return worlds.string();
                                  },
                                  [&] {
                                      return temp.Path().string();
                                  },
                                  [] {},
                                  [](std::function<void(StopToken)> job) {
                                      job(StopToken());
                                      return true;
                                  }});
    const fs::path path = archive(bedrockWorld());
    library.Import(path, true);
    EXPECT_TRUE(model.worldImporting);
    EXPECT_EQ(model.page, ui::TitlePage::Worlds);
    library.Poll();
    EXPECT_FALSE(model.worldImporting);
    EXPECT_TRUE(model.worldMessage.empty()) << model.worldMessage;
    ASSERT_EQ(model.worlds.size(), 1u);
    EXPECT_EQ(model.worlds[0].folder, "Castle_ One (1)") << "another world keeps its folder";
    EXPECT_EQ(model.worldSelected, 0);
    EXPECT_FALSE(fs::exists(path)) << "a temporary archive goes";
}
