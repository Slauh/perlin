#include "client/systems/resources/TextureAnimation.hpp"
#include "client/systems/resources/AnimationFrame.hpp"
#include "client/systems/blocks/BlockLibrary.hpp"
#include "client/systems/blocks/BlockTextureResample.hpp"
#include "client/screen/screens/forms/FormImages.hpp"
#include "util/FileIo.hpp"
#include "util/PackPath.hpp"
#include "client/systems/resources/TextureLoader.hpp"
#include "client/systems/resources/TexturePack.hpp"

#include "client/systems/bindings/Keys.hpp"

#include "../support/TempDirectory.hpp"
#include "../support/TestData.hpp"
#include <gtest/gtest.h>
#include <miniz.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string_view>

using namespace perlin;
namespace fs = std::filesystem;

namespace {
    void writePng(const fs::path& p, int w, int h, unsigned r, unsigned g, unsigned b) {
        fs::create_directories(p.parent_path());
        std::vector<unsigned char> px((size_t)w * h * 4);
        for (size_t i = 0; i < px.size(); i += 4) {
            px[i] = (unsigned char)r;
            px[i + 1] = (unsigned char)g;
            px[i + 2] = (unsigned char)b;
            px[i + 3] = 255;
        }
        size_t len = 0;
        void* png = tdefl_write_image_to_png_file_in_memory(px.data(), w, h, 4, &len);
        FILE* f = fopen(p.string().c_str(), "wb");
        fwrite(png, 1, len, f);
        fclose(f);
        mz_free(png);
    }
}

class TexturePackTest : public testing::Test {
protected:
    TexturePackTest() {
        writePng(packs / "Fake 64x/textures/blocks/stone.png", 64, 64, 200, 10, 10);
        writePng(packs / "Fake 64x/textures/blocks/dirt.png", 64, 64, 10, 200, 10);
    }
    ~TexturePackTest() override {
        pack.Close();
    }
    void zipPack() {
        mz_zip_archive zip{};
        ASSERT_TRUE(mz_zip_writer_init_file(&zip, (packs / "Zipped.mcpack").string().c_str(), 0));
        for (const char* n : {"stone.png", "dirt.png"}) {
            const std::string src = (packs / "Fake 64x/textures/blocks" / n).string();
            EXPECT_TRUE(mz_zip_writer_add_file(&zip, (std::string("Top Folder/textures/blocks/") + n).c_str(),
                                               src.c_str(), nullptr, 0, MZ_DEFAULT_LEVEL));
        }
        EXPECT_TRUE(mz_zip_writer_finalize_archive(&zip));
        EXPECT_TRUE(mz_zip_writer_end(&zip));
    }

    const perlin::test::TempDirectory temporary;
    const fs::path packs = temporary.Path() / "packs";
    TexturePack& pack = TexturePack::Instance();
    std::string error;
};

TEST_F(TexturePackTest, FormImages) {
    const auto png = file::Read((packs / "Fake 64x/textures/blocks/stone.png").string());
    auto image = ui::PrepareFormImage(png);
    EXPECT_EQ(image.width, 64);
    EXPECT_EQ(image.height, 64);
    EXPECT_EQ(image.pixels.size(), 64 * 64 * 4);
    EXPECT_TRUE(ui::PrepareFormImage("bad image").pixels.empty());
    writePng(temporary.Path() / "wide.png", 1025, 1, 200, 10, 10);
    EXPECT_TRUE(ui::PrepareFormImage(file::Read((temporary.Path() / "wide.png").string())).pixels.empty());
    ui::PreparedFormImages cache(64 * 64 * 4);
    const auto* pixels = image.pixels.data();
    cache.Store("first", std::move(image));
    cache.Store("second", ui::PrepareFormImage(png));
    Texture out;
    EXPECT_FALSE(cache.Take("second", out));
    EXPECT_TRUE(cache.Take("first", out));
    EXPECT_EQ(out.pixels.data(), pixels);
    EXPECT_FALSE(cache.Take("first", out));
    cache.Store("second", ui::PrepareFormImage(png));
    EXPECT_TRUE(cache.Take("second", out));
    EXPECT_EQ(out.pixels.front(), 200);
    cache.Store("first", ui::PrepareFormImage(png));
    cache.Clear();
    EXPECT_FALSE(cache.Take("first", out));
    cache.Store("third", ui::PrepareFormImage(png));
    EXPECT_TRUE(cache.Take("third", out));
}

TEST_F(TexturePackTest, OpensUnicodeNames) {
    zipPack();
    const fs::path unicode = u8"\u00a7a Snow \u96ea \U0001f332.mcpack";
    fs::copy_file(packs / "Zipped.mcpack", packs / unicode);
    const std::string invalid("bad\0name", 8);
    Texture loaded;
    EXPECT_TRUE(pack.OpenStack(packs.string(), {invalid, paths::PackName(unicode)}, error));
    EXPECT_FALSE(error.empty());
    EXPECT_TRUE(pack.Load("textures/blocks/dirt.png", loaded));
    EXPECT_EQ(loaded.width, 64);
    EXPECT_FALSE(pack.OpenStack(packs.string(), {invalid}, error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(pack.Active());
    const fs::path folder = u8"\u96ea";
    fs::copy(packs / "Fake 64x", packs / folder, fs::copy_options::recursive);
    EXPECT_TRUE(pack.Open(packs.string(), paths::PackName(folder), error));
    EXPECT_TRUE(pack.Load("textures/blocks/stone.png", loaded));
    EXPECT_EQ(loaded.width, 64);
}

TEST_F(TexturePackTest, OpensFolders) {
    EXPECT_TRUE(pack.Open(packs.string(), "Fake 64x", error));
    EXPECT_TRUE(pack.Active());
    Texture probe;
    EXPECT_TRUE(pack.Load("textures/blocks/stone.png", probe));
    EXPECT_EQ(probe.width, 64);
    EXPECT_FALSE(pack.Load("textures/blocks/nope.png", probe));
}

TEST_F(TexturePackTest, ReadsTheAnimationOfAJavaTexture) {
    const auto java = packs / "Java";
    const auto blocks = java / "assets/minecraft/textures/block";
    fs::create_directories(blocks);
    std::ofstream(java / "pack.mcmeta") << R"({"pack": {"pack_format": 15, "description": ""}})";
    writePng(blocks / "stone.png", 16, 64, 1, 2, 3);
    std::ofstream(blocks / "stone.png.mcmeta") << R"({"animation": {"frametime": 3}})";
    writePng(blocks / "dirt.png", 16, 64, 1, 2, 3);
    std::ofstream(blocks / "dirt.png.mcmeta") << R"({"texture": {"blur": false}})";
    ASSERT_TRUE(pack.Open(packs.string(), "Java", error)) << error;
    Texture probe;
    ASSERT_TRUE(pack.Load("textures/blocks/stone.png", probe));
    ASSERT_NE(probe.animation, nullptr);
    EXPECT_EQ(probe.animation->steps.size(), 4u);
    EXPECT_EQ(probe.animation->steps.back().end, 12u);
    ASSERT_TRUE(pack.Load("textures/blocks/dirt.png", probe));
    EXPECT_EQ(probe.animation, nullptr);
}

TEST(BlockAnimation, BlendingBeforeEnlargementMatchesEveryAtlasByteAndNotification) {
    constexpr int tilePx = 64;
    constexpr size_t tileBytes = tilePx * tilePx * 4;
    for (const int side : {16, 21, 32, 64, 128}) {
        for (const bool java : {false, true}) {
            SCOPED_TRACE(testing::Message() << "side " << side << ", Java " << java);
            BlockLibrary lib;
            lib.tilePx = tilePx;
            lib.ready = true;
            Texture sheet;
            sheet.width = java ? side * 2 : side;
            sheet.height = java ? side : side * 2;
            sheet.pixels.resize(static_cast<size_t>(sheet.width) * sheet.height * 4);
            for (size_t i = 0; i < sheet.pixels.size(); ++i)
                sheet.pixels[i] = static_cast<uint8_t>(i * 13 + i / 17);
            BlockLibrary::Flipbook flipbook;
            flipbook.atlasTile = "example";
            flipbook.ticksPerFrame = 5;
            flipbook.order = {1, 0, 0};
            if (java) {
                sheet.animation = ParseTextureAnimation(
                    R"({"animation":{"interpolate":true,"frametime":5,"frames":[1,{"index":0,"time":7},0]}})",
                    sheet.width, sheet.height);
                ASSERT_NE(sheet.animation, nullptr);
            }
            const int tile = lib.StoreTile("example", sheet, java ? nullptr : &flipbook);
            ASSERT_GT(tile, 0);
            const auto& animation = lib.animByTile.at(tile);
            const int storedSide = std::min(side, tilePx);
            EXPECT_EQ(animation.pixels.size(), static_cast<size_t>(storedSide) * storedSide * 4 * 2);

            // Reference order: resample the whole sheet first, then blend at the atlas resolution.
            std::vector<uint8_t> frames[2];
            for (int i = 0; i < 2; ++i) {
                frames[i].resize(tileBytes);
                const size_t offset = static_cast<size_t>(i) * side * (java ? 1 : side) * 4;
                ResampleFrame(sheet.pixels.data() + offset, side, side, sheet.width, tilePx,
                              frames[i].data());
            }
            auto expected = frames[1];
            for (const uint64_t tick : {0, 1, 1, 4, 5, 6, 12, 14, 15, 17, 74, 0}) {
                SCOPED_TRACE(tick);
                const auto sample = animation.At(tick);
                const bool changed = UpdateAnimationFrame(expected.data(), frames[sample.current].data(),
                                                          frames[sample.next].data(), tileBytes, sample.ticks,
                                                          sample.subframe);
                int updates = 0;
                lib.PollAnimation(tick, [&](int updated, const uint8_t* pixels) {
                    ++updates;
                    EXPECT_EQ(updated, tile);
                    EXPECT_EQ(pixels, lib.AtlasPixels().data() + tileBytes * tile);
                });
                EXPECT_EQ(updates, changed ? 1 : 0);
                std::vector<uint8_t> actual;
                ASSERT_TRUE(lib.TilePixels(tile, actual));
                EXPECT_EQ(actual, expected);
            }
        }
    }
}

TEST(BlockAnimation, HiddenTilesWaitUntilTheyAreShown) {
    constexpr int side = 16;
    BlockLibrary lib;
    lib.tilePx = 32;
    lib.ready = true;
    Texture sheet;
    sheet.width = side;
    sheet.height = side * 3;
    for (const uint8_t shade : {30, 90, 150})
        sheet.pixels.insert(sheet.pixels.end(), static_cast<size_t>(side) * side * 4, shade);
    BlockLibrary::Flipbook flipbook;
    flipbook.atlasTile = "example";
    flipbook.ticksPerFrame = 4;
    const int tile = lib.StoreTile("example", sheet, &flipbook);
    ASSERT_GT(tile, 0);

    bool visible = false;
    int uploads = 0;
    const auto poll = [&](uint64_t tick) {
        lib.PollAnimation(
            tick,
            [&](int, const uint8_t*) {
                ++uploads;
            },
            [&](int asked) {
                EXPECT_EQ(asked, tile);
                return visible;
            });
    };
    const auto shade = [&](bool current) {
        std::vector<uint8_t> pixels;
        EXPECT_TRUE(current ? lib.CurrentPixels(tile, pixels) : lib.TilePixels(tile, pixels));
        EXPECT_EQ(pixels.size(), size_t{32 * 32 * 4});
        return static_cast<int>(pixels.at(0));
    };
    poll(4);
    poll(6);
    EXPECT_EQ(uploads, 0);
    EXPECT_EQ(shade(false), 30) << "the atlas keeps the first frame";
    EXPECT_EQ(shade(true), 120) << "half way between two frames";
    visible = true;
    poll(6);
    EXPECT_EQ(uploads, 1) << "it catches up in the same tick";
    EXPECT_EQ(shade(false), 120);
    EXPECT_EQ(shade(true), 120);
}

TEST_F(TexturePackTest, OpensArchives) {
    zipPack();
    Texture probe;
    EXPECT_TRUE(pack.Open(packs.string(), "Zipped.mcpack", error));
    EXPECT_FALSE(fs::exists(packs / ".cache"));
    EXPECT_TRUE(pack.Load("textures/blocks/dirt.png", probe));
    EXPECT_EQ(probe.width, 64);
    EXPECT_TRUE(pack.Load("Textures/Blocks/DIRT.png", probe));
    EXPECT_FALSE(pack.Open(packs.string(), "missing", error));
    EXPECT_FALSE(error.empty());
}

TEST_F(TexturePackTest, ReadsSounds) {
    {
        mz_zip_archive zip{};
        const std::string zipPath = (packs / "Sounds.mcpack").string();
        constexpr uint8_t sample[] = {1, 2, 3};
        EXPECT_TRUE(mz_zip_writer_init_file(&zip, zipPath.c_str(), 0));
        EXPECT_TRUE(mz_zip_writer_add_mem(&zip, "Sounds Only/sounds/damage/hit1.ogg", sample, sizeof(sample),
                                          MZ_DEFAULT_LEVEL));
        EXPECT_TRUE(mz_zip_writer_finalize_archive(&zip));
        EXPECT_TRUE(mz_zip_writer_end(&zip));
        EXPECT_TRUE(pack.Open(packs.string(), "Sounds.mcpack", error));
        std::vector<uint8_t> bytes;
        EXPECT_TRUE(pack.AssetRead(pack.Generation(), 0, "sounds/damage/hit1.ogg", bytes));
        EXPECT_EQ(bytes, (std::vector<uint8_t>{1, 2, 3}));
    }
}

TEST_F(TexturePackTest, ReplacesVanillaTiles) {
    const std::string vanilla = perlin::test::vanillaPack();
    if (vanilla.empty())
        GTEST_SKIP() << "set PERLIN_VANILLA_PACK to the extracted vanilla resource pack";
    zipPack();
    EXPECT_TRUE(pack.Open(packs.string(), "Zipped.mcpack", error));
    BlockLibrary lib;
    lib.SetTexturePack(true);
    EXPECT_EQ(lib.OwnTilePx(), 64);
    EXPECT_EQ(BlockLibrary::TilePx(), 16);
    for (int attempt = 0; attempt < 12 && !lib.EnsureLoaded((temporary.Path() / "perlin").string(), vanilla);
         attempt++) {}
    EXPECT_TRUE(lib.Ready());
    const int tiles = lib.TilesLoaded();
    EXPECT_GT(tiles, 100);
    EXPECT_EQ(lib.AtlasPixels().size(), (size_t)tiles * 64 * 64 * 4);
    int stoneTile = 0;
    for (int t = 1; t < tiles; t++)
        if (lib.TilePathOf(t) == "textures/blocks/stone")
            stoneTile = t;
    ASSERT_GT(stoneTile, 0);

    const uint8_t* p = lib.AtlasPixels().data() + (size_t)stoneTile * 64 * 64 * 4;
    EXPECT_EQ(p[0], 200);
    EXPECT_EQ(p[1], 10);
    EXPECT_EQ(p[2], 10);
    const uint8_t* last = p + ((size_t)63 * 64 + 63) * 4;
    EXPECT_EQ(last[0], 200);
    struct FireLayer {
        int tile;
        int phase;
        Texture strip;
    };
    std::vector<FireLayer> fireLayers;
    for (const std::string name : {"fire", "soul_fire"}) {
        const BlockAppearance* appearance = lib.LookByName("minecraft:" + name);
        ASSERT_TRUE(appearance);
        EXPECT_GT(appearance->top, 0);
        EXPECT_GT(appearance->bottom, 0);
        EXPECT_NE(appearance->top, appearance->bottom);
        for (int layer = 0; layer < 2; ++layer) {
            FireLayer fire{layer == 0 ? appearance->top : appearance->bottom, layer == 0 ? 16 : 0, {}};
            const std::string path =
                vanilla + "/textures/blocks/" + name + "_" + std::to_string(layer) + ".png";
            ASSERT_TRUE(LoadTexture(path, fire.strip)) << path;
            ASSERT_EQ(fire.strip.width, 16);
            ASSERT_EQ(fire.strip.height, 512);
            fireLayers.push_back(std::move(fire));
        }
    }
    const auto checkFireFrames = [&](int tick) {
        for (const FireLayer& fire : fireLayers) {
            std::vector<uint8_t> pixels;
            EXPECT_TRUE(lib.TilePixels(fire.tile, pixels));
            if (pixels.empty())
                continue;
            const size_t frameOffset = static_cast<size_t>((tick + fire.phase) % 32) * 16 * 16 * 4;
            const auto* expected = fire.strip.pixels.data() + frameOffset;

            for (size_t y = 0; y < 16; ++y)
                for (size_t x = 0; x < 16; ++x) {
                    const auto* pixel = pixels.data() + (y * 4 * 64 + x * 4) * 4;
                    const auto* source = expected + (y * 16 + x) * 4;
                    EXPECT_TRUE(std::equal(source, source + 4, pixel));
                }
        }
    };
    checkFireFrames(0);
    for (int tick : {1, 15, 16, 31, 32}) {
        int animated = 0;
        lib.PollAnimation(tick, [&](int, const uint8_t*) {
            animated++;
        });
        EXPECT_GE(animated, 4);
        checkFireFrames(tick);
    }
    BlockLibrary::SetLiveTilePx(lib.OwnTilePx());
    EXPECT_EQ(BlockLibrary::TilePx(), 64);
    float u0, v0, u1, v1;
    BlockLibrary::TileUV(1, u0, v0, u1, v1);
    EXPECT_GT(u1, u0);
    EXPECT_GT(v1, v0);
    EXPECT_NEAR((u1 - u0), (1.0f / 128 - 1.0f / (128 * 64)), 1e-6f);
}
