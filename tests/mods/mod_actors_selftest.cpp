#include "client/features/mods/ModActorRules.hpp"
#include "client/features/mods/ModBlockShapes.hpp"
#include "client/features/mods/ModMovementRules.hpp"
#include "client/systems/entity/ActorOutline.hpp"
#include "client/systems/mods/ActorWatch.hpp"
#include "client/systems/player/component/bedrock/MovingPlayer.hpp"
#include "client/systems/player/component/bedrock/Simulated.hpp"
#include "client/systems/player/component/bedrock/WasFlying.hpp"
#include "client/systems/player/component/shared/Flying.hpp"
#include "client/systems/player/component/shared/Sprinting.hpp"

#include <cmath>
#include <gtest/gtest.h>
#include <limits>

namespace {
    using namespace perlin;
    using namespace std::chrono_literals;
    using movement::MoveRule;

    // Flat stone up to a height of 64.
    struct Plain final : physics::World {
        int stairFrom = INT32_MAX; // one block higher from here on to the south
        physics::BlockShape Query(int, int y, int z) const override {
            physics::BlockShape shape;
            if (y < 64 + (z >= stairFrom ? 1 : 0)) {
                shape.boxes = {{0, 0, 0, 1, 1, 1}};
                shape.isAir = false;
            }
            return shape;
        }
    };

    struct Walker {
        entt::registry actors;
        entt::entity player = movement::spawn(actors, movement::MovingPlayer{});
        Plain world;
        movement::MoveValues game;

        Walker() {
            auto& state = actors.get<physics::State>(player);
            state.y = 64;
            state.onGround = true;
            actors.emplace_or_replace<movement::Simulated>(player);
            game = movement::readMoves(actors, player);
        }
        std::vector<physics::State> Walk(const movement::MoveTune& tune, movement::MoveKeys keys,
                                         size_t steps = 20) {
            movement::tuneMoves(actors, player, game, tune);
            return movement::foresee(actors, player, world, keys, 0.0f, steps, movement::tuned(game, tune));
        }
    };

    bool SamePath(const std::vector<physics::State>& a, const std::vector<physics::State>& b) {
        return std::ranges::equal(a, b, [](const physics::State& x, const physics::State& y) {
            return x.x == y.x && x.y == y.y && x.z == y.z && x.vx == y.vx && x.vy == y.vy && x.vz == y.vz &&
                   x.onGround == y.onGround;
        });
    }

    TEST(ModMovementRules, JavaNeverReachesABedrockConnection) {
        const movement::MoveKeys keys{.forward = 1, .jump = true, .sprint = true};
        auto rules = mods::ToRules(movement::kUsualMoves, false);
        rules.gravity = 0.05f;
        auto asksForJava = rules;
        asksForJava.java = true;

        const auto plain = mods::TuneFor(rules, movement::kUsualMoves, false);
        const auto java = mods::TuneFor(asksForJava, movement::kUsualMoves, false);
        ASSERT_TRUE(plain && java);
        EXPECT_EQ(*plain, *java) << "the wish for Java changes nothing";
        EXPECT_TRUE(SamePath(Walker().Walk(*plain, keys), Walker().Walk(*java, keys)));

        // Asking for nothing but Java leaves the Bedrock step as it is.
        auto onlyJava = mods::ToRules(movement::kUsualMoves, false);
        onlyJava.java = true;
        const auto nothing = mods::TuneFor(onlyJava, movement::kUsualMoves, false);
        ASSERT_TRUE(nothing);
        EXPECT_FALSE(movement::changes(*nothing));
        EXPECT_TRUE(SamePath(Walker().Walk(*nothing, keys), Walker().Walk({}, keys)));

        // The answer names the edition of the connection, not the wish.
        EXPECT_FALSE(mods::ToRules(movement::tuned(movement::kUsualMoves, *java), false).java);
        EXPECT_TRUE(mods::ToRules(movement::kUsualMoves, true).java);
        // And a Java connection gets no Bedrock numbers either.
        EXPECT_FALSE(mods::TuneFor(rules, movement::kUsualMoves, true));
    }

    TEST(ModMovementRules, EveryNumberChangesItsPartOfTheStep) {
        const auto with = [](MoveRule rule, float value) {
            movement::MoveTune tune;
            tune[rule] = value;
            return tune;
        };
        const movement::MoveKeys walk{.forward = 1}, sprint{.forward = 1, .sprint = true}, jump{.jump = true},
            sneak{.forward = 1, .sneak = true}, leap{.forward = 1, .jump = true};
        const auto distance = [](const std::vector<physics::State>& path) {
            return std::hypot(path.back().x, path.back().z);
        };
        const auto top = [](const std::vector<physics::State>& path) {
            return std::ranges::max(path, {}, &physics::State::y).y;
        };
        const double walked = distance(Walker().Walk({}, walk));
        const double jumped = top(Walker().Walk({}, jump));
        EXPECT_NEAR(walked, 20 * 0.2158, 0.35);
        EXPECT_NEAR(jumped, 65.25, 0.01);
        EXPECT_GT(distance(Walker().Walk(with(MoveRule::WalkSpeed, 0.2f), walk)), walked * 1.8);
        EXPECT_GT(top(Walker().Walk(with(MoveRule::JumpVelocity, 0.6f), jump)), jumped + 0.8);
        EXPECT_GT(top(Walker().Walk(with(MoveRule::Gravity, 0.04f), jump)), jumped + 0.8);
        EXPECT_GT(distance(Walker().Walk(with(MoveRule::AirControl, 0.1f), leap)),
                  distance(Walker().Walk({}, leap)) + 0.5);
        EXPECT_GT(distance(Walker().Walk(with(MoveRule::SprintFactor, 2.0f), sprint)),
                  distance(Walker().Walk({}, sprint)) + 0.5);
        EXPECT_NEAR(distance(Walker().Walk(with(MoveRule::SneakFactor, 1.0f), sneak)), walked, 0.01);
        EXPECT_NE(distance(Walker().Walk(with(MoveRule::Slipperiness, 0.98f), walk)), walked);
    }

    TEST(ModMovementRules, FlySpeedAndStepHeight) {
        movement::MoveTune fast, high;
        fast[MoveRule::FlySpeed] = 0.2f;
        high[MoveRule::StepHeight] = 1.1f;
        const auto flown = [](const movement::MoveTune& tune) {
            Walker walker;
            walker.actors.get<physics::State>(walker.player).onGround = false;
            walker.actors.emplace<movement::Flying>(walker.player);
            walker.actors.emplace<movement::WasFlying>(walker.player);
            return walker.Walk(tune, {.forward = 1}).back().z;
        };
        EXPECT_GT(flown({}), 0);
        EXPECT_GT(flown(fast), flown({}) * 3);
        const auto climbed = [](const movement::MoveTune& tune) {
            Walker walker;
            walker.world.stairFrom = 2;
            return walker.Walk(tune, {.forward = 1}).back().y;
        };
        EXPECT_EQ(climbed({}), 64) << "a full block stops a walk";
        EXPECT_EQ(climbed(high), 65);
    }

    TEST(ModMovementRules, OnlyChangedNumbersAreKept) {
        auto game = movement::kUsualMoves;
        game[MoveRule::WalkSpeed] = 0.13f;
        auto rules = mods::ToRules(game, false);
        rules.stepHeight = 1.0f;
        const auto tune = mods::TuneFor(rules, game, false);
        ASSERT_TRUE(tune);
        EXPECT_EQ((*tune)[MoveRule::StepHeight], 1.0f);
        EXPECT_FALSE((*tune)[MoveRule::WalkSpeed]) << "a speed effect that ends must still end";
    }

    TEST(ModMovementRules, RefusesBadNumbers) {
        auto rules = mods::ToRules(movement::kUsualMoves, false);
        EXPECT_TRUE(mods::GoodRules(rules));
        rules.gravity = std::numeric_limits<float>::quiet_NaN();
        EXPECT_FALSE(mods::GoodRules(rules));
        rules = mods::ToRules(movement::kUsualMoves, false);
        rules.walkSpeed = std::numeric_limits<float>::infinity();
        EXPECT_FALSE(mods::GoodRules(rules));
        rules.walkSpeed = -1;
        EXPECT_FALSE(mods::GoodRules(rules));
    }

    TEST(ModMovementPredict, LeavesThePlayerWhereItIs) {
        Walker walker;
        const auto path = walker.Walk({}, {.forward = 1, .jump = true}, 30);
        ASSERT_EQ(path.size(), 30u);
        EXPECT_FALSE(path[2].onGround);
        const auto& state = walker.actors.get<physics::State>(walker.player);
        EXPECT_EQ(state.x, 0);
        EXPECT_EQ(state.y, 64);
        EXPECT_EQ(state.z, 0);
        EXPECT_GT(path.back().z, 2) << "a yaw of zero looks to the south";
    }

    TEST(ModTrajectory, KnowsWhatIsThrown) {
        EXPECT_FALSE(mods::LaunchOf("minecraft:stone", 1, false));
        EXPECT_FALSE(mods::LaunchOf("bow", 0.05f, false)) << "a bow that is hardly pulled does not shoot";
        EXPECT_FLOAT_EQ(mods::LaunchOf("minecraft:bow", 1, false)->power, 3.0f);
        EXPECT_LT(mods::LaunchOf("bow", 0.5f, false)->power, 1.5f);
        EXPECT_EQ(mods::LaunchOf("ender_pearl", 0, false)->type, "minecraft:ender_pearl");
    }

    TEST(ModActorLease, EndsAfterItsTicks) {
        const auto now = std::chrono::steady_clock::now();
        EXPECT_FALSE(mods::LeaseEnd(now, -1));
        EXPECT_EQ(mods::LeaseEnd(now, 0), std::chrono::steady_clock::time_point::max());
        EXPECT_EQ(mods::LeaseEnd(now, 20), now + 1s);
    }

    TEST(ModActorValues, BelongToTheirPlugin) {
        const auto now = std::chrono::steady_clock::now();
        const auto forever = std::chrono::steady_clock::time_point::max();
        mods::OwnedValues<int, int> values;
        values.Set("a", 1, 10, forever);
        values.Set("b", 1, 20, now + 1s);
        EXPECT_EQ(*values.Find(1), 20) << "the last one counts";
        EXPECT_EQ(values.FindEntry(1)->plugin, "b");
        const auto before = values.Serial();
        values.Expire(now);
        EXPECT_EQ(values.Serial(), before);
        values.Expire(now + 1s);
        EXPECT_EQ(*values.Find(1), 10) << "the other plugin shows again";
        EXPECT_FALSE(values.Erase("b", 1));
        values.Drop("a");
        EXPECT_EQ(values.Find(1), nullptr);
        EXPECT_TRUE(values.Empty());
    }

    TEST(ModActorArmor, HidesTheChosenSlots) {
        entity::Entity actor;
        actor.armor[0] = "minecraft:iron_helmet";
        actor.armor[1] = "minecraft:elytra";
        actor.mainHand = "minecraft:stick";
        actor.offHand = "minecraft:shield";
        auto shown = actor;
        mods::HideEquipment(shown, 1u << mods::kChestSlot);
        EXPECT_EQ(shown.armor[1], "minecraft:elytra") << "wings have a slot of their own";
        mods::HideEquipment(shown, 1u << mods::kElytraSlot | 1u << mods::kOffHandSlot);
        EXPECT_TRUE(shown.armor[1].empty());
        EXPECT_TRUE(shown.offHand.empty());
        EXPECT_EQ(shown.armor[0], "minecraft:iron_helmet");
        EXPECT_EQ(shown.mainHand, "minecraft:stick");
    }

    TEST(ModActorNames, FindItemsByTag) {
        EXPECT_TRUE(mods::NamedByTag("minecraft:iron_sword", "#swords"));
        EXPECT_TRUE(mods::NamedByTag("minecraft:iron_sword", "#minecraft:is_sword"));
        EXPECT_TRUE(mods::NamedByTag("minecraft:leather_boots", "#boots"));
        EXPECT_TRUE(mods::NamedByTag("minecraft:bow", "bow"));
        EXPECT_FALSE(mods::NamedByTag("minecraft:crossbow", "#bows"));
        EXPECT_FALSE(mods::NamedByTag("minecraft:iron_sword", "#"));
    }

    TEST(ModActorPlace, FacesTheWayOfAPlayer) {
        const auto close = [](glm::vec3 a, glm::vec3 b) {
            return glm::distance(a, b) < 1e-5f;
        };
        EXPECT_TRUE(close(mods::Facing(0, 0)[2], {0, 0, 1}));
        EXPECT_TRUE(close(mods::Facing(90, 0)[2], {-1, 0, 0}));
        EXPECT_TRUE(close(mods::Facing(0, 90)[2], {0, -1, 0}));
        const auto doll = mods::PlaceDoll(10, 20, 100, 200, 1, 0.6f, 1.8f);
        EXPECT_FLOAT_EQ(doll.centerX, 60);
        EXPECT_LE(doll.feetY, 220);
        EXPECT_GE(doll.feetY - 1.8f * doll.pixelsPerBlock, 20);
    }

    TEST(ModActorSkin, CutsOutTheFace) {
        std::vector<uint8_t> skin(64 * 64 * 4, 0);
        const auto paint = [&](int x, int y, uint8_t red) {
            uint8_t* at = skin.data() + (y * 64 + x) * 4;
            at[0] = red;
            at[3] = 255;
        };
        paint(8, 8, 100);
        paint(9, 8, 100);
        paint(41, 8, 200);
        const auto bare = mods::SkinFace(skin, 64, 64, false), hat = mods::SkinFace(skin, 64, 64, true);
        ASSERT_EQ(bare.width, 8);
        EXPECT_EQ(bare.rgba[4], 100);
        EXPECT_EQ(hat.rgba[0], 100);
        EXPECT_EQ(hat.rgba[4], 200);
        EXPECT_TRUE(mods::SkinFace(skin, 128, 128, false).rgba.empty()) << "too few pixels";
    }

    TEST(ModActorEffects, NoticesARenewedEffect) {
        struct Effect {
            int amplifier, ticks;
        };
        EXPECT_FALSE(mods::EffectRenewed(Effect{0, 100}, Effect{0, 99}));
        EXPECT_FALSE(mods::EffectRenewed(Effect{0, 100}, Effect{0, 101}));
        EXPECT_TRUE(mods::EffectRenewed(Effect{0, 100}, Effect{0, 200}));
        EXPECT_TRUE(mods::EffectRenewed(Effect{0, 100}, Effect{1, 90}));
    }

    TEST(ModActorList, NamesWhoLeftAndWhoJoined) {
        using mods::ListChange;
        EXPECT_TRUE(mods::ListChanges({{"a", "Ann"}}, {{"a", "Ann"}}).empty());
        EXPECT_EQ(mods::ListChanges({{"a", "Ann"}, {"b", "Ben"}}, {{"b", "Ben"}, {"c", "Cem"}}),
                  (std::vector<ListChange>{{"a", "Ann", false}, {"c", "Cem", true}}));
    }

    TEST(ModActorOutline, SurroundsTheShape) {
        entity::ActorOutline outline;
        EXPECT_TRUE(outline.Trace(0.01f, 0.03f).empty());
        outline.Add({glm::vec2{0, 0}, {1, 0}, {1, 1}, {0, 1}});
        outline.Add({glm::vec2{1, 0}, {2, 0}, {2, 1}, {1, 1}});
        const auto covers = [&](float x, float y) {
            return std::ranges::any_of(outline.Trace(0.01f, 0.03f), [&](const auto& run) {
                return x >= run.x0 && x <= run.x1 && y >= run.y0 && y <= run.y1;
            });
        };
        EXPECT_TRUE(covers(-0.015f, 0.5f));
        EXPECT_TRUE(covers(0.5f, 1.015f));
        EXPECT_FALSE(covers(1.0f, 0.5f)) << "no line where two parts touch";
        EXPECT_FALSE(covers(-0.06f, 0.5f)) << "wider than asked";
    }

    TEST(ModBlocks, KnowTheSidesOfACell) {
        const std::array<glm::vec3, 4> top{glm::vec3{0, 1, 0}, {1, 1, 0}, {1, 1, 1}, {0, 1, 1}};
        EXPECT_EQ(mods::FullSide(top), 3);
        auto half = top;
        half[2].z = half[3].z = 0.5f;
        EXPECT_EQ(mods::FullSide(half), -1) << "a slab hides nothing";
        auto inside = top;
        for (auto& corner : inside)
            corner.y = 0.5f;
        EXPECT_EQ(mods::FullSide(inside), -1);
    }

    TEST(ModBlocks, BoxStaysInItsBounds) {
        std::vector<UiVertex> edges, sides;
        mods::AddBoxEdges(edges, {0, 0, 0}, {1, 0.5f, 1}, 0.03f, 0xFF112233);
        mods::AddBoxSides(sides, {0, 0, 0}, {1, 0.5f, 1}, mods::FadedColour(0xFF112233, 0.5f));
        EXPECT_EQ(edges.size(), 6u * 4 * 6);
        EXPECT_EQ(sides.size(), 6u * 6);
        for (const auto& v : edges) {
            EXPECT_TRUE(v.x >= 0 && v.x <= 1 && v.y >= 0 && v.y <= 0.5f && v.z >= 0 && v.z <= 1);
        }
        EXPECT_EQ(mods::FadedColour(0xFF112233, 0.5f), 0x7F112233u);
        EXPECT_EQ(mods::ShadedColour(0x80FF8000, 0.5f), 0x807F4000u);
    }

    TEST(ActorWatch, AsksAboutAHitOnce) {
        auto& watch = mods::ActorWatch::Get();
        int asked = 0;
        mods::ActorWatch::Hit seen;
        EXPECT_FALSE(watch.HidesHurt(7)) << "nobody listens";
        watch.AskAboutHurt([&](const mods::ActorWatch::Hit& hit) {
            ++asked;
            seen = hit;
            EXPECT_FALSE(watch.HidesHurt(8)) << "a hit inside the question asks nobody";
            return true;
        });
        watch.Attacked({.actor = 7, .critical = true});
        EXPECT_TRUE(watch.HidesHurt(7));
        EXPECT_TRUE(seen.own && seen.critical);
        EXPECT_TRUE(watch.HidesHurt(9));
        EXPECT_FALSE(seen.own);
        EXPECT_EQ(asked, 2);
        watch.WithoutAsking([&] {
            EXPECT_FALSE(watch.HidesHurt(7));
        });
        EXPECT_EQ(asked, 2);
        watch.AskAboutHurt({});
        watch.Forget();
    }

    TEST(ActorWatch, KeepsNotesOnlyForListeners) {
        auto& watch = mods::ActorWatch::Get();
        namespace note = mods::note;
        watch.Add(note::Totem{1});
        EXPECT_TRUE(watch.Take().empty());
        watch.Want<note::Totem>(true);
        watch.Add(note::Totem{2});
        watch.Add(note::Knockback{});
        EXPECT_EQ(watch.Take().size(), 1u);
        watch.Want<note::Totem>(false);
        watch.RecordMoves(true);
        for (size_t i = 0; i < mods::ActorWatch::kPastKept + 5; ++i)
            watch.Moved(3, {double(i), 0, 0}, 0, true);
        ASSERT_NE(watch.PastOf(3), nullptr);
        EXPECT_EQ(watch.PastOf(3)->size(), mods::ActorWatch::kPastKept);
        EXPECT_GT(watch.PastOf(3)->front().pos.x, watch.PastOf(3)->back().pos.x);
        watch.RecordMoves(false);
        EXPECT_EQ(watch.PastOf(3), nullptr);
    }
}
