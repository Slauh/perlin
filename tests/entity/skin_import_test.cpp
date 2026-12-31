#include "client/systems/attachable/ModelArm.hpp"
#include "client/systems/resources/SkinImport.hpp"
#include "client/systems/resources/SkinLoader.hpp"
#include "client/ui/SkinPreview.hpp"
#include "util/FileIo.hpp"

#include <gtest/gtest.h>
#include <miniz.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {
    namespace fs = std::filesystem;
    using namespace perlin;

    constexpr const char* kModels = R"({
        "format_version": "1.12.0",
        "minecraft:geometry": [
            {"description": {"identifier": "geometry.test.robot", "texture_width": 64, "texture_height": 64},
             "bones": [
                {"name": "body", "pivot": [0, 24, 0],
                 "cubes": [{"origin": [-6, 6, -4], "size": [12, 18, 8], "uv": [0, 0]}]},
                {"name": "rightArm", "parent": "body", "pivot": [-6, 22, 0],
                 "cubes": [{"origin": [-10, 8, -2], "size": [4, 16, 4], "uv": [0, 32]}]},
                {"name": "rightClaw", "parent": "rightArm", "pivot": [-8, 8, 0],
                 "cubes": [{"origin": [-10, 4, -2], "size": [4, 4, 4], "uv": [32, 32]}]}
             ]},
            {"description": {"identifier": "geometry.test.other", "texture_width": 64, "texture_height": 64},
             "bones": [{"name": "body", "cubes": [{"origin": [0, 0, 0], "size": [1, 1, 1], "uv": [0, 0]}]}]}
        ]
    })";

    std::string Png(int width, int height) {
        std::vector<uint8_t> pixels(static_cast<size_t>(width * height) * 4, 200);
        size_t size = 0;
        void* data = tdefl_write_image_to_png_file_in_memory(pixels.data(), width, height, 4, &size);
        std::string png(static_cast<const char*>(data), size);
        mz_free(data);
        return png;
    }

    class SkinImportTest : public ::testing::Test {
    protected:
        void SetUp() override {
            root = fs::temp_directory_path() /
                   ("perlin-skins-" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            ASSERT_TRUE(fs::create_directories(root));
        }
        void TearDown() override {
            std::error_code ec;
            fs::remove_all(root, ec);
        }
        fs::path Pack(const std::vector<std::pair<std::string, std::string>>& files) const {
            const fs::path path = root / "pack.mcpack";
            mz_zip_archive zip{};
            EXPECT_TRUE(mz_zip_writer_init_file(&zip, path.string().c_str(), 0));
            for (const auto& [name, data] : files)
                EXPECT_TRUE(
                    mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_BEST_SPEED));
            EXPECT_TRUE(mz_zip_writer_finalize_archive(&zip));
            mz_zip_writer_end(&zip);
            return path;
        }
        LoadedSkin Load(const fs::path& skin) const {
            SkinConfig config;
            config.skinPath = skin.string();
            LoadedSkin loaded;
            std::string error;
            EXPECT_TRUE(LoadSkinConfig(config, loaded, error)) << error;
            return loaded;
        }

        fs::path root;
    };

    TEST(SkinModel, KeepsOnlyTheModelOfTheSkin) {
        const auto robot = ReadSkinModel(kModels, "geometry.test.robot");
        ASSERT_TRUE(robot);
        EXPECT_EQ(robot->name, "geometry.test.robot");
        EXPECT_EQ(robot->json.find("geometry.test.other"), std::string::npos);
        EXPECT_FALSE(ReadSkinModel(kModels)) << "one of two models was guessed";
        EXPECT_FALSE(ReadSkinModel(kModels, "geometry.test.none"));
        EXPECT_FALSE(ReadSkinModel("{"));
        EXPECT_FALSE(ReadSkinModel(R"({"geometry.a:geometry.b": {"bones": []}})")) << "its parent is missing";

        const auto derived = ReadSkinModel(R"({
            "geometry.base": {"bones": [{"name": "body", "cubes": [{"origin": [0,0,0], "size": [1,1,1]}]}]},
            "geometry.child:geometry.base": {"bones": [{"name": "head"}]}})");
        ASSERT_TRUE(derived) << derived.error();
        EXPECT_EQ(derived->name, "geometry.child");
        EXPECT_NE(derived->json.find("geometry.base"), std::string::npos);
    }

    TEST_F(SkinImportTest, PacksAreTakenApart) {
        const auto pack = Pack({{"My Pack/skins.json", R"({"serialize_name": "Mine", "skins": [
                {"localization_name": "robot", "geometry": "geometry.test.robot", "texture": "robot.png"},
                {"localization_name": "plain", "geometry": "geometry.humanoid.customSlim",
                 "texture": "plain.png", "cape": "cape.png"},
                {"localization_name": "lost", "geometry": "geometry.test.none", "texture": "plain.png"},
                {"localization_name": "odd", "geometry": "geometry.humanoid.custom", "texture": "odd.png"}]})"},
                                {"My Pack/geometry.json", kModels},
                                {"My Pack/robot.png", Png(64, 64)},
                                {"My Pack/plain.png", Png(64, 64)},
                                {"My Pack/odd.png", Png(50, 50)},
                                {"My Pack/cape.png", Png(64, 32)},
                                {"My Pack/texts/en_US.lang", "skin.Mine.robot=Big Robot\t#\n"}});
        EXPECT_TRUE(IsSkinPack(pack));
        const auto added = AddSkinPack(pack, root / "skins", root / "capes");
        ASSERT_TRUE(added) << added.error();
        ASSERT_EQ(added->skins.size(), 2u);
        EXPECT_EQ(added->refused, 2u);
        EXPECT_EQ(added->capes, 1u);
        EXPECT_EQ(added->skins[0].name, "Big Robot");
        EXPECT_TRUE(Load(added->skins[0].file).hasModel());
        EXPECT_FALSE(Load(added->skins[1].file).hasModel());
        EXPECT_FALSE(IsSkinPack(root / "missing.mcpack"));
        EXPECT_FALSE(AddSkinPack(Pack({{"skins.json", "\x01\x02"}}), root / "skins", root / "capes"))
            << "a protected pack was accepted";
    }

    TEST_F(SkinImportTest, PicturesTakeTheirModelAlong) {
        const auto model = ReadSkinModel(kModels, "geometry.test.robot");
        ASSERT_TRUE(model);
        file::Write(root / "in/robot.png", Png(64, 64));
        file::Write(root / "in/robot.geo.json", model->json);
        const auto first = AddSkin(root / "in/robot.png", root / "skins");
        ASSERT_TRUE(first) << first.error();
        EXPECT_TRUE(Load(*first).hasModel());
        const auto second = AddSkin(root / "in/robot.png", root / "skins");
        ASSERT_TRUE(second);
        EXPECT_NE(*first, *second) << "a skin was overwritten";

        file::Write(root / "in/plain.png", Png(64, 64));
        const auto plain = AddSkin(root / "in/plain.png", root / "skins");
        ASSERT_TRUE(plain);
        EXPECT_FALSE(Load(*plain).hasModel());
        EXPECT_TRUE(GiveSkinModel(*plain, root / "in/robot.geo.json"));
        EXPECT_TRUE(Load(*plain).hasModel());
        EXPECT_NE(Load(*plain).skinId, "");
    }

    TEST(SkinModel, ShowsInThePreviewAndInTheHand) {
        const auto model = ReadSkinModel(kModels, "geometry.test.robot");
        ASSERT_TRUE(model);
        attachable::GeometryLibrary library;
        library.Load(model->json);
        const auto* geometry = library.Find(model->name);
        ASSERT_TRUE(geometry);

        const auto right = attachable::ArmOfModel(*geometry, true);
        EXPECT_EQ(right.base.size(), 12u) << "the claw belongs to the arm, the body does not";
        for (const auto& quad : right.base)
            for (const auto& p : quad.p)
                EXPECT_GE(p.y, -2.01f) << "the hand points down from the shoulder";
        EXPECT_TRUE(attachable::ArmOfModel(*geometry, false).base.empty());

        const std::vector<unsigned char> pixels(64 * 64 * 4, 200);
        ui::SkinView view;
        view.skin = &pixels;
        view.skinW = view.skinH = 64;
        view.model = geometry;
        const Texture picture = ui::RenderSkin3D(view, 60, 90);
        ASSERT_EQ(picture.pixels.size(), 60u * 90u * 4u);
        size_t drawn = 0;
        for (size_t i = 3; i < picture.pixels.size(); i += 4)
            drawn += picture.pixels[i] > 0;
        EXPECT_GT(drawn, 400u);
        EXPECT_LT(drawn, 60u * 90u);
    }
}
