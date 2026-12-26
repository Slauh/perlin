// Queries found by symbol must answer exactly like queries found by name.
#include "client/systems/actor/Molang.hpp"
#include "client/systems/entity/EntityHost.hpp"

#include "client/systems/resources/ServerBlocks.hpp"

#include <gtest/gtest.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace perlin;
using molang::QueryCode;
using molang::Value;
using entity::Entity;

namespace {

    bool Same(const Value& a, const Value& b) {
        return a.isString == b.isString && a.s == b.s && (a.n == b.n || (std::isnan(a.n) && std::isnan(b.n)));
    }

    struct SlowHost final : molang::Host, entity::QueryContext {
        bool Query(const std::string& name, const molang::Args& args, Value& out) override {
            return entity::EvalEntityQuery(*this, name, args, out);
        }
    };

    template <class H> void Randomize(H& h, Entity& e, std::mt19937& rng) {
        std::uniform_real_distribution<float> f(-400.0f, 400.0f);
        h.e = &e;
        h.dt = f(rng);
        h.partial = f(rng);
        h.limbSwing = f(rng);
        h.walkDistance = f(rng);
        h.limbAmount = f(rng);
        h.groundSpeed = rng() % 3 == 0 ? 0.05f : f(rng);
        h.verticalSpeed = f(rng);
        h.animTime = f(rng);
        h.bodyYaw = f(rng);
        h.headYaw = f(rng);
        h.pitch = f(rng);
        h.life = f(rng);
        h.yawSpeed = f(rng);
        h.timeOfDay = f(rng);
        h.firstPerson = rng() & 1;
        e.onGround = rng() & 1;
        e.health = static_cast<float>(rng() % 3);
        e.flags = rng() & 1 ? ~0ull : 0ull;
    }
}

TEST(MolangQuery, EveryQueryIsReachableByName) {
    const char* names[] = {
#define MOLANG_QUERY(code, name) name,
#include <molang/QueryList.inc>
#undef MOLANG_QUERY
    };
    EXPECT_EQ(molang::ResolveQuery("not_a_query"), QueryCode::Unknown);
    int resolved = 0;
    for (const char* n : names)
        resolved += molang::ResolveQuery(n) != QueryCode::Unknown;
    EXPECT_EQ(resolved, static_cast<int>(QueryCode::Count)) << "every query code is reachable by name";
}

TEST(MolangQuery, ReadsTheEntityState) {
    Entity e;
    entity::EntityHost host;
    host.e = &e;
    host.firstPerson = true;
    host.limbSwing = 3;
    host.walkDistance = 1;
    host.limbAmount = 2;
    host.swingDuration = 0.25f;
    e.flags = entity::flag::Baby | entity::flag::Breathing | entity::flag::ShowBase;
    e.tradeTier = 3;
    e.skinId = 17;
    molang::Scope scope;
    scope.host = &host;
    const auto eval = [&](const char* text) {
        return molang::Expr::Parse(text)->Number(scope);
    };
    EXPECT_EQ(eval("q.skin_id"), 17);
    EXPECT_EQ(eval("q.trade_tier"), 3);
    EXPECT_EQ(eval("q.is_breathing && q.show_bottom"), 1);
    EXPECT_EQ(eval("q.walk_distance"), 1) << "separate travel counters";
    EXPECT_EQ(eval("q.modified_distance_moved"), 3);
    EXPECT_EQ(eval("q.modified_move_speed"), 1.5) << "cap speed before applying baby scale";
    EXPECT_EQ(eval("q.is_first_person"), 0) << "deprecated first person query";
    EXPECT_EQ(eval("q.base_swing_duration"), static_cast<double>(0.3f))
        << "base and modified swing durations in seconds";
    EXPECT_EQ(eval("q.modified_swing_duration"), 0.25);
    e.mainHand = "minecraft:bow";
    e.offHand = "minecraft:shield";
    EXPECT_EQ(eval("q.is_item_name_any('slot.weapon.mainhand', 'minecraft:bow')"), 1)
        << "equipment name without a slot index";
    EXPECT_EQ(eval("q.is_item_name_any('off_hand', 0, 'shield')"), 1) << "offhand with a slot index";
    host.maxUseTicks = 25;
    host.usedTicks = 5;
    EXPECT_EQ(eval("q.item_remaining_use_duration"), 0) << "idle item";
    host.using_ = true;
    EXPECT_EQ(eval("q.is_using_item"), 1) << "local use without an actor metadata update";
    EXPECT_EQ(eval("q.main_hand_item_use_duration"), 20) << "legacy tick counters";
    EXPECT_EQ(eval("q.main_hand_item_max_duration"), 25);
    EXPECT_EQ(eval("q.item_in_use_duration"), 100) << "26.70 elapsed and maximum scaling";
    EXPECT_EQ(eval("q.item_max_use_duration"), 500);
    EXPECT_EQ(eval("q.item_remaining_use_duration"), 1) << "time left in seconds";
    EXPECT_EQ(eval("q.item_remaining_use_duration(10)"), 8) << "normalized time left";
    EXPECT_EQ(eval("q.item_remaining_use_duration('main_hand', 10)"), 8) << "slot and range";
    EXPECT_EQ(eval("q.item_remaining_use_duration('off_hand')"), 0) << "inactive slot";
    host.useOffhand = true;
    EXPECT_EQ(eval("q.item_remaining_use_duration('off_hand')"), 1) << "active offhand";
    EXPECT_EQ(eval("q.item_remaining_use_duration('bad')"), 0) << "unknown slot";
    host.usedTicks = 30;
    EXPECT_EQ(eval("q.item_remaining_use_duration(10)"), 0) << "clamp exhausted item use";
}

TEST(MolangQuery, HorsesLimitTheTurnOfTheNeck) {
    Entity e;
    e.type = "minecraft:horse";
    entity::EntityHost host;
    host.e = &e;
    host.bedrock = true;
    host.bodyYaw = 170;
    host.headYaw = -130;
    molang::Scope scope;
    scope.host = &host;
    const auto eval = [&](const char* text) {
        return molang::Expr::Parse(text)->Number(scope);
    };
    EXPECT_EQ(eval("q.head_y_rotation"), 60);
    EXPECT_EQ(eval("q.head_y_rotation(20)"), 20);
    EXPECT_EQ(eval("q.head_y_rotation(1.5)"), 1.5);
    EXPECT_EQ(eval("q.head_y_rotation(0)"), 0);
    Value value;
    ASSERT_TRUE(host.Query("head_y_rotation", {Value::Num(2)}, value));
    EXPECT_EQ(value.n, 2);
    EXPECT_EQ(eval("q.target_y_rotation"), 60);
    host.headYaw = 110;
    EXPECT_EQ(eval("q.head_y_rotation(20)"), -20);
    e.type = "minecraft:pig";
    EXPECT_EQ(eval("q.head_y_rotation(0)"), 110);
    EXPECT_EQ(eval("q.head_y_rotation(2)"), 0);
    host.java = true;
    EXPECT_EQ(eval("q.head_y_rotation(0)"), -60);
}

TEST(MolangQuery, EquipmentSlotNamesMapToTheirBones) {
    Entity e;
    entity::EntityHost host;
    host.e = &e;
    constexpr std::pair<const char*, const char*> slots[] = {{"main_hand", "rightitem"},
                                                             {"off_hand", "leftitem"},
                                                             {"head", "head"},
                                                             {"offset_mount", "offset_mount"}};
    for (const auto& [slot, bone] : slots) {
        Value value;
        ASSERT_TRUE(host.Query("item_slot_to_bone_name", {Value::Str(slot)}, value));
        EXPECT_TRUE(value.isString);
        EXPECT_EQ(value.s, bone);
    }
}

TEST(MolangQuery, TheServerSaysWhoMoves) {
    Entity e;
    SlowHost host;
    host.e = &e;
    host.groundSpeed = 3;
    host.bedrock = true;
    Value value;
    ASSERT_TRUE(host.Query("is_moving", {}, value));
    EXPECT_EQ(value.n, 0) << "a falling mob does not walk";
    e.flags = entity::flag::Moving;
    ASSERT_TRUE(host.Query("is_moving", {}, value));
    EXPECT_EQ(value.n, 1);
    e.flags = 0;
    host.bedrock = false;
    ASSERT_TRUE(host.Query("is_moving", {}, value));
    EXPECT_EQ(value.n, 1);
}

TEST(MolangQuery, CreepersSwellInTwentyEightTicks) {
    Entity e;
    SlowHost host;
    host.e = &e;
    host.bedrock = true;
    Value value;
    for (int tick = 0; tick <= 30; ++tick) {
        host.swellAmount = static_cast<float>(tick) / 30.0f;
        ASSERT_TRUE(host.Query("swell_amount", {}, value));
        EXPECT_NEAR(value.n, tick / 28.0, 1e-6);
    }
    host.bedrock = false;
    host.swellAmount = 1.0f;
    ASSERT_TRUE(host.Query("swell_amount", {}, value));
    EXPECT_EQ(value.n, 1.0);
}

TEST(MolangQuery, SymbolsAnswerLikeNames) {
    std::mt19937 rng(42);
    const char* names[] = {"anim_time",
                           "life_time",
                           "is_alive",
                           "is_moving",
                           "is_first_person",
                           "head_y_rotation",
                           "is_baby",
                           "is_laying_down",
                           "target_x_rotation",
                           "wing_flap_position",
                           "variant",
                           "position",
                           "in_range",
                           "get_equipped_item_name",
                           "owner_identifier",
                           "kinetic_weapon_delay",
                           "not_a_query",
                           "kinetic_weapon_unknown",
                           "modified_distance_moved",
                           "walk_distance",
                           "modified_move_speed",
                           "ground_speed",
                           "vertical_speed",
                           "delta_time",
                           "average_frame_time",
                           "maximum_frame_time",
                           "minimum_frame_time",
                           "frame_alpha",
                           "yaw_speed",
                           "time_of_day",
                           "is_on_ground",
                           "head_x_rotation",
                           "body_x_rotation",
                           "body_y_rotation"};
    const std::vector<double> numbers[] = {{}, {1.0}, {20.0}, {2.0, 1.0, 3.0}};
    for (int trial = 0; trial < 500; trial++) {
        Entity e;
        entity::EntityHost host;
        Randomize(host, e, rng);
        host.classic = trial % 4 == 0;
        e.mainHand = trial % 2 ? "minecraft:iron_spear" : "minecraft:bow";
        for (const char* n : names) {
            for (const auto& list : numbers) {
                SCOPED_TRACE(std::string(n) + " with " + std::to_string(list.size()) + " arguments");
                molang::Args args;
                for (const double number : list)
                    args.push_back(Value::Num(number));
                const molang::Symbol id = molang::Intern(n);
                const QueryCode code = molang::ResolveQuery(n);
                Value named, symbol;
                const bool known = host.Query(n, args, named);
                ASSERT_EQ(host.QueryById(id, code, args, symbol), known);
                ASSERT_TRUE(Same(named, symbol));
                double number = 0;
                const auto status = host.QueryNumber(id, code, list, number);
                ASSERT_EQ(status, !known           ? molang::Host::Status::Missing
                                  : named.isString ? molang::Host::Status::Other
                                                   : molang::Host::Status::Number);
                if (status == molang::Host::Status::Number)
                    ASSERT_TRUE(Same(named, Value::Num(number)));
            }
        }
    }
}

TEST(MolangQuery, ExpressionsMatchTheStringPath) {
    // Whole-expression equivalence through the evaluator.
    const char* exprs[] = {
        "math.sin(query.anim_time * 180) * 30 + query.modified_distance_moved",
        "query.is_moving ? math.cos(query.walk_distance * 38.17) * 80 * query.modified_move_speed : 0",
        "variable.x = query.ground_speed; return variable.x * 2 + query.head_y_rotation;",
        "query.is_on_ground && query.is_alive ? query.body_y_rotation : -query.head_x_rotation",
        "math.clamp(query.vertical_speed, -1, 1) + query.time_of_day + query.yaw_speed + query.frame_alpha",
        "query.life_time - query.delta_time + (query.is_first_person ? 1 : 0) + query.is_baby",
    };
    for (const char* text : exprs) {
        const auto expr = molang::Expr::Parse(text);
        EXPECT_TRUE(expr->Ok()) << "expression parses";
        for (int trial = 0; trial < 500; trial++) {
            Entity e;
            SlowHost slow;
            entity::EntityHost fast;
            std::mt19937 a(static_cast<uint32_t>(trial)), b(static_cast<uint32_t>(trial));
            Randomize(slow, e, a);
            Entity e2 = e;
            Randomize(fast, e2, b);
            molang::Scope ss, fs;
            ss.host = &slow;
            fs.host = &fast;
            ASSERT_TRUE(Same(expr->Eval(ss), expr->Eval(fs))) << text;
            ASSERT_EQ(expr->Number(ss), expr->Number(fs)) << text;
        }
    }
}

// Direct flag reads from the Bedrock 26.51 client registration callbacks.
// Try every single-bit input to catch collisions and low/high word mixups.
TEST(MolangQuery, ClientFlagBindings) {
    constexpr std::pair<const char*, unsigned> bindings[] = {
        {"blocking", 72},
        {"can_climb", 19},
        {"can_damage_nearby_mobs", 56},
        {"can_dash", 46},
        {"can_fly", 21},
        {"can_power_jump", 45},
        {"can_swim", 20},
        {"can_walk", 22},
        {"facing_target_to_range_attack", 88},
        {"has_collision", 48},
        {"has_dash_cooldown", 108},
        {"has_gravity", 49},
        {"is_admiring", 94},
        {"is_angry", 25},
        {"is_avoiding_block", 87},
        {"is_avoiding_mobs", 86},
        {"is_baby", 11},
        {"is_breathing", 35},
        {"is_bribed", 58},
        {"is_casting", 42},
        {"is_celebrating", 93},
        {"is_celebrating_special", 95},
        {"is_charged", 27},
        {"is_charging", 43},
        {"is_chested", 36},
        {"is_crawling", 114},
        {"is_critical", 13},
        {"is_croaking", 101},
        {"is_dancing", 51},
        {"is_delayed_attacking", 85},
        {"is_digging", 106},
        {"is_eating", 63},
        {"is_eating_mob", 102},
        {"is_elder", 33},
        {"is_emerging", 104},
        {"is_emoting", 92},
        {"is_enchanted", 52},
        {"is_feeling_happy", 116},
        {"is_fire_immune", 50},
        {"is_gliding", 32},
        {"is_idling", 41},
        {"is_ignited", 10},
        {"is_illager_captain", 82},
        {"is_in_love", 7},
        {"is_in_ui", 90},
        {"is_interested", 26},
        {"is_invisible", 5},
        {"is_jump_goal_jumping", 103},
        {"is_laying_down", 64},
        {"is_laying_egg", 60},
        {"is_leashed", 30},
        {"is_lingering", 47},
        {"is_moving", 34},
        {"is_orphaned", 29},
        {"is_playing_dead", 98},
        {"is_powered", 9},
        {"is_pregnant", 59},
        {"is_ram_attacking", 97},
        {"is_resting", 23},
        {"is_rising", 116},
        {"is_roaring", 84},
        {"is_rolling", 67},
        {"is_saddled", 8},
        {"is_scared", 68},
        {"is_scenting", 115},
        {"is_searching", 113},
        {"is_shaking", 40},
        {"is_sheared", 31},
        {"is_silent", 17},
        {"is_sitting", 24},
        {"is_sleeping", 76},
        {"is_sneaking", 1},
        {"is_sneezing", 65},
        {"is_sniffing", 105},
        {"is_sonic_boom", 107},
        {"is_sprinting", 3},
        {"is_stackable", 37},
        {"is_stalking", 91},
        {"is_standing", 39},
        {"is_stunned", 83},
        {"is_swimming", 57},
        {"is_tamed", 28},
        {"is_transforming", 55},
        {"is_using_item", 4},
        {"is_wall_climbing", 18},
        {"out_of_control", 96},
        {"show_bottom", 38},
        {"timer_flag_1", 115},
        {"timer_flag_2", 116},
        {"timer_flag_3", 117},
    };
    Entity actor;
    entity::EntityHost host;
    host.bedrock = true;
    host.e = &actor;
    molang::Scope scope;
    scope.host = &host;
    for (const auto& [name, bit] : bindings) {
        auto expr = molang::Expr::Parse(std::string("q.") + name);
        ASSERT_TRUE(expr->Ok()) << name;
        for (unsigned i = 0; i < 128; ++i) {
            actor.flags = i < 64 ? 1ull << i : 0;
            actor.flagsExtended = i >= 64 ? 1ull << (i - 64) : 0;
            EXPECT_EQ(expr->Number(scope), i == bit ? 1.0 : 0.0) << name << " input " << i;
        }
    }
}

TEST(MolangQuery, KnowsTheTagsOfHeldItems) {
    Entity e;
    e.isPlayer = true;
    entity::EntityHost host;
    host.e = &e;
    molang::Scope scope;
    scope.host = &host;
    const auto holds = [&](const char* item, const char* tags) {
        e.mainHand = item;
        return molang::Expr::Parse(std::string("q.equipped_item_any_tag('slot.weapon.mainhand', ") + tags +
                                   ")")
                   ->Number(scope) != 0;
    };
    EXPECT_TRUE(holds("minecraft:diamond_sword", "'minecraft:is_sword'"));
    EXPECT_TRUE(holds("minecraft:iron_axe", "'minecraft:is_sword', 'minecraft:is_axe'"));
    EXPECT_TRUE(holds("minecraft:iron_axe", "'minecraft:is_tool'"));
    EXPECT_FALSE(holds("minecraft:diamond_sword", "'minecraft:is_axe'"));
    EXPECT_FALSE(holds("minecraft:stone", "'minecraft:is_sword', 'minecraft:is_tool'"));
    EXPECT_FALSE(holds("", "'minecraft:is_sword'"));
    EXPECT_FALSE(holds("test:tagged_sword", "'test:swings'"));
    ServerBlocks::Instance().SetItem(
        {.name = "test:tagged_sword", .tags = {"minecraft:is_sword", "test:swings"}});
    EXPECT_TRUE(holds("test:tagged_sword", "'test:swings'"));
    EXPECT_TRUE(holds("test:tagged_sword", "'minecraft:is_sword'"));
    EXPECT_FALSE(holds("test:tagged_sword", "'minecraft:is_axe'"));
    ServerBlocks::Instance().ClearItems();
}
