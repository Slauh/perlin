#include "client/systems/multiplayer/bedrock/GameSession.hpp"
#include "client/systems/multiplayer/ItemNbtInfo.hpp"
#include "InventoryAnswers.hpp"
#include "network/Stream.hpp"
#include "util/Nbt.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <string>
#include <vector>

namespace {
    using namespace perlin;
    using Slot = proto::ContainerSlotType;
    using Act = proto::ItemStackRequestActionsEntryTypeId;

    constexpr int kTemplate = inventory::kChest0 + inventory::kSmithingTemplate;
    constexpr int kBase = inventory::kChest0 + inventory::kSmithingBase;
    constexpr int kAddition = inventory::kChest0 + inventory::kSmithingAddition;

    enum Item : int16_t {
        DiamondSword = 1,
        NetheriteSword,
        NetheriteIngot,
        UpgradeTemplate,
        IronHelmet,
        CoastTemplate,
        Diamond,
        Dirt,
        Elytra
    };
    constexpr uint32_t kUpgradeRecipe = 71, kTrimRecipe = 72;

    template <class Packet> void Inject(GameSession& session, const Packet& packet) {
        session.InjectIncoming(Packet::kId, net::Encode(packet));
    }

    proto::RecipeIngredient Named(std::string name) {
        proto::RecipeIngredient in;
        in.type = proto::RecipeIngredientType::Valid;
        in.descriptorType = "name";
        in.name = std::move(name);
        in.metadata = 0x7fff;
        in.count = 1;
        return in;
    }

    proto::RecipeIngredient Tagged(std::string tag) {
        proto::RecipeIngredient in;
        in.type = proto::RecipeIngredientType::Valid;
        in.descriptorType = "item_tag";
        in.tag = std::move(tag);
        in.metadata = 0x7fff;
        in.count = 1;
        return in;
    }

    // An enchanted, damaged and renamed piece with a tag that Perlin does not know.
    std::vector<uint8_t> UsedPiece() {
        nbt::Value root = nbt::Value::Make(nbt::Compound);
        root.SetInt("Damage", 73);
        nbt::Value enchant = nbt::Value::Make(nbt::Compound);
        enchant.SetShort("id", 9);
        enchant.SetShort("lvl", 5);
        nbt::Value enchants = nbt::Value::Make(nbt::List);
        enchants.listType = nbt::Compound;
        enchants.list.push_back(std::move(enchant));
        root.Set("ench", std::move(enchants));
        nbt::Value display = nbt::Value::Make(nbt::Compound);
        display.SetString("Name", "Explorer");
        root.Set("display", std::move(display));
        root.SetString("server:owner", "kept");
        std::vector<uint8_t> bytes;
        nbt::Write(root, nbt::Encoding::LittleEndian, bytes);
        return bytes;
    }

    proto::ItemV4 Stack(int id, int count, int stackId, std::vector<uint8_t> tag = {}) {
        proto::ItemV4 item;
        item.networkId = static_cast<int16_t>(id);
        item.count = static_cast<uint16_t>(count);
        item.hasStackId = true;
        item.stackId = stackId;
        auto& extra = item.extra.emplace<proto::ItemExtraDataWithoutBlockingTick>();
        if (!tag.empty()) {
            extra.hasNbt = decltype(extra.hasNbt)::True;
            extra.nbt.emplace().version = 1;
            extra.nbt->nbt.bytes = std::move(tag);
        }
        return item;
    }

    // A server with one upgrade and the trims, and an open smithing table.
    struct Table {
        explicit Table(int window = 124) {
            session.BeginReplayMode("smithing", 7, kBedrockProtocol);
            proto::ItemRegistryPacket registry;
            for (const char* name :
                 {"minecraft:diamond_sword", "minecraft:netherite_sword", "minecraft:netherite_ingot",
                  "minecraft:netherite_upgrade_smithing_template", "minecraft:iron_helmet",
                  "minecraft:coast_armor_trim_smithing_template", "minecraft:diamond", "minecraft:dirt",
                  "minecraft:elytra"}) {
                proto::ItemstatesEntry item;
                item.name = name;
                item.runtimeId = static_cast<int16_t>(registry.itemstates.size() + 1);
                registry.itemstates.push_back(item);
            }
            Inject(session, registry);

            proto::CraftingDataPacket data;
            data.clearRecipes = true;
            proto::SmithingTransformRecipe upgrade;
            upgrade.recipeId = "minecraft:smithing_netherite_sword";
            upgrade.template_ = Named("minecraft:netherite_upgrade_smithing_template");
            upgrade.base = Named("minecraft:diamond_sword");
            upgrade.addition = Named("minecraft:netherite_ingot");
            upgrade.result.networkId = NetheriteSword;
            upgrade.result.count = 1;
            upgrade.result.extra = proto::ItemExtraDataWithoutBlockingTick{};
            upgrade.tag = "smithing_table";
            upgrade.networkId = kUpgradeRecipe;
            data.smithingTransformRecipes.push_back(upgrade);
            proto::SmithingTrimRecipe trim;
            trim.recipeId = "minecraft:smithing_armor_trim";
            trim.template_ = Tagged("minecraft:trim_templates");
            trim.input = Tagged("minecraft:trimmable_armors");
            trim.addition = Tagged("minecraft:trim_materials");
            trim.block = "smithing_table";
            trim.networkId = kTrimRecipe;
            data.smithingTrimRecipes.push_back(trim);
            Inject(session, data);

            session.Observers().SetSentTap([this](uint32_t id, const std::vector<uint8_t>& body) {
                net::ReadStream stream(body.data(), body.size());
                if (id == proto::ItemStackRequestPacket::kId) {
                    proto::ItemStackRequestPacket packet;
                    ASSERT_TRUE(proto::Read(stream, packet));
                    requests.insert(requests.end(), packet.requests.begin(), packet.requests.end());
                } else if (id == proto::ContainerClosePacket::kId) {
                    ++closes;
                }
            });
            proto::ContainerOpenPacket open;
            open.windowId = static_cast<decltype(open.windowId)>(window);
            open.windowType = proto::WindowType::SmithingTable;
            Inject(session, open);
        }
        ~Table() {
            session.Observers().SetSentTap({});
        }

        void Give(int slot, const proto::ItemV4& item) {
            proto::InventorySlotPacket packet;
            packet.windowId = proto::WindowIDVarint::Inventory;
            packet.slot = static_cast<uint32_t>(slot);
            packet.item = item;
            Inject(session, packet);
        }
        // The server puts an item into the table.
        void Put(Slot type, int slot, const proto::ItemV4& item) {
            proto::InventorySlotPacket packet;
            packet.windowId = proto::WindowIDVarint::Ui;
            packet.slot = static_cast<uint32_t>(slot);
            packet.container.emplace().containerId = type;
            packet.item = item;
            Inject(session, packet);
        }
        void Fill(const proto::ItemV4& pattern, const proto::ItemV4& base, const proto::ItemV4& addition) {
            Put(Slot::SmithingTableTemplate, 53, pattern);
            Put(Slot::SmithingTableInput, 51, base);
            Put(Slot::SmithingTableMaterial, 52, addition);
        }
        void Answer(bool ok) {
            ASSERT_FALSE(requests.empty());
            proto::ItemStackResponsePacket packet;
            packet.responses.push_back(test::Accepted(Slots(), requests.back()));
            if (!ok) {
                packet.responses.back().status = proto::ItemStackResponsesEntryStatus::Error;
                packet.responses.back().containers.reset();
            }
            Inject(session, packet);
        }

        const session::InventoryView& Slots() const {
            return session.Carried().inventory;
        }
        const session::ItemStackInfo& At(int address) const {
            return *session::StackAt(Slots(), address);
        }
        perlin::session::InventoryActions& Actions() {
            return session.Inventory();
        }

        mutable bedrock::GameSession session;
        std::vector<proto::ItemStackRequest> requests;
        int closes = 0;
    };

    std::vector<Act> Kinds(const proto::ItemStackRequest& request) {
        std::vector<Act> kinds;
        for (const auto& action : request.actions)
            kinds.push_back(action.typeId);
        return kinds;
    }

    TEST(SmithingTable, OpensItsOwnWindow) {
        Table table;
        EXPECT_TRUE(table.Slots().smithingOpen);
        EXPECT_FALSE(table.Slots().chestOpen);
        EXPECT_TRUE(table.session.Carried().ContainerJustOpened());
        EXPECT_EQ(table.Slots().chestSlots, 3);
        EXPECT_EQ(table.session.Carried().contents.type, "smithing_table");
        EXPECT_TRUE(table.Slots().output.Empty());
    }

    TEST(SmithingTable, ItemsGoToTheSlotsOfTheTable) {
        Table table;
        table.Give(0, Stack(UpgradeTemplate, 3, 11));
        table.Actions().ClickSlot(0, false);
        table.Answer(true);
        table.Actions().ClickSlot(kTemplate, true);
        ASSERT_EQ(table.requests.size(), 2);
        const auto& placed = table.requests.back().actions.at(0);
        EXPECT_EQ(placed.typeId, Act::Place);
        EXPECT_EQ(placed.destination.slotType.containerId, Slot::SmithingTableTemplate);
        EXPECT_EQ(placed.destination.slot, 53);
        EXPECT_EQ(table.At(kTemplate).count, 1);
        EXPECT_EQ(table.Slots().cursor.count, 2);
        table.Answer(true);
        EXPECT_EQ(table.At(kTemplate).count, 1) << "the answer names the same slot";
    }

    TEST(SmithingTable, UpgradeKeepsEverythingOfThePiece) {
        Table table;
        table.Fill(Stack(UpgradeTemplate, 2, 11), Stack(DiamondSword, 1, 12, UsedPiece()),
                   Stack(NetheriteIngot, 4, 13));
        const auto& output = table.Slots().output;
        EXPECT_EQ(output.name, "minecraft:netherite_sword");
        EXPECT_EQ(output.count, 1);
        EXPECT_EQ(output.damage, 73);
        EXPECT_EQ(output.customName, "Explorer");
        ASSERT_EQ(output.enchants.size(), 1);
        EXPECT_EQ(output.enchants[0], (std::pair{9, 5}));
        EXPECT_EQ(output.nbtTags, 4) << "tags of the server stay too";

        table.Actions().ClickSlot(inventory::kOutput, false);
        ASSERT_EQ(table.requests.size(), 1);
        const auto& request = table.requests.front();
        EXPECT_EQ(Kinds(request), (std::vector{Act::CraftRecipe, Act::ResultsDeprecated, Act::Consume,
                                               Act::Consume, Act::Consume, Act::Take}));
        EXPECT_EQ(request.actions[0].recipeNetworkId, kUpgradeRecipe);
        EXPECT_EQ(request.actions[0].timesCrafted, 1);
        std::vector<std::pair<Slot, int>> consumed;
        for (int i = 2; i < 5; ++i) {
            EXPECT_EQ(request.actions[static_cast<size_t>(i)].count, 1);
            consumed.emplace_back(request.actions[static_cast<size_t>(i)].source.slotType.containerId,
                                  request.actions[static_cast<size_t>(i)].source.slot);
        }
        EXPECT_EQ(consumed, (std::vector<std::pair<Slot, int>>{{Slot::SmithingTableTemplate, 53},
                                                               {Slot::SmithingTableInput, 51},
                                                               {Slot::SmithingTableMaterial, 52}}));
        EXPECT_EQ(request.actions[5].source.slotType.containerId, Slot::CreativeOutput);
        EXPECT_EQ(request.actions[5].source.slot, 50);

        EXPECT_EQ(table.Slots().cursor.name, "minecraft:netherite_sword");
        EXPECT_EQ(table.Slots().cursor.damage, 73);
        EXPECT_TRUE(table.At(kBase).Empty());
        EXPECT_EQ(table.At(kTemplate).count, 1);
        EXPECT_EQ(table.At(kAddition).count, 3);
        EXPECT_TRUE(table.Slots().output.Empty()) << "nothing is left to upgrade";
        table.Answer(true);
        EXPECT_EQ(table.Slots().cursor.customName, "Explorer");
    }

    TEST(SmithingTable, TrimShowsOnTheResult) {
        Table table;
        table.Fill(Stack(CoastTemplate, 1, 11), Stack(IronHelmet, 1, 12, UsedPiece()), Stack(Diamond, 1, 13));
        const auto& output = table.Slots().output;
        EXPECT_EQ(output.name, "minecraft:iron_helmet");
        EXPECT_EQ(output.trim, (ArmorTrim{"diamond", "coast"}));
        EXPECT_EQ(output.customName, "Explorer");
        EXPECT_EQ(output.damage, 73);
        table.Actions().ShiftClick(inventory::kOutput);
        ASSERT_EQ(table.requests.size(), 1);
        EXPECT_EQ(table.requests[0].actions[0].recipeNetworkId, kTrimRecipe);
        EXPECT_EQ(table.Slots().hotbar[0].trim, (ArmorTrim{"diamond", "coast"}));
        for (const int address : {kTemplate, kBase, kAddition})
            EXPECT_TRUE(table.At(address).Empty());
    }

    TEST(SmithingTable, TheSameTrimTwiceMakesNothing) {
        Table table;
        std::vector<uint8_t> tag = UsedPiece();
        ASSERT_TRUE(SetItemNbtTrim(tag, {"diamond", "coast"}));
        table.Fill(Stack(CoastTemplate, 1, 11), Stack(IronHelmet, 1, 12, tag), Stack(Diamond, 1, 13));
        EXPECT_TRUE(table.Slots().output.Empty());
        table.Put(Slot::SmithingTableMaterial, 52, Stack(NetheriteIngot, 1, 14));
        EXPECT_EQ(table.Slots().output.trim, (ArmorTrim{"netherite", "coast"})) << "another material does";
    }

    TEST(SmithingTable, TrimIdsComeFromTheServer) {
        Table table;
        proto::TrimDataPacket trims;
        trims.patterns.push_back({"minecraft:coast_armor_trim_smithing_template", "waves"});
        trims.materials.push_back({"ice", "§b", "minecraft:diamond"});
        Inject(table.session, trims);
        table.Fill(Stack(CoastTemplate, 1, 11), Stack(IronHelmet, 1, 12), Stack(Diamond, 1, 13));
        EXPECT_EQ(table.Slots().output.trim, (ArmorTrim{"ice", "waves"}));
    }

    TEST(SmithingTable, SlotsRefuseWhatNoRecipeTakes) {
        Table table;
        table.Give(0, Stack(Dirt, 5, 11));
        table.Give(1, Stack(NetheriteIngot, 5, 12));
        table.Give(2, Stack(Elytra, 1, 13));
        for (const int address : {kTemplate, kBase, kAddition}) {
            table.Actions().HotbarKey(address, 0);
            table.Actions().HotbarKey(address, 2);
        }
        table.Actions().HotbarKey(kTemplate, 1);
        table.Actions().HotbarKey(kBase, 1);
        EXPECT_TRUE(table.requests.empty()) << "a refused item is not sent to the server";
        table.Actions().HotbarKey(kAddition, 1);
        ASSERT_EQ(table.requests.size(), 1);
        EXPECT_EQ(table.At(kAddition).count, 5);
    }

    TEST(SmithingTable, QuickMoveFindsTheSlot) {
        Table table;
        table.Give(0, Stack(NetheriteIngot, 5, 11));
        table.Give(1, Stack(DiamondSword, 1, 12, UsedPiece()));
        table.Give(2, Stack(UpgradeTemplate, 2, 13));
        table.Give(3, Stack(Dirt, 7, 14));
        for (int slot = 0; slot < 4; ++slot) {
            table.Actions().ShiftClick(slot);
            table.Answer(true);
        }
        EXPECT_EQ(table.At(kAddition).count, 5);
        EXPECT_EQ(table.At(kBase).name, "minecraft:diamond_sword");
        EXPECT_EQ(table.At(kTemplate).count, 2);
        EXPECT_EQ(table.Slots().main[0].name, "minecraft:dirt") << "other items change rows";
        EXPECT_EQ(table.Slots().output.name, "minecraft:netherite_sword");

        table.Actions().ShiftClick(kBase);
        EXPECT_EQ(table.Slots().hotbar[0].name, "minecraft:diamond_sword");
        EXPECT_TRUE(table.Slots().output.Empty());
    }

    TEST(SmithingTable, SpreadSkipsSlotsThatDoNotFit) {
        Table table;
        table.Give(0, Stack(NetheriteIngot, 6, 11));
        table.Actions().ClickSlot(0, false);
        table.Answer(true);
        table.Actions().Spread({kTemplate, kBase, kAddition, 5}, 0);
        EXPECT_EQ(table.At(kAddition).count, 3);
        EXPECT_EQ(table.Slots().hotbar[5].count, 3);
        EXPECT_TRUE(table.At(kTemplate).Empty());
        EXPECT_TRUE(table.Slots().cursor.Empty());
    }

    TEST(SmithingTable, ARefusedUpgradeRollsBack) {
        Table table;
        table.Fill(Stack(UpgradeTemplate, 2, 11), Stack(DiamondSword, 1, 12, UsedPiece()),
                   Stack(NetheriteIngot, 4, 13));
        table.Actions().ClickSlot(inventory::kOutput, false);
        table.Answer(false);
        EXPECT_TRUE(table.Slots().cursor.Empty());
        EXPECT_EQ(table.At(kBase).name, "minecraft:diamond_sword");
        EXPECT_EQ(table.At(kBase).damage, 73);
        EXPECT_EQ(table.At(kTemplate).count, 2);
        EXPECT_EQ(table.At(kAddition).count, 4);
        EXPECT_EQ(table.Slots().output.name, "minecraft:netherite_sword") << "the result can be taken again";
    }

    TEST(SmithingTable, ClosingGivesTheItemsBack) {
        Table table(5);
        table.Fill(Stack(UpgradeTemplate, 2, 11), Stack(DiamondSword, 1, 12, UsedPiece()),
                   Stack(NetheriteIngot, 4, 13));
        table.Actions().Close();
        for (int i = 0; i < 8 && table.closes == 0; ++i)
            table.Answer(true);
        EXPECT_EQ(table.closes, 1);
        EXPECT_FALSE(table.Slots().smithingOpen);
        int found = 0;
        for (const auto& stack : table.Slots().hotbar)
            found += stack.count;
        EXPECT_EQ(found, 7);
        EXPECT_TRUE(table.Slots().output.Empty());
        EXPECT_EQ(table.Slots().chestSlots, 0);
    }

    TEST(SmithingTable, AnotherWindowEndsIt) {
        Table table;
        table.Fill(Stack(UpgradeTemplate, 2, 11), Stack(DiamondSword, 1, 12), Stack(NetheriteIngot, 4, 13));
        proto::ContainerOpenPacket open;
        open.windowId = static_cast<decltype(open.windowId)>(6);
        open.windowType = proto::WindowType::Workbench;
        Inject(table.session, open);
        EXPECT_FALSE(table.Slots().smithingOpen);
        EXPECT_TRUE(table.session.Carried().window.workbenchOpen);
        EXPECT_TRUE(table.Slots().output.Empty()) << "its result does not stay in the crafting table";
    }
}
