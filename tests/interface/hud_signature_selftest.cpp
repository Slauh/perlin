#include "client/ui/HudData.hpp"
#include "client/ui/HudRenderers.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <string>

using namespace perlin::ui;

namespace {
    class HudSignatureTest : public testing::Test {
    protected:
        HudSignatureTest() {
            RegisterHudRenderers(emitter, state, {});
        }

        std::string drawn(const char* renderer) {
            LNode node;
            node.type = "custom";
            node.p.Set("renderer", perlin::json::Value(renderer));
            node.w = 200;
            node.h = 24;
            return DumpScene(emitter.Emit(node, 320, 180));
        }

        // Runs the steps and returns how many of them asked for a new HUD.
        int passes(const char* renderer, int steps, const std::function<void(int)>& step) {
            int count = 0;
            uint64_t signature = 0;
            std::string shown;
            for (int i = 0; i < steps; ++i) {
                step(i);
                const std::string now = drawn(renderer);
                if (const uint64_t next = HudSignature(state); next != signature) {
                    signature = next;
                    shown = now;
                    ++count;
                }
                EXPECT_EQ(shown, now) << renderer << " step " << i;
            }
            return count;
        }

        HudState state;
        SceneEmitter emitter;
    };
}

TEST_F(HudSignatureTest, HungerAsksForANewHudOnlyWhenItShakes) {
    state.saturation = 0;
    state.food = 17;
    const int count = passes("hunger_renderer", 1040, [&](int i) {
        state.tick = static_cast<uint64_t>(i);
    });
    EXPECT_GT(count, 20);
    EXPECT_LE(count, 41);
}

TEST_F(HudSignatureTest, HeartsFollowRegenerationBlinkingAndLowHealth) {
    state.regeneration = true;
    EXPECT_LE(passes("heart_renderer", 250,
                     [&](int i) {
                         state.tick = static_cast<uint64_t>(i);
                     }),
              111);
    state.regeneration = false;
    state.healthBlinkUntil = 1020;
    state.displayHealth = 20;
    state.health = 12;
    EXPECT_LE(passes("heart_renderer", 60,
                     [&](int i) {
                         state.tick = 1000 + static_cast<uint64_t>(i);
                     }),
              8);
    state.health = 3.5f;
    passes("heart_renderer", 60, [&](int i) {
        state.tick = 2000 + static_cast<uint64_t>(i);
    });
}

TEST_F(HudSignatureTest, BubblesFollowTheAirThatIsLeft) {
    state.inWater = true;
    EXPECT_LE(passes("bubbles_renderer", 320,
                     [&](int i) {
                         state.air = 300 - i;
                     }),
              22);
}

TEST_F(HudSignatureTest, LocatorBarFollowsWholePixels) {
    state.locatorActive = true;
    state.locator.resize(1);
    const int count = passes("locator_bar", 4000, [&](int i) {
        state.locator[0].angle = static_cast<float>(i) * 0.005f;
        state.locator[0].distance = 100.0f + static_cast<float>(i) * 0.1f;
    });
    EXPECT_GT(count, 25);
    EXPECT_LE(count, 33);
}

TEST_F(HudSignatureTest, TheTimeOfAnEffectIsNotDrawn) {
    state.effects = {{1, 0, 9000, false}, {2, 1, 400, true}};
    EXPECT_EQ(passes("mob_effects_renderer", 200,
                     [&](int i) {
                         state.effects[0].ticks = 9000 - i;
                         state.effects[1].ticks = 400 - i;
                     }),
              1);
}

TEST_F(HudSignatureTest, NativeRedrawsKeepTheServerLayout) {
    state.rawChat = {{"second", 2}, {"first", 1}};
    state.chatLines.emplace_back().text = "second";
    state.armor = 10;
    auto previous = ComputeHudSignatures(state);
    const auto repaint = [&] {
        const auto next = ComputeHudSignatures(state);
        EXPECT_EQ(next.layout, previous.layout);
        EXPECT_NE(next.scene, previous.scene);
        previous = next;
    };
    const auto fullHealth = drawn("heart_renderer");
    state.health = 12;
    repaint();
    EXPECT_NE(drawn("heart_renderer"), fullHealth);
    state.armor = 9;
    repaint();
    state.chatLines.front().alpha = 0.5f;
    repaint();
    state.fpsCounter = 120;
    repaint();
    state.hotbarCooldown[2] = 0.5f;
    repaint();
    state.debug = true;
    state.debugLeft = {"debug"};
    repaint();
}

TEST_F(HudSignatureTest, NewBindingsInvalidateTheLayoutEvenDuringNativeRedraws) {
    auto previous = ComputeHudSignatures(state);
    const auto relayout = [&] {
        ++state.fpsCounter;
        const auto next = ComputeHudSignatures(state);
        EXPECT_NE(next.layout, previous.layout);
        EXPECT_NE(next.scene, previous.scene);
        previous = next;
    };
    state.rawChat = {{"same text", 1}};
    relayout();
    ++state.rawChat.front().id;
    relayout();
    state.rawChat.front().text = "edited";
    relayout();
    state.sidebar.push_back({"level", 2});
    relayout();
    state.armor = 1;
    relayout();
    state.selectedSlot = 2;
    relayout();
    state.hotbar[2].count = 3;
    relayout();
    state.actionBar = "action";
    state.actionBarAlpha = 0.5f;
    relayout();
    const auto scene = HudSignature(state);
    state.actionBarAlpha = 0.501f;
    EXPECT_EQ(HudSignature(state), scene) << "an isolated fade keeps its redraw cadence";
    relayout();
    state.rawChat.clear();
    relayout();
}

TEST(HudChat, FactoryRowsFollowTheirMessageThroughGapsAndWraparound) {
    HudState state;
    constexpr uint64_t wrap = (1u << 30) - 1;
    state.rawChat = {{"latest", wrap + 1}, {"middle", wrap}, {"oldest", wrap - 1}};
    const HudData data(state);
    const auto rows = data.Factory("chat_item_factory");
    ASSERT_EQ(rows.size(), 3u);
    const auto read = [&](int index) {
        perlin::json::Value text;
        return data.CollectionValue("chat_text_grid", index, "#chat_text", text)
                   ? std::string(text.StringOrEmpty())
                   : std::string{};
    };
    EXPECT_EQ(read(rows[0].index), "oldest");
    EXPECT_EQ(read(rows[1].index), "middle");
    EXPECT_EQ(read(rows[2].index), "latest");
    state.rawChat.erase(state.rawChat.begin() + 1);
    state.rawChat.insert(state.rawChat.begin(), HudState::RawChatMessage{"new", wrap + 4});
    EXPECT_EQ(read(0), "new");
    EXPECT_EQ(read(rows[2].index), "latest");
    EXPECT_TRUE(read(rows[1].index).empty());
    EXPECT_EQ(read(rows[0].index), "oldest");
    state.rawChat.clear();
    EXPECT_TRUE(read(rows[0].index).empty());
    EXPECT_TRUE(read(-1).empty());
}
