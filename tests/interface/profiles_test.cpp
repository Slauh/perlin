#include "client/systems/config/Profiles.hpp"
#include "util/EnvVar.hpp"
#include "util/FileName.hpp"
#include "util/Paths.hpp"
#include "../support/SavedEnvironment.hpp"

#include <gtest/gtest.h>
#include <chrono>
#include <filesystem>
#include <string>

namespace {
    using namespace perlin;

    TEST(Profiles, KeepSettingsAndLeaveTheAccountAlone) {
        Options pvp;
        pvp.language = "en_US";
        pvp.playerName = "Somebody";
        pvp.server = "private.example:19132";
        pvp.fov = 100;
        pvp.renderDistance = 6;
        pvp.texturePacks = {"short swords.zip"};
        pvp.keys[static_cast<size_t>(Action::Jump)] = Binding::MouseButton(1);
        pvp.sendCrashReports = true;
        const std::string text = profiles::Pack(pvp, {});
        for (const char* own :
             {"Somebody", "private.example", "sendCrashReports", "language", "eulaAccepted"})
            EXPECT_EQ(text.find(own), std::string::npos) << own;

        Options now;
        now.language = "fr_FR";
        now.playerName = "Other";
        now.fov = 70;
        const auto loaded = profiles::Unpack(text, now, {});
        ASSERT_TRUE(loaded);
        EXPECT_FLOAT_EQ(loaded->fov, 100);
        EXPECT_EQ(loaded->renderDistance, 6);
        EXPECT_EQ(loaded->texturePacks, pvp.texturePacks);
        EXPECT_EQ(loaded->GetKey(Action::Jump), Binding::MouseButton(1));
        EXPECT_EQ(loaded->playerName, "Other");
        EXPECT_EQ(loaded->language, "fr_FR");
        EXPECT_FALSE(loaded->sendCrashReports);
    }

    TEST(Profiles, OlderAndForeignFilesOnlyChangeWhatTheyName) {
        Options now;
        now.language = "en_US";
        now.fov = 85;
        now.gamma = 0.25f;
        const auto loaded =
            profiles::Unpack(R"({"fov": 500, "later": [1], "playerName": "x", "version": 7})", now, {});
        ASSERT_TRUE(loaded);
        EXPECT_FLOAT_EQ(loaded->fov, 110) << "a value outside its range is limited";
        EXPECT_FLOAT_EQ(loaded->gamma, 0.25f);
        EXPECT_EQ(loaded->playerName, now.playerName);
        EXPECT_FALSE(profiles::Unpack("{\"fov\":", now, {}));
        EXPECT_FALSE(profiles::Unpack(R"({"fov": "wide"})", now, {}));
    }

    TEST(Profiles, SwitchOnlyTheModsTheyKnow) {
        Options saved;
        saved.disabledMods = {"b", "gone"};
        const std::string text = profiles::Pack(saved, {"a", "b", "gone"});
        Options now;
        now.disabledMods = {"a", "new"};
        const auto loaded = profiles::Unpack(text, now, {"a", "b", "new"});
        ASSERT_TRUE(loaded);
        EXPECT_EQ(loaded->disabledMods, (std::vector<std::string>{"new", "b"}));
    }

    TEST(Profiles, ShaderSettingsStayWithTheirPack) {
        Options saved;
        saved.shaderPack = "bright.zip";
        saved.shaderSettings = {{"glow", 2}};
        const std::string text = profiles::Pack(saved, {});
        Options now;
        now.shaderPack = "dark.zip";
        now.shaderSettings = {{"fog", 1}};
        const auto other = profiles::Unpack(text, now, {});
        ASSERT_TRUE(other);
        EXPECT_EQ(other->shaderPack, "bright.zip");
        EXPECT_EQ(other->shaderSettings, now.shaderSettings) << "still those of the pack in use";
        EXPECT_EQ(other->inactiveShaderSettings.at("bright.zip"), saved.shaderSettings);
        now.shaderPack = "bright.zip";
        EXPECT_EQ(profiles::Unpack(text, now, {})->shaderSettings, saved.shaderSettings);
    }

    TEST(Profiles, FilesCanBeListedRenamedAndRemoved) {
        namespace fs = std::filesystem;
        const auto root = fs::temp_directory_path() /
                          ("perlin-profiles-" +
                           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ASSERT_TRUE(fs::create_directory(root));
        const test::SavedEnvironment environment{"PERLIN_DATA_DIR"};
        ASSERT_TRUE(env::Set("PERLIN_DATA_DIR", root.string()));
        ASSERT_EQ(fs::path(paths::DataDir()), root);
        EXPECT_TRUE(profiles::List().empty());
        Options options;
        EXPECT_TRUE(profiles::Save("Bed Wars", options, {}));
        EXPECT_TRUE(profiles::Save("Bâtir v1.2", options, {}));
        EXPECT_EQ(profiles::List(), (std::vector<std::string>{"Bed Wars", "Bâtir v1.2"}));
        EXPECT_TRUE(profiles::Load("Bâtir v1.2", options, {}));
        EXPECT_FALSE(profiles::Rename("Bed Wars", "Bâtir v1.2")) << "another profile was overwritten";
        EXPECT_TRUE(profiles::Rename("Bed Wars", "Sky Wars"));
        EXPECT_FALSE(profiles::Load("Bed Wars", options, {}));
        EXPECT_TRUE(profiles::Remove("Sky Wars"));
        EXPECT_EQ(profiles::List().size(), 1u);
        EXPECT_EQ(file::SafeStem("../a/b?"), "_a_b_");
        fs::remove_all(root);
    }
}
