#include "client/features/mods/PacketRules.hpp"

#include <gtest/gtest.h>

namespace perlin {
    using mods::PacketRules;
    using Action = abi::PacketRuleAction;
    using namespace std::chrono_literals;

    namespace {
        const PacketRules::Clock::time_point kStart{1h};

        abi::PacketRule Rule(const char* id, Action action, std::vector<uint32_t> packets = {}) {
            abi::PacketRule rule;
            rule.id = id;
            rule.action = action;
            rule.packets = std::move(packets);
            return rule;
        }

        PacketRules::Packet Out(uint32_t id, std::vector<uint8_t> body = {}) {
            return {id, true, std::move(body)};
        }
    }

    TEST(PacketRules, LeavesOtherPacketsAlone) {
        PacketRules rules;
        ASSERT_TRUE(rules.Set("p", Rule("drop", Action::Drop, {7}), kStart));
        EXPECT_FALSE(rules.Apply(Out(8), kStart));
        EXPECT_FALSE(rules.Apply({7, false, {}}, kStart));
        const auto dropped = rules.Apply(Out(7), kStart);
        ASSERT_TRUE(dropped);
        EXPECT_TRUE(dropped->empty());
    }

    TEST(PacketRules, PatchesAndCopiesWhatMatches) {
        PacketRules rules;
        auto patch = Rule("patch", Action::Patch);
        patch.matches = {{.offset = 0, .value = {0x10}, .mask = {0xF0}}};
        patch.patches = {{.offset = 1, .remove = 1, .insert = {9, 9}},
                         {.offset = -1, .remove = 1, .insert = {5}}};
        ASSERT_TRUE(rules.Set("p", patch, kStart));
        auto twice = Rule("twice", Action::Duplicate);
        twice.copies = 1;
        twice.order = 1;
        ASSERT_TRUE(rules.Set("p", twice, kStart));
        const auto out = rules.Apply(Out(1, {0x1A, 2, 3}), kStart);
        ASSERT_TRUE(out);
        ASSERT_EQ(out->size(), 2u);
        EXPECT_EQ(out->at(0).body, (std::vector<uint8_t>{0x1A, 9, 9, 5}));
        EXPECT_EQ(out->at(1).body, out->at(0).body);
        EXPECT_EQ(rules.Apply(Out(1, {0x2A, 2, 3}), kStart)->at(0).body, (std::vector<uint8_t>{0x2A, 2, 3}));
    }

    TEST(PacketRules, DelayKeepsTheOrder) {
        PacketRules rules;
        auto delay = Rule("delay", Action::Delay);
        delay.delayMs = 100;
        ASSERT_TRUE(rules.Set("p", delay, kStart));
        rules.Apply(Out(1), kStart);
        delay.delayMs = 10;
        ASSERT_TRUE(rules.Set("p", delay, kStart));
        rules.Apply(Out(2), kStart + 1ms);
        EXPECT_TRUE(rules.Due(kStart + 50ms).empty());
        const auto due = rules.Due(kStart + 100ms);
        ASSERT_EQ(due.size(), 2u);
        EXPECT_EQ(due[0].id, 1u);
        EXPECT_EQ(due[1].id, 2u);
    }

    TEST(PacketRules, HeldPacketsBelongToTheirPlugin) {
        PacketRules rules;
        ASSERT_TRUE(rules.Set("p", Rule("hold", Action::Hold), kStart));
        for (uint32_t id = 1; id <= 3; ++id)
            rules.Apply(Out(id, {1}), kStart);
        EXPECT_TRUE(rules.List("other", {}, 0, kStart).empty());
        const auto held = rules.List("p", {}, 0, kStart);
        ASSERT_EQ(held.size(), 3u);
        EXPECT_FALSE(rules.Take("other", held[1].token));
        ASSERT_TRUE(rules.Replace("p", held[1].token, 9, {1, 2, 3}));
        EXPECT_EQ(rules.States("p").at(0).queuedBytes, 5u);
        EXPECT_EQ(rules.Take("p", held[1].token)->id, 9u);
        const auto rest = rules.Remove("p", "hold");
        ASSERT_EQ(rest.size(), 2u);
        EXPECT_EQ(rest[1].id, 3u);
        EXPECT_TRUE(rules.Empty());
    }

    TEST(PacketRules, EndedRulesLetGo) {
        PacketRules rules;
        auto hold = Rule("hold", Action::Hold);
        hold.ticks = 2;
        ASSERT_TRUE(rules.Set("p", hold, kStart));
        rules.Apply(Out(1), kStart);
        EXPECT_EQ(rules.Due(kStart + 100ms).size(), 1u);
        EXPECT_TRUE(rules.Empty());
        auto once = Rule("once", Action::Drop);
        once.limit = 1;
        ASSERT_TRUE(rules.Set("p", once, kStart));
        EXPECT_TRUE(rules.Apply(Out(1), kStart));
        EXPECT_FALSE(rules.Apply(Out(1), kStart));
        EXPECT_EQ(rules.TakeHits().size(), 1u);
        EXPECT_TRUE(rules.TakeHits().empty());
    }

    TEST(PacketRules, FullQueueLetsPacketsPass) {
        PacketRules rules;
        ASSERT_TRUE(rules.Set("p", Rule("hold", Action::Hold), kStart));
        for (size_t i = 0; i < PacketRules::kMaxHeld; ++i)
            ASSERT_TRUE(rules.Apply(Out(1), kStart));
        EXPECT_FALSE(rules.Apply(Out(1), kStart));
        rules.DropHeld();
        EXPECT_TRUE(rules.Apply(Out(1), kStart));
    }

    TEST(PacketRules, RefusesBadRules) {
        PacketRules rules;
        EXPECT_FALSE(rules.Set("p", Rule("", Action::Drop), kStart));
        EXPECT_FALSE(rules.Set("p", Rule("id", Action::Drop, {1024}), kStart));
        auto mask = Rule("mask", Action::Drop);
        mask.matches = {{.offset = 0, .value = {1, 2}, .mask = {1}}};
        EXPECT_FALSE(rules.Set("p", mask, kStart));
        for (int i = 0; i < 64; ++i)
            ASSERT_TRUE(rules.Set("p", Rule(std::to_string(i).c_str(), Action::Pass), kStart));
        EXPECT_FALSE(rules.Set("p", Rule("more", Action::Pass), kStart));
    }
}
