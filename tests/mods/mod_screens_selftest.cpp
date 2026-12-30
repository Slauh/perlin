#include "client/features/mods/ItemDetailRules.hpp"
#include "client/features/mods/SlotMoves.hpp"
#include "client/systems/multiplayer/session/ActorItems.hpp"
#include "client/systems/multiplayer/session/LockedInventory.hpp"
#include "client/ui/ScreenPlace.hpp"
#include "client/ui/UiPatches.hpp"
#include "util/Nbt.hpp"
#include "world/item/Items.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace perlin {
    namespace {
        nbt::Value Stack(const char* key, const char* name, int slot, int count) {
            auto v = nbt::Value::Make(nbt::Compound);
            v.SetString(key, name);
            v.SetByte("Slot", static_cast<int8_t>(slot));
            v.SetByte("Count", static_cast<int8_t>(count));
            return v;
        }

        // A writer for the tags of Java, only for what the tests need.
        struct JavaTag {
            std::vector<uint8_t> bytes{10, 0, 0};
            void Name(uint8_t type, std::string_view name) {
                bytes.push_back(type);
                Text(name);
            }
            void Text(std::string_view text) {
                bytes.push_back(static_cast<uint8_t>(text.size() >> 8));
                bytes.push_back(static_cast<uint8_t>(text.size()));
                bytes.insert(bytes.end(), text.begin(), text.end());
            }
            void Int(std::string_view name, uint32_t value) {
                Name(3, name);
                for (int shift = 24; shift >= 0; shift -= 8)
                    bytes.push_back(static_cast<uint8_t>(value >> shift));
            }
        };

        abi::ItemDetails Details(const nbt::Value& tag) {
            std::vector<uint8_t> raw;
            nbt::Write(tag, nbt::Encoding::LittleEndian, raw);
            const auto network = mods::NetworkTag(raw, false);
            EXPECT_TRUE(network);
            abi::ItemDetails out;
            mods::ReadTagDetails(mods::TagJson(*network), out);
            return out;
        }

        class Recorder final : public session::InventoryActions {
        public:
            std::vector<std::string> calls;
            void Note(const char* name, int a = -1, int b = -1) {
                calls.push_back(std::string(name) + " " + std::to_string(a) + " " + std::to_string(b));
            }
            bool Busy() const override {
                return false;
            }
            std::function<void()> onClick;
            void ClickSlot(int addr, bool right) override {
                Note("click", addr, right);
                if (onClick)
                    onClick();
            }
            void ShiftClick(int addr) override {
                Note("shift", addr);
            }
            bool SelectHotbarSlot(int) override {
                return true;
            }
            void HotbarKey(int addr, int hotbar) override {
                Note("key", addr, hotbar);
            }
            void SwapOffhand(int addr) override {
                Note("offhand", addr);
            }
            void SwapOffhand() override {
                Note("offhand");
            }
            void Spread(const std::vector<int>& slots, int) override {
                Note("spread", static_cast<int>(slots.size()));
            }
            void FillRecipe(int index) override {
                Note("fill", index);
            }
            void CreativeClone(int) override {}
            void CreativePlace(int addr) override {
                Note("place", addr);
            }
            void CreativeTake(uint32_t, int) override {}
            void DestroyCursor() override {}
            void DropCursor(bool) override {}
            void DropSlot(int addr, bool) override {
                Note("drop", addr);
            }
            bool SwapSlots(int a, int b) override {
                Note("swap", a, b);
                return true;
            }
            session::FurnaceProgress Furnace() const override {
                return {};
            }
            bool Open() override {
                return true;
            }
            bool OpenMount() override {
                return true;
            }
            bool Close() override {
                return true;
            }
            bool TakeServerClose() override {
                return false;
            }
            bool SendDropRequest(int slot, int) override {
                Note("request", slot);
                return true;
            }
            void Pump() override {}
        };
    }

    TEST(ModScreens, ReadsBedrockTag) {
        auto tag = nbt::Value::Make(nbt::Compound);
        tag.SetInt("RepairCost", 7);
        tag.SetByte("Unbreakable", 1);
        auto trim = nbt::Value::Make(nbt::Compound);
        trim.SetString("Pattern", "coast");
        trim.SetString("Material", "gold");
        tag.Set("Trim", trim);
        auto items = nbt::Value::Make(nbt::List);
        items.listType = nbt::Compound;
        items.list = {Stack("Name", "minecraft:diamond", 4, 12), Stack("Name", "", 5, 1)};
        tag.Set("Items", items);
        const auto out = Details(tag);
        EXPECT_EQ(out.repairCost, 7);
        EXPECT_TRUE(out.unbreakable);
        EXPECT_EQ(out.trimPattern, "coast");
        EXPECT_EQ(out.trimMaterial, "gold");
        ASSERT_EQ(out.contents.size(), 1u);
        EXPECT_EQ(out.contents[0].slot, 4);
        EXPECT_EQ(out.contents[0].item.count, 12);
        EXPECT_EQ(out.nbtTags, 4u);
        EXPECT_EQ(out.bees, -1);
        EXPECT_EQ(out.bookPages, -1);
    }

    TEST(ModScreens, ReadsCrossbowAndBanner) {
        auto tag = nbt::Value::Make(nbt::Compound);
        tag.Set("chargedItem", Stack("Name", "minecraft:arrow", 0, 1));
        auto layer = nbt::Value::Make(nbt::Compound);
        layer.SetString("Pattern", "cre");
        layer.SetInt("Color", 5);
        auto layers = nbt::Value::Make(nbt::List);
        layers.listType = nbt::Compound;
        layers.list = {layer};
        tag.Set("Patterns", layers);
        const auto out = Details(tag);
        ASSERT_EQ(out.contents.size(), 1u);
        EXPECT_EQ(out.contents[0].item.name, "minecraft:arrow");
        ASSERT_EQ(out.banner.size(), 1u);
        EXPECT_EQ(out.banner[0].pattern, "cre");
        EXPECT_EQ(out.banner[0].color, 5);
    }

    TEST(ModScreens, ReadsJavaTag) {
        JavaTag tag;
        tag.Int("RepairCost", 3);
        tag.Name(10, "BlockEntityTag");
        tag.Name(9, "Items");
        tag.bytes.insert(tag.bytes.end(), {10, 0, 0, 0, 1});
        tag.Name(8, "id");
        tag.Text("minecraft:dirt");
        tag.Name(1, "Slot");
        tag.bytes.push_back(9);
        tag.Name(1, "Count");
        tag.bytes.push_back(64);
        tag.bytes.insert(tag.bytes.end(), {0, 0, 0});
        const auto network = mods::NetworkTag(tag.bytes, true);
        ASSERT_TRUE(network);
        abi::ItemDetails out;
        mods::ReadTagDetails(mods::TagJson(*network), out);
        EXPECT_EQ(out.repairCost, 3);
        ASSERT_EQ(out.contents.size(), 1u);
        EXPECT_EQ(out.contents[0].slot, 9);
        EXPECT_EQ(out.contents[0].item.count, 64);
    }

    TEST(ModScreens, RefusesBrokenTags) {
        EXPECT_FALSE(mods::NetworkTag({}, false));
        const std::vector<uint8_t> cut{10, 0, 0, 3, 0};
        EXPECT_FALSE(mods::NetworkTag(cut, true));
        const std::vector<uint8_t> hugeList{10, 0, 0, 9, 0, 1, 'a', 10, 0x7f, 0xff, 0xff, 0xff};
        EXPECT_FALSE(mods::NetworkTag(hugeList, true));
    }

    TEST(ModScreens, ReadsBlockEntities) {
        json::Value nbt;
        std::string error;
        ASSERT_TRUE(json::Value::Parse(
            R"({"id":"CommandBlock","Command":"say hi","LastOutput":"ok","note":7,"FrontText":{"Text":"a\nb"}})",
            nbt, error));
        auto out = mods::ReadBlockEntity(nbt);
        EXPECT_TRUE(out.found);
        EXPECT_EQ(out.command, "say hi");
        EXPECT_EQ(out.commandOutput, "ok");
        EXPECT_EQ(out.note, 7);
        EXPECT_EQ(out.text, (std::vector<std::string>{"a", "b"}));
        EXPECT_FALSE(out.itemsKnown);
        ASSERT_TRUE(json::Value::Parse(R"({"id":"Chest","Items":[]})", nbt, error));
        EXPECT_TRUE(mods::ReadBlockEntity(nbt).itemsKnown);
    }

    TEST(ModScreens, KnowsTraits) {
        const auto traits = [](const char* id) {
            return mods::TraitsOf(id, items::find(id));
        };
        const auto sword = traits("minecraft:diamond_sword");
        EXPECT_EQ(sword.tool, abi::Tool::Sword);
        EXPECT_EQ(sword.material, "diamond");
        EXPECT_FLOAT_EQ(sword.attack, 7);
        const auto boots = traits("minecraft:netherite_boots");
        EXPECT_EQ(boots.armorSlot, 3);
        EXPECT_EQ(boots.armor, 3);
        EXPECT_FLOAT_EQ(boots.toughness, 3);
        const auto bread = traits("minecraft:bread");
        EXPECT_EQ(bread.use, "eat");
        EXPECT_EQ(bread.nutrition, 5);
        EXPECT_FLOAT_EQ(bread.saturation, 6);
        EXPECT_EQ(traits("minecraft:oak_planks").fuelTicks, 300);
        EXPECT_EQ(traits("minecraft:crimson_planks").fuelTicks, 0);
        EXPECT_TRUE(traits("minecraft:shield").offhand);
        EXPECT_EQ(mods::ItemId("stone"), "minecraft:stone");
        EXPECT_TRUE(mods::ItemId("a b").empty());
        EXPECT_EQ(mods::EnchantmentKey("Feather Falling"), "feather_falling");
    }

    TEST(ModScreens, LocksKeepSlots) {
        session::CarriedItems carried;
        carried.lockedSlots = {3, inventory::kOffhand};
        carried.inventory.hotbar[3] = {.name = "minecraft:stone", .count = 1};
        carried.inventory.cursor = {.name = "minecraft:stone", .count = 1};
        Recorder real;
        session::LockedInventory guard(carried);
        auto& actions = guard.Over(real);
        actions.ClickSlot(3, false);
        actions.ShiftClick(3);
        actions.HotbarKey(10, 3);
        actions.HotbarKey(3, 1);
        actions.SwapOffhand();
        actions.DropSlot(3, true);
        actions.CreativePlace(3);
        actions.FillRecipe(0);
        actions.Spread({3}, 0);
        EXPECT_FALSE(actions.SwapSlots(3, 4));
        EXPECT_FALSE(actions.SendDropRequest(3, 1));
        EXPECT_TRUE(real.calls.empty());
        actions.ClickSlot(5, false);
        actions.ClickSlot(5, false); // would collect the locked stone
        actions.Spread({3, 4, 5}, 0);
        EXPECT_EQ(real.calls, (std::vector<std::string>{"click 5 0", "spread 2 -1"}));
    }

    TEST(ModScreens, FindsStacksByAddress) {
        session::InventoryView view;
        view.hotbar[8].name = "a";
        view.main[0].name = "b";
        view.armor[3].name = "c";
        view.offhand.name = "d";
        view.cursor.name = "e";
        view.work[8].name = "f";
        const auto name = [&](int address) {
            const auto* stack = session::StackAt(view, address);
            return stack ? stack->name : std::string("none");
        };
        EXPECT_EQ(name(8) + name(9) + name(39) + name(40) + name(46) + name(55), "abcdef");
        EXPECT_EQ(name(-1), "none");
        EXPECT_EQ(name(5000), "none");
    }

    TEST(ModScreens, ForgetsActors) {
        session::ActorItems items;
        items.Set(5, session::ActorItems::Head, {}, {});
        EXPECT_EQ(items.Size(), 0u);
        items.Set(5, session::ActorItems::Head, {.name = "minecraft:stone", .count = 1}, {1});
        ASSERT_TRUE(items.Find(5, session::ActorItems::Head));
        EXPECT_FALSE(items.Find(5, 9));
        items.Prune([](uint64_t) {
            return false;
        });
        EXPECT_FALSE(items.Find(5, session::ActorItems::Head));
    }

    namespace {
        using Ms = std::chrono::milliseconds;
        session::ItemStackInfo Some(const char* name) {
            session::ItemStackInfo stack;
            stack.name = name;
            stack.count = 1;
            return stack;
        }
    }

    TEST(ModScreens, MovesSlotsLikeAPlayer) {
        const mods::SlotMoves::TimePoint start = std::chrono::steady_clock::now();
        session::CarriedItems carried;
        auto& view = carried.inventory;
        view.hotbar[2] = Some("minecraft:stone");
        view.main[11] = Some("minecraft:dirt");
        view.main[12] = Some("minecraft:sand");

        // Next to the hotbar it is the number key.
        Recorder actions;
        mods::SlotMoves moves;
        EXPECT_TRUE(moves.Add("a", 20, 2, 1));
        moves.Step(actions, carried, start);
        EXPECT_EQ(actions.calls, std::vector<std::string>{"key 20 2"});
        EXPECT_EQ(moves.Size(), 0u);

        // Elsewhere: take, place, and put back what was there.
        actions.calls.clear();
        moves.Add("a", 20, 21, 1);
        moves.Step(actions, carried, start + Ms(60));
        ASSERT_EQ(actions.calls.size(), 1u);
        EXPECT_EQ(actions.calls[0], "click 20 0");
        EXPECT_EQ(moves.Size(), 0u); // the cursor stayed empty: refused

        actions.calls.clear();
        moves.Add("a", 21, 20, 1);
        actions.onClick = [&] {
            view.cursor = actions.calls.size() < 3 ? Some("minecraft:sand") : session::ItemStackInfo{};
        };
        moves.Step(actions, carried, start + Ms(600));
        EXPECT_EQ(actions.calls, (std::vector<std::string>{"click 21 0", "click 20 0", "click 21 0"}));
        EXPECT_EQ(moves.Size(), 0u);
    }

    TEST(ModScreens, MovesWaitAndStop) {
        const mods::SlotMoves::TimePoint start = std::chrono::steady_clock::now();
        session::CarriedItems carried;
        carried.inventory.hotbar[2] = Some("minecraft:stone");
        carried.inventory.cursor = Some("minecraft:dirt");
        Recorder actions;
        mods::SlotMoves moves;
        moves.Add("a", 2, 20, 1);
        moves.Add("b", 2, 21, 1);
        moves.Step(actions, carried, start);
        EXPECT_TRUE(actions.calls.empty()); // the player holds something
        moves.Drop("a");
        EXPECT_EQ(moves.Size(), 1u);
        moves.Step(actions, carried, start + std::chrono::seconds(6));
        EXPECT_EQ(moves.Size(), 0u);
        EXPECT_TRUE(actions.calls.empty());

        carried.inventory.cursor = {};
        carried.lockedSlots = {20};
        moves.Add("a", 2, 20, 1);
        moves.Step(actions, carried, start + std::chrono::seconds(7));
        EXPECT_TRUE(actions.calls.empty());
        EXPECT_EQ(moves.Size(), 0u);

        for (size_t i = 0; i < mods::SlotMoves::kMax; ++i)
            EXPECT_TRUE(moves.Add("a", 2, 20, 1));
        EXPECT_FALSE(moves.Add("a", 2, 20, 1));
    }

    TEST(ModScreens, PlacesScreens) {
        const ui::ScreenPlace half{.scale = 0.5f, .dx = 10};
        const auto at = half.Transform(200, 100).Apply(100, 50);
        EXPECT_FLOAT_EQ(at[0], 110);
        EXPECT_FLOAT_EQ(at[1], 50);
        const auto both = ui::ScreenPlace{.alpha = 0.5f, .scale = 0.5f, .dx = 4}.Within(half);
        EXPECT_FLOAT_EQ(both.alpha, 0.5f);
        EXPECT_FLOAT_EQ(both.scale, 0.25f);
        EXPECT_FLOAT_EQ(both.dx, 12);
        EXPECT_EQ(ui::ScreenPlace{}.Transform(200, 100), ui::draw::Affine{});
        for (const auto easing : ui::kScreenEasings) {
            EXPECT_NEAR(ui::EaseScreen(easing, 0), 0, 1e-5f) << easing;
            EXPECT_NEAR(ui::EaseScreen(easing, 1), 1, 1e-5f) << easing;
        }
    }

    TEST(ModScreens, LetsScreensComeAndGo) {
        const ui::ScreenTravel::TimePoint start = std::chrono::steady_clock::now();
        const ui::ScreenMotion motion{
            .open = Ms(100), .close = Ms(200), .scaleFrom = 0.5f, .offsetY = 40, .easing = "linear"};
        ui::ScreenTravel travel;
        EXPECT_EQ(travel.Place(start), ui::ScreenPlace{});
        travel.Open(motion, start);
        EXPECT_FLOAT_EQ(travel.Place(start + Ms(50)).scale, 0.75f);
        EXPECT_FLOAT_EQ(travel.Place(start + Ms(50)).dy, 20);
        EXPECT_EQ(travel.Place(start + Ms(100)), ui::ScreenPlace{});
        // Closing halfway starts from there.
        EXPECT_EQ(travel.Close(start + Ms(50)), Ms(200));
        EXPECT_FLOAT_EQ(travel.Shown(start + Ms(50)), 0.5f);
        EXPECT_FLOAT_EQ(travel.Shown(start + Ms(100)), 0.25f);
        EXPECT_FLOAT_EQ(travel.Shown(start + Ms(300)), 0);
        travel.Open(std::nullopt, start + Ms(300));
        EXPECT_FALSE(travel.Set());
        EXPECT_EQ(travel.Close(start), Ms(0));
    }

    TEST(ModScreens, ChecksUiPatches) {
        using ui::patches::AddRoots, ui::patches::BindingValue, ui::patches::Drop, ui::patches::FileName;
        using ui::patches::Result, ui::patches::Set, ui::patches::SetBinding;
        EXPECT_EQ(FileName("ui/hud_screen.json"), "hud_screen.json");
        EXPECT_EQ(FileName("settings_sections/a.json"), "settings_sections/a.json");
        for (const char* bad : {"", ".json", "../a.json", "/a.json", "a/../b.json", "a.txt", "a\\b.json",
                                "c:a.json", "_ui_defs.json", "ui/_ui_defs.json", "a//b.json", ".a.json"})
            EXPECT_FALSE(FileName(bad)) << bad;
        EXPECT_TRUE(BindingValue("true").BoolOr(false));
        EXPECT_DOUBLE_EQ(BindingValue("2.5").NumberOr(0), 2.5);
        EXPECT_EQ(BindingValue("2 hearts").StringOrEmpty(), "2 hearts");
        EXPECT_TRUE(BindingValue("nan").IsString());

        json::Value value;
        EXPECT_FALSE(ui::patches::Binding("#test", value));
        EXPECT_EQ(SetBinding("a", "test", "1"), Result::Bad);
        EXPECT_EQ(SetBinding("a", "#test", "1"), Result::Ok);
        EXPECT_TRUE(ui::patches::Binding("#test", value));
        Drop("a");
        EXPECT_FALSE(ui::patches::Binding("#test", value));
        EXPECT_EQ(Set("a", "p", "a.json", "{broken", std::nullopt), Result::Bad);
        EXPECT_EQ(Set("a", "p", "../a.json", "{}", std::nullopt), Result::Bad);
        std::vector<std::string> roots{"pack"};
        EXPECT_EQ(AddRoots(roots), 0u);
    }
}
