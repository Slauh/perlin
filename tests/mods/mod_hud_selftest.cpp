#include "client/features/mods/ModHudLogic.hpp"
#include "client/features/mods/PluginFont.hpp"
#include "client/ui/ChatLog.hpp"
#include "client/ui/HudOverrides.hpp"
#include "client/ui/draw/LayerLook.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <string>
#include <vector>

namespace perlin {
    namespace {
        using namespace mods::hud_logic;

        constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

        abi::ChatPart Part(std::string text, abi::ChatClick click = abi::ChatClick::None,
                           std::string value = {}) {
            abi::ChatPart part;
            part.text = std::move(text);
            part.click = click;
            part.value = std::move(value);
            return part;
        }

        java::RichChat Plain(std::string text) {
            java::RichChat chat;
            chat.text = std::move(text);
            return chat;
        }

        // Every letter is one wide.
        const auto kLetters = [](std::string_view text) {
            return static_cast<float>(text.size());
        };

        TEST(ModHud, ChatPartsBecomeActions) {
            auto parts = std::vector{Part("Plain "), Part("go", abi::ChatClick::Run, "/x"),
                                     Part("me", abi::ChatClick::Plugin, "a:b")};
            parts[2].hover = "tip";
            parts[2].color = 0x80FF8000;
            const auto chat = ChatText(parts, 7);
            ASSERT_TRUE(chat);
            EXPECT_EQ(chat->text, "Plain \xC2\xA7rgo\xC2\xA7rme");
            ASSERT_EQ(chat->actions.size(), 2u);
            EXPECT_EQ(chat->actions[0].command, "mod:run:/x");
            EXPECT_EQ(chat->text.substr(chat->actions[0].begin, 2), "go");
            EXPECT_EQ(chat->actions[1].command, "mod:call:7:a:b");
            ASSERT_TRUE(chat->actions[1].hover);
            EXPECT_EQ(chat->actions[1].hover->text, "tip");
            EXPECT_EQ(chat->actions[1].color, 0x80FF8000u);
        }

        TEST(ModHud, ChatClicksUseTheCommandsOfTheChat) {
            const auto command = [](abi::ChatClick click, const char* value) {
                const auto chat = ChatText({Part("x", click, value)}, 1);
                return chat && chat->actions.size() == 1 ? chat->actions[0].command : std::string();
            };
            EXPECT_EQ(command(abi::ChatClick::Suggest, "/say "), "java:suggest:/say ");
            EXPECT_EQ(command(abi::ChatClick::Copy, "a b"), "java:copy:a b");
            EXPECT_EQ(command(abi::ChatClick::Url, "https://example.com/x"), "url:https://example.com/x");
        }

        TEST(ModHud, ChatPartsAreChecked) {
            EXPECT_FALSE(ChatText({}, 1));
            EXPECT_FALSE(ChatText({Part("")}, 1));
            EXPECT_FALSE(ChatText({Part("a\x01")}, 1));
            EXPECT_FALSE(ChatText({Part("a", abi::ChatClick::Run)}, 1));
            EXPECT_FALSE(ChatText({Part("a", abi::ChatClick::Run, "x\ny")}, 1));
            EXPECT_FALSE(ChatText({Part("a", abi::ChatClick::Url, "file:///etc/passwd")}, 1));
            EXPECT_FALSE(ChatText({Part("a", static_cast<abi::ChatClick>(99))}, 1));
            EXPECT_FALSE(ChatText(std::vector(kMaxChatParts + 1, Part("a")), 1));
            EXPECT_FALSE(ChatText({Part(std::string(kMaxChatBytes + 1, 'a'))}, 1));
            EXPECT_TRUE(ChatText(std::vector(kMaxChatParts, Part("a")), 1));
        }

        TEST(ModHud, ChatSenderNeedsBrackets) {
            EXPECT_EQ(ChatSender("<Steve> hi"), "Steve");
            EXPECT_EQ(ChatSender("\xC2\xA7"
                                 "a<Steve> hi"),
                      "Steve");
            EXPECT_EQ(ChatSender("Steve: hi"), "");
            EXPECT_EQ(ChatSender("<> hi"), "");
        }

        TEST(ModHud, ChatLinesKeepTheirId) {
            ui::ChatLog log;
            const uint64_t first = log.ReserveId(), second = log.ReserveId();
            log.AddLocalMessage(first, Plain("one"), 1);
            log.AddLocalMessage(second, Plain("two"), 1);
            auto lines = log.Messages();
            ASSERT_EQ(lines.size(), 2u);
            EXPECT_EQ(lines[0].id, second);
            EXPECT_TRUE(log.EditMessage(first, Plain("changed")));
            lines = log.Messages();
            ASSERT_EQ(lines.size(), 2u);
            EXPECT_EQ(lines[1].id, first);
            EXPECT_EQ(lines[1].text, "changed");
            EXPECT_TRUE(log.RemoveMessage(first));
            EXPECT_FALSE(log.RemoveMessage(first));
            EXPECT_FALSE(log.EditMessage(first, Plain("gone")));
            EXPECT_EQ(log.Messages().size(), 1u);
        }

        TEST(ModHud, ChatScrollStopsBetweenLinesAndAtTheEnds) {
            ui::ChatLog log;
            for (int i = 0; i < 60; ++i)
                log.AddMessage("line " + std::to_string(i), 1);
            log.Open("", 0);
            log.ScrollTo(6.5f, 0, 0);
            log.UpdateScroll(0);
            EXPECT_FLOAT_EQ(log.ScrollPosition(), 6.5f);
            log.ScrollTo(12.5f, 1000, 0);
            log.UpdateScroll(500);
            EXPECT_GT(log.ScrollPosition(), 6.5f);
            EXPECT_LT(log.ScrollPosition(), 12.5f);
            log.UpdateScroll(1000);
            EXPECT_FLOAT_EQ(log.ScrollPosition(), 12.5f);
            log.ScrollTo(1e6f, 0, 1000);
            log.UpdateScroll(1000);
            EXPECT_FLOAT_EQ(log.ScrollPosition(), static_cast<float>(log.MaxScroll()));
        }

        TEST(ModHud, CommandFormsAreChecked) {
            abi::CommandArg mode, rest;
            mode.name = "mode";
            mode.kind = abi::CommandArgKind::Choice;
            mode.choices = {"fast"};
            rest.name = "rest";
            rest.kind = abi::CommandArgKind::Rest;
            abi::CommandForm form;
            form.args = {mode, rest};
            EXPECT_TRUE(ValidForms({form}));
            form.args = {rest, mode};
            EXPECT_FALSE(ValidForms({form}));
            mode.choices.clear();
            form.args = {mode};
            EXPECT_FALSE(ValidForms({form}));
            mode.choices = {"two words"};
            form.args = {mode};
            EXPECT_FALSE(ValidForms({form}));
            mode.choices = {"a"};
            mode.optional = true;
            rest.optional = false;
            form.args = {mode, rest};
            EXPECT_FALSE(ValidForms({form}));
        }

        TEST(ModHud, PositionsAreThreeParameters) {
            abi::CommandArg at;
            at.name = "to";
            at.kind = abi::CommandArgKind::Position;
            abi::CommandForm form;
            form.args = {at};
            const auto params = CommandParams(form, {});
            ASSERT_EQ(params.size(), 3u);
            EXPECT_EQ(params[2].name, "to z");
            EXPECT_EQ(params[0].values, std::vector<std::string>{"~"});
        }

        TEST(ModHud, LeasesEnd) {
            const auto now = TimePoint{} + std::chrono::hours(1);
            EXPECT_EQ(LeaseEnd(0, now), TimePoint::max());
            EXPECT_EQ(LeaseEnd(3, now), now + std::chrono::milliseconds(150));
            EXPECT_EQ(LeaseEnd(300, now), now + std::chrono::seconds(15));
        }

        TEST(ModHud, ControlsOfPluginsAddUp) {
            abi::HudControl one, two;
            one.dx = 5;
            one.scale = 2;
            one.alpha = 0.5f;
            two.dx = 3;
            two.scaleY = 3;
            two.alpha = 0.5f;
            two.hidden = true;
            ui::HudControlView view;
            Combine(view, one);
            Combine(view, two);
            EXPECT_FLOAT_EQ(view.dx, 8);
            EXPECT_FLOAT_EQ(view.scaleX, 2);
            EXPECT_FLOAT_EQ(view.scaleY, 6);
            EXPECT_FLOAT_EQ(view.alpha, 0.25f);
            EXPECT_TRUE(view.hidden);
        }

        TEST(ModHud, ViewsTurnAroundTheMiddle) {
            ui::HudOverrides overrides;
            overrides.controls["bar"] = {.dx = 10, .rotation = 90};
            const ui::draw::Box box{100, 50, 200, 70};
            const auto view = ui::HudViewNow(&overrides, "bar", box);
            const auto middle = view.transform.Apply(150, 60), corner = view.transform.Apply(200, 60);
            EXPECT_NEAR(middle[0], 160, 1e-3);
            EXPECT_NEAR(middle[1], 60, 1e-3);
            EXPECT_NEAR(corner[0], 160, 1e-3);
            EXPECT_NEAR(corner[1], 110, 1e-3);
            EXPECT_EQ(ui::HudViewNow(&overrides, "other", box).transform, ui::draw::Affine{});
            EXPECT_EQ(ui::HudViewNow(nullptr, "bar", box).transform, ui::draw::Affine{});
        }

        TEST(ModHud, PlacedViewsNeedNoOverrides) {
            const ui::draw::Box box{0, 0, 10, 10};
            const auto view = ui::HudViewNow(nullptr, "place:180.000000:0.250000", box);
            EXPECT_FLOAT_EQ(view.alpha, 0.25f);
            EXPECT_NEAR(view.transform.Apply(0, 0)[0], 10, 1e-3);
        }

        TEST(ModHud, OnlyMovesKeepTheScene) {
            ui::HudOverrides before, after;
            before.controls["a"] = {.dx = 1};
            after.controls["a"] = {.dx = 2, .rotation = 5};
            EXPECT_TRUE(after.SameScene(before));
            after.controls["a"].hidden = true;
            EXPECT_FALSE(after.SameScene(before));
            after = before;
            after.texts["b"] = "x";
            EXPECT_FALSE(after.SameScene(before));
        }

        TEST(ModHud, StoragePathsStayInside) {
            EXPECT_TRUE(StoragePath("fonts/a.ttf"));
            EXPECT_TRUE(StoragePath("a..b"));
            for (const char* path : {"", "/a", "../a", "a/../b", "a//b", "a/", "./a", "C:a", "a\\b"})
                EXPECT_FALSE(StoragePath(path)) << path;
            EXPECT_FALSE(StoragePath(std::string("a\0b", 3)));
            EXPECT_FALSE(StoragePath(std::string(600, 'a')));
        }

        TEST(ModHud, SheetsOfSquaresHaveFrames) {
            EXPECT_EQ(SheetFrames("textures/blocks/lava_still", 16, 320), 20);
            EXPECT_EQ(SheetFrames("textures/blocks/dirt", 16, 16), 1);
            EXPECT_EQ(SheetFrames("textures/ui/tall", 16, 320), 1);
            EXPECT_EQ(SheetFrames("textures/blocks/odd", 16, 40), 1);
        }

        TEST(ModHud, DurabilityGoesFromGreenToRed) {
            EXPECT_FLOAT_EQ(DurabilityOf(0, 100).width, 13);
            EXPECT_EQ(DurabilityOf(0, 100).rgba, 0x00FF00FFu);
            EXPECT_EQ(DurabilityOf(50, 100).rgba, 0xFFFF00FFu);
            EXPECT_EQ(DurabilityOf(100, 100).rgba, 0xFF0000FFu);
            EXPECT_FLOAT_EQ(DurabilityOf(500, 100).width, 0);
        }

        TEST(ModHud, PlainTextWraps) {
            using Size = std::pair<float, int>;
            EXPECT_EQ(MeasurePlain("hello world", 0, kLetters), Size(11, 1));
            EXPECT_EQ(MeasurePlain("a\nbcd", 0, kLetters), Size(3, 2));
            EXPECT_EQ(MeasurePlain("hello world", 7, kLetters), Size(6, 2));
            EXPECT_EQ(MeasurePlain("abcdefghij", 4, kLetters), Size(4, 3));
            // A width below one letter still ends.
            EXPECT_EQ(MeasurePlain("abc", 0.1f, kLetters).second, 3);
            EXPECT_EQ(MeasurePlain("", 5, kLetters), Size(0, 1));
        }

        TEST(ModHud, EveryLineIsAligned) {
            const auto pieces = LayPlain(ui::ParseFormatCodes("ab\xC2\xA7"
                                                              "ccd\nx",
                                                              true),
                                         1, kLetters);
            ASSERT_EQ(pieces.size(), 3u);
            EXPECT_FLOAT_EQ(pieces[0].x, -4);
            EXPECT_FLOAT_EQ(pieces[1].x, -2);
            EXPECT_TRUE(pieces[1].color);
            EXPECT_FALSE(pieces[0].color);
            EXPECT_FLOAT_EQ(pieces[2].x, -1);
            EXPECT_EQ(pieces[2].line, 1);
        }

        TEST(ModHud, CapturesAreTurnedAndScaled) {
            // Two rows of two pixels with four bytes of padding.
            const std::vector<uint8_t> bgra{1,  2,  3,  0, 5,  6,  7,  0, 9, 9, 9, 9,
                                            11, 12, 13, 0, 15, 16, 17, 0, 9, 9, 9, 9};
            EXPECT_EQ(ScaleCapture(bgra.data(), 12, 2, 2, false, 2, 2),
                      (std::vector<uint8_t>{3, 2, 1, 255, 7, 6, 5, 255, 13, 12, 11, 255, 17, 16, 15, 255}));
            EXPECT_EQ(ScaleCapture(bgra.data(), 12, 2, 2, true, 2, 1).size(), 8u);
            EXPECT_EQ(ScaleCapture(bgra.data(), 12, 2, 2, true, 1, 1), (std::vector<uint8_t>{10, 9, 8, 255}));
            EXPECT_EQ(ScaleCapture(bgra.data(), 12, 2, 2, true, 2, 2)[0], 13);
            EXPECT_EQ(ScaleCapture(bgra.data(), 12, 2, 2, false, 5, 5).size(), 100u);
        }

        TEST(ModHud, LayerLooksMoveAndClip) {
            ui::draw::LayerLook look;
            EXPECT_TRUE(look.Plain());
            look.transform = ui::draw::Affine::Move(10, 20);
            look.alpha = 0.5f;
            UiDraw draw;
            draw.scissor = true;
            draw.scissorRect[2] = draw.scissorRect[3] = 100;
            UiEffect effect;
            ui::draw::PaintLayer(draw, effect, look, 2);
            EXPECT_FLOAT_EQ(draw.model[12], 20);
            EXPECT_FLOAT_EQ(draw.model[13], 40);
            EXPECT_FLOAT_EQ(draw.opacity, 0.5f);
            EXPECT_EQ(draw.scissorRect[0], 20);
            EXPECT_EQ(draw.effect, nullptr);
            look.clipped = true;
            look.clip = {5, 5, 25, 25};
            look.corner = 3;
            UiDraw clipped;
            ui::draw::PaintLayer(clipped, effect, look, 2);
            EXPECT_EQ(clipped.scissorRect[0], 10);
            EXPECT_EQ(clipped.scissorRect[2], 40);
            ASSERT_EQ(clipped.effect, &effect);
            EXPECT_FLOAT_EQ(effect.corner, 6);
        }

        TEST(ModHud, LayerLooksAreFoundByName) {
            auto looks = std::make_shared<ui::draw::LayerLooks>();
            (*looks)["a/b"].alpha = 0.5f;
            ui::draw::SetLayerLooks(looks);
            EXPECT_TRUE(ui::draw::AnyLayerLook());
            EXPECT_NE(ui::draw::FindLayerLook("a/b"), nullptr);
            EXPECT_EQ(ui::draw::FindLayerLook("a/c"), nullptr);
            ui::draw::SetLayerLooks(nullptr);
            EXPECT_FALSE(ui::draw::AnyLayerLook());
        }

        // A font of 1000 units with one glyph, a square of 500 units, for the letter A.
        std::vector<uint8_t> SquareFont() {
            using Words = std::vector<int>;
            const std::pair<const char*, Words> tables[] = {
                {"cmap", {0, 1, 3, 1, 0, 12, 6, 12, 0, 65, 1, 1}},
                {"glyf", {1, 0, 0, 500, 500, 3, 0, 0x0101, 0x0101, 0, 0, 500, 0, 0, 500, 0, 0}},
                {"head",
                 {1, 0, 0, 0, 0, 0, 0, 0, 0, 1000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
                {"hhea", {1, 0, 800, -200, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2}},
                {"hmtx", {300, 0, 600, 0}},
                {"loca", {0, 0, 17}},
                {"maxp", {1, 0, 2}}};
            std::vector<uint8_t> font, body;
            const auto put = [](std::vector<uint8_t>& out, uint32_t value, int bytes) {
                for (int i = bytes; i-- > 0;)
                    out.push_back(static_cast<uint8_t>(value >> (i * 8)));
            };
            put(font, 0x00010000, 4);
            put(font, std::size(tables), 2);
            put(font, 0, 4);
            put(font, 0, 2);
            for (const auto& [name, words] : tables) {
                font.insert(font.end(), name, name + 4);
                put(font, 0, 4);
                put(font, static_cast<uint32_t>(12 + 16 * std::size(tables) + body.size()), 4);
                put(font, static_cast<uint32_t>(words.size() * 2), 4);
                for (const int word : words)
                    put(body, static_cast<uint32_t>(word), 2);
            }
            font.insert(font.end(), body.begin(), body.end());
            return font;
        }

        TEST(ModHud, FontsAreDrawn) {
            const auto font = mods::PluginFont::Load(SquareFont(), 10);
            ASSERT_NE(font, nullptr);
            EXPECT_FLOAT_EQ(font->LineHeight(), 11);
            EXPECT_FLOAT_EQ(font->Width("AA"), 12);
            const auto& glyph = font->Get('A');
            EXPECT_EQ(glyph.page, 0);
            EXPECT_FLOAT_EQ(glyph.width, 5);
            EXPECT_FLOAT_EQ(glyph.height, 5);
            EXPECT_FLOAT_EQ(glyph.top, 3);
            EXPECT_EQ(font->Pages()[0].rgba[(5 * mods::PluginFont::kPageSide + 5) * 4 + 3], 255);
            EXPECT_EQ(font->Get('B').page, -1);
        }

        TEST(ModHud, BrokenFontsStayInTheirFile) {
            EXPECT_EQ(mods::PluginFont::Load({}, 8), nullptr);
            EXPECT_EQ(mods::PluginFont::Load(std::vector<uint8_t>(5000, 7), 8), nullptr);
            const auto whole = SquareFont();
            const auto use = [](std::vector<uint8_t> bytes) {
                if (const auto font = mods::PluginFont::Load(std::move(bytes), 8))
                    font->Width("A B\n\xF0\x9F\x98\x80");
            };
            for (size_t size = 0; size < whole.size(); ++size)
                use({whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size)});
            for (size_t at = 0; at < whole.size(); ++at)
                for (const uint8_t value : {0x00, 0x7F, 0x80, 0xFF}) {
                    auto broken = whole;
                    broken[at] = value;
                    use(std::move(broken));
                }
        }

        TEST(ModHud, PasswordsStayHidden) {
            for (const char* text : {"/login hunter2", "/L x", "/register a a", " /authme:login x", "/login"})
                EXPECT_TRUE(AsksPassword(text)) << text;
            for (const char* text : {"", "/", "login hunter2", "/list", "/lobby", "say /login x"})
                EXPECT_FALSE(AsksPassword(text)) << text;
        }

        TEST(ModHud, NumbersMustBeFinite) {
            EXPECT_TRUE(Finite(1.0f, 2.0f));
            EXPECT_FALSE(Finite(1.0f, kNan));
        }
    }
}
