#include "test_util.hpp"
#include "util/Log.hpp"
#include "server/Server.hpp"
#include "world/crafting/Recipes.hpp"
#include "world/crafting/Crafter.hpp"
#include "world/actor/projectile/FireworkRules.hpp"
#include "world/inventory/ItemNbt.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "protocol/Packets.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cstdlib>

using namespace perlin::server;
namespace net = perlin::net;
namespace nbt = perlin::nbt;
namespace p = perlin::proto;
using C = p::ContainerSlotType;
using T = p::ItemStackRequestActionsEntryTypeId;

static int16_t Id(const std::string& name) {
    const auto* item = BlockCatalog::Instance().ItemByName("minecraft:" + name);
    CHECK(item != nullptr);
    return item ? item->networkId : 0;
}
static p::ItemStackRequestActionsEntry Action(T type, C from, int slot, C to, int toSlot, int count) {
    p::ItemStackRequestActionsEntry a;
    a.typeId = type;
    a.count = static_cast<uint8_t>(count);
    a.source.slotType.containerId = from;
    a.source.slot = static_cast<uint8_t>(slot);
    a.destination.slotType.containerId = to;
    a.destination.slot = static_cast<uint8_t>(toSlot);
    return a;
}
static p::ItemStackRequestActionsEntry Consume(C type, int slot, int count = 1) {
    return Action(T::Consume, type, slot, C::Cursor, 0, count);
}
static p::ItemStackRequestActionsEntry Craft(const CraftRecipe& recipe, bool automatic = false) {
    p::ItemStackRequestActionsEntry a;
    a.typeId = automatic ? T::CraftRecipeAuto : T::CraftRecipe;
    a.recipeNetworkId = recipe.netId;
    a.timesCrafted = 1;
    return a;
}
static bool Apply(PlayerInventory& i, std::vector<p::ItemStackRequestActionsEntry> actions) {
    p::ItemStackRequest r;
    r.requestId = -1;
    r.actions = std::move(actions);
    return ApplyStackRequest(i, r, false).ok;
}
static const CraftRecipe* FindRecipe(const std::string& output, bool smithing = false, int width = 0,
                                     int height = 0) {
    for (const auto& r : Recipes::Instance().Crafting())
        if (r.output == output && r.smithing == smithing &&
            (!width || (r.width == width && r.height == height)))
            return &r;
    return nullptr;
}
static void BedAndRocketRecipes() {
    int beds = 0, dyes = 0, rockets = 0;
    for (const auto& r : Recipes::Instance().Crafting()) {
        if (r.output == "bed" && r.shaped) {
            ++beds;
            CHECK(r.width == 3 && r.height == 2 && r.input.size() == 6);
            if (r.input.size() != 6)
                continue;
            PlayerInventory inv;
            inv.containerKind = 5;
            std::array<ItemStack, 9> grid{};
            auto actions = std::vector<p::ItemStackRequestActionsEntry>{Craft(r)};
            for (int i = 0; i < 6; ++i) {
                const auto name = i < 3 ? r.input[0].item : i == 4 ? "birch_planks" : "oak_planks";
                grid[i + 3] = inv.craft[35 + i] = inv.MakeStack(Id(name), 1);
                actions.push_back(Consume(C::CraftingInput, 35 + i));
            }
            const auto match = MatchCrafter(grid);
            CHECK(match && match->recipe == &r);
            grid[4] = inv.MakeStack(Id(r.outputData == 14 ? "blue_wool" : "red_wool"), 1);
            CHECK(!MatchCrafter(grid));
            actions.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 0, 1));
            const auto wool = inv.craft[36];
            inv.craft[36] = grid[4];
            CHECK(!Apply(inv, actions));
            CHECK(inv.main[0].Empty() && inv.craft[35].count == 1);
            inv.craft[36] = wool;
            CHECK(Apply(inv, actions));
            CHECK(inv.main[0].networkId == Id("bed") && inv.main[0].meta == r.outputData);
            CHECK(inv.craft[35].Empty() && inv.craft[40].Empty());
            if (r.input[0].item == "red_wool")
                CHECK(r.outputData == 14);
        } else if (r.output == "bed" && !r.shaped) {
            ++dyes;
            CHECK(Recipes::Matches(r.input.front(), "minecraft:bed", 0));
            CHECK(!Recipes::Matches(r.input.front(), "minecraft:bed", 1));
        } else if (r.output == "firework_rocket" && !r.identifier.contains("_stars_")) {
            ++rockets;
            PlayerInventory inv;
            std::vector<p::ItemStackRequestActionsEntry> actions{Craft(r)};
            int slot = 28;
            for (const auto& ingredient : r.input) {
                inv.craft[slot] = inv.MakeStack(Id(ingredient.item), 1);
                actions.push_back(Consume(C::CraftingInput, slot++));
            }
            actions.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 0, 3));
            CHECK(Apply(inv, actions));
            CHECK(inv.main[0].networkId == Id("firework_rocket") && inv.main[0].count == 3);
            const auto spec = fireworks::Read(inv.main[0]);
            CHECK(spec.flight == static_cast<int>(r.input.size()) - 1 && spec.stars == 0);
        }
    }
    CHECK(beds == 16 && dyes == 15 && rockets == 3);
    PlayerInventory inv;
    inv.craft[28] = inv.MakeStack(Id("paper"), 1);
    inv.craft[29] = inv.MakeStack(Id("gunpowder"), 1);
    inv.craft[30] = inv.MakeStack(Id("firework_star"), 1);
    inv.craft[30].extraNbt = fireworks::Star(1);
    for (const auto& r : Recipes::Instance().Crafting())
        if (r.identifier == "minecraft:firework_rocket_1_stars_1") {
            CHECK(Apply(inv, {Craft(r), Consume(C::CraftingInput, 28), Consume(C::CraftingInput, 29),
                              Consume(C::CraftingInput, 30),
                              Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 0, 3)}));
        }
    CHECK(fireworks::Read(inv.main[0]).stars == 1);

    PlayerInventory table;
    table.containerKind = 5;
    std::array<ItemStack, 9> grid{};
    const char* ingredients[] = {"gunpowder", "red_dye", "blue_dye", "diamond", "glowstone_dust", "feather"};
    for (int i = 0; i < 6; ++i)
        grid[i] = table.craft[32 + i] = table.MakeStack(Id(ingredients[i]), 1);
    const auto match = MatchCrafter(grid);
    CHECK(match && match->recipe->output == "firework_star");
    if (!match)
        return;
    auto actions = std::vector<p::ItemStackRequestActionsEntry>{Craft(*match->recipe)};
    for (int i = 0; i < 6; ++i)
        actions.push_back(Consume(C::CraftingInput, 32 + i));
    actions.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 0, 1));
    CHECK(Apply(table, actions));
    grid[6] = table.MakeStack(Id("gold_nugget"), 1);
    CHECK(!MatchCrafter(grid));
    grid = {};
    grid[0] = table.craft[32] = std::exchange(table.main[0], {});
    grid[1] = table.craft[33] = table.MakeStack(Id("green_dye"), 1);
    const auto fade = MatchCrafter(grid);
    CHECK(fade && fade->recipe->output == "firework_star");
    if (!fade)
        return;
    CHECK(Apply(table, {Craft(*fade->recipe), Consume(C::CraftingInput, 32), Consume(C::CraftingInput, 33),
                        Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 0, 1)}));
    const auto tag = ItemTag(table.main[0]);
    const auto* star = tag.Find("FireworksItem");
    CHECK(star && star->Int("FireworkType") == 4 && star->Int("FireworkTrail") && star->Int("FireworkFlicker"));
    if (star) {
        const auto* colors = star->Find("FireworkColor");
        const auto* fades = star->Find("FireworkFade");
        CHECK(colors && colors->bytes.size() == 2 && colors->bytes[0] == 1 && colors->bytes[1] == 4);
        CHECK(fades && fades->bytes.size() == 1 && fades->bytes.front() == 2);
    }
}

static void Smithing() {
    auto* upgrade = FindRecipe("netherite_chestplate", true);
    auto* trim = FindRecipe("trim", true);
    CHECK(upgrade && trim);
    if (!upgrade || !trim)
        return;
    PlayerInventory inv;
    inv.containerKind = 7;
    inv.craft[51] = inv.MakeStack(Id("diamond_chestplate"), 1);
    auto& base = inv.craft[51];
    base.damage = 73;
    base.enchants = {{0, 4}, {17, 3}};
    base.name = "Explorer";
    base.repairCost = 3;
    base.trimMaterial = "gold";
    base.trimPattern = "sentry";
    nbt::Value residual = nbt::Value::Make(nbt::Compound);
    residual.SetString("test_unrecognized", "retained");
    nbt::Write(residual, nbt::Encoding::LittleEndian, base.extraNbt);
    ItemStack original = base;
    inv.craft[52] = inv.MakeStack(Id("netherite_ingot"), 2);
    inv.craft[53] = inv.MakeStack(Id("netherite_upgrade_smithing_template"), 2);
    const auto output = Action(T::Take, C::SmithingTableResult, 50, C::HotbarAndInventory, 0, 1);
    auto actions = std::vector<p::ItemStackRequestActionsEntry>{
        Craft(*upgrade), Consume(C::SmithingTableInput, 51), Consume(C::SmithingTableMaterial, 52),
        Consume(C::SmithingTableTemplate, 53), output};
    CHECK(!Apply(inv, {Craft(*upgrade), output})); // no material consumption
    CHECK(inv.craft[51].Same(original) && inv.craft[52].count == 2 && inv.main[0].Empty());
    inv.containerKind = -1;
    CHECK(!Apply(inv, actions));
    inv.containerKind = 7;
    auto wrong = inv.craft[51];
    inv.craft[51] = inv.MakeStack(Id("diamond_sword"), 1);
    CHECK(!Apply(inv, actions));
    inv.craft[51] = wrong;
    CHECK(Apply(inv, actions));
    original.networkId = Id("netherite_chestplate");
    CHECK(inv.main[0].Same(original) && inv.main[0].count == 1);
    CHECK(inv.craft[51].Empty() && inv.craft[52].count == 1 && inv.craft[53].count == 1);
    // Move and pick up the actual modified equipment, preserving all tag data.
    CHECK(Apply(inv, {Action(T::Place, C::HotbarAndInventory, 0, C::SmithingTableInput, 51, 1)}));
    CHECK(inv.craft[51].Same(original));
    inv.craft[52] = inv.MakeStack(Id("diamond"), 1);
    inv.craft[53] = inv.MakeStack(Id("coast_armor_trim_smithing_template"), 1);
    actions[0] = Craft(*trim);
    CHECK(Apply(inv, actions));
    original.trimPattern = "coast";
    original.trimMaterial = "diamond";
    CHECK(inv.main[0].Same(original));
    CHECK(inv.craft[51].Empty() && inv.craft[52].Empty() && inv.craft[53].Empty());
    PlayerInventory dropped;
    CHECK(dropped.Give(inv.main[0]) == 0);
    CHECK(dropped.main[0].Same(original));
    // Round trip through the shared item save and wire tag encoder.
    auto saved = ItemToNbt(inv.main[0], 0);
    ItemStack read;
    CHECK(ItemFromNbt(saved, nullptr, read) && read.Same(original));
    auto tag = ItemTag(read);
    CHECK(tag.String("test_unrecognized") == "retained");
    CHECK(tag.Find("Trim") && tag.Find("Trim")->String("Pattern") == "coast");
    CHECK(ToWire(read).networkId == original.networkId);
    inv.craft[51] = inv.main[0];
    inv.main[0] = {};
    inv.craft[52] = inv.MakeStack(Id("diamond"), 1);
    inv.craft[53] = inv.MakeStack(Id("coast_armor_trim_smithing_template"), 1);
    CHECK(!Apply(inv, actions)); // reapplying identical trim is invalid
    CHECK(inv.craft[51].Same(original) && inv.craft[52].count == 1 && inv.craft[53].count == 1);
}
static void OrdinaryCrafting(bool pack) {
    auto* table = FindRecipe("crafting_table", false, 2, 2);
    CHECK(table != nullptr);
    if (!table)
        return;
    PlayerInventory inv;
    for (int i = 28; i < 32; ++i)
        inv.craft[i] = inv.MakeStack(Id("oak_planks"), 2);
    auto a = std::vector<p::ItemStackRequestActionsEntry>{Craft(*table)};
    for (int i = 28; i < 32; ++i)
        a.push_back(Consume(C::CraftingInput, i));
    a.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 0, 1));
    auto bad = a;
    bad.erase(bad.begin() + 1);
    CHECK(!Apply(inv, bad));
    CHECK(Apply(inv, a));
    CHECK(inv.main[0].networkId == Id("crafting_table") && inv.main[0].count == 1);
    for (int i = 28; i < 32; ++i)
        CHECK(inv.craft[i].count == 1);
    const auto* furnace = FindRecipe("furnace", false, 3, 3);
    CHECK(furnace);
    if (furnace) {
        CHECK(!Apply(inv, {Craft(*furnace, true),
                           Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 1, 1)}));
        inv.containerKind = 5;
        inv.craft = {};
        std::vector<p::ItemStackRequestActionsEntry> recipe{Craft(*furnace)};
        for (int i = 0; i < 9; ++i)
            if (i != 4) {
                inv.craft[32 + i] = inv.MakeStack(Id("cobblestone"), 1);
                recipe.push_back(Consume(C::CraftingInput, 32 + i));
            }
        recipe.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 1, 1));
        inv.craft[36] = inv.MakeStack(Id("dirt"), 1);
        CHECK(!Apply(inv, recipe));
        inv.craft[36] = {};
        CHECK(Apply(inv, recipe));
        CHECK(inv.main[1].networkId == Id("furnace"));
    }
    if (!pack)
        return;
    // BDS stair recipes omit trailing spaces in their authored rows.
    const auto* stairs = FindRecipe("polished_tuff_stairs", false, 3, 3);
    CHECK(stairs && stairs->input.size() == 9 && stairs->outputCount == 4);
    if (stairs) {
        inv.craft = {};
        inv.containerKind = 5;
        auto recipe = std::vector<p::ItemStackRequestActionsEntry>{Craft(*stairs)};
        for (int i : {0, 3, 4, 6, 7, 8}) {
            inv.craft[32 + i] = inv.MakeStack(Id("polished_tuff"), 1);
            recipe.push_back(Consume(C::CraftingInput, 32 + i));
        }
        recipe.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 3, 4));
        CHECK(Apply(inv, recipe));
        CHECK(inv.main[3].networkId == Id("polished_tuff_stairs") && inv.main[3].count == 4);
    }
    // Actual BDS cake recipe includes three empty buckets as additional outputs.
    const auto* cake = FindRecipe("cake", false, 3, 3);
    CHECK(cake && cake->byproducts.size() == 1);
    if (cake) {
        inv.containerKind = 5;
        inv.craft = {};
        auto recipe = std::vector<p::ItemStackRequestActionsEntry>{Craft(*cake)};
        const char* grid[] = {"milk_bucket", "milk_bucket", "milk_bucket", "sugar", "egg",
                              "sugar",       "wheat",       "wheat",       "wheat"};
        for (int i = 0; i < 9; ++i) {
            inv.craft[32 + i] = inv.MakeStack(Id(grid[i]), 1);
            recipe.push_back(Consume(C::CraftingInput, 32 + i));
        }
        recipe.push_back(Action(T::Take, C::CraftingOutput, 50, C::HotbarAndInventory, 2, 1));
        CHECK(Apply(inv, recipe));
        int count = 0;
        for (const auto& stack : inv.main)
            if (stack.networkId == Id("bucket"))
                count += stack.count;
        CHECK(count == 3 && inv.main[2].networkId == Id("cake"));
    }
}
int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    const bool pack = argc > 1 && std::string(argv[1]) == "--pack";
    ServerConfig cfg;
    cfg.generator = "flat";
    cfg.loopbackOnly = true;
    cfg.nethernet = false;
    cfg.maxThreads = 2;
    cfg.worldStorage = "none";
    cfg.dataDir =
        (fs::temp_directory_path() /
         ("perlite_crafting_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
            .string();
    Server server(cfg);
    std::string err;
    if (!server.Start(err)) {
        std::fprintf(stderr, "server start: %s\n", err.c_str());
        return 1;
    }
    CHECK(MaxStack(Id("bucket")) == 16);
    CHECK(MaxStack(Id("netherite_upgrade_smithing_template")) == 64);
    CHECK(MaxDurability(Id("netherite_chestplate")) == 592);
    Smithing();
    OrdinaryCrafting(pack);
    BedAndRocketRecipes();
    int16_t out = 0;
    uint16_t meta = 0;
    CHECK(BrewResult(Id("potion"), 4, Id("glistering_melon_slice"), out, meta) && meta == 21 &&
          out == Id("potion"));
    CHECK(BrewResult(Id("splash_potion"), 4, Id("web"), out, meta) && meta == 44 &&
          out == Id("splash_potion"));
    int n = 0;
    ForEachBrew([&](int, const std::string&, int) {
        ++n;
    });
    const auto& recipes = Recipes::Instance();
    p::CraftingDataPacket packet;
    CHECK(!recipes.CraftingDataBody().empty());
    const net::context::ScopedSettings client({net::context::Protocol(), Id("shield")});
    net::ReadStream stream(recipes.CraftingDataBody().data(), recipes.CraftingDataBody().size());
    CHECK(Read(stream, packet) && stream.ok && stream.remaining() == 0);
    CHECK(packet.smithingTransformRecipes.size() >= 9 && packet.smithingTrimRecipes.size() == 1);
    if (pack) {
        CHECK(n == 70);
        CHECK(recipes.Crafting().size() >= 1645);
        CHECK(MaxStack(Id("straw_bed")) == 16);
        const auto* straw = FindRecipe("straw_bed", false, 3, 1);
        CHECK(straw && straw->outputCount == 4);
        const auto* charcoal = recipes.Smelt("minecraft:oak_log", 0);
        CHECK(charcoal && charcoal->outputId == Id("charcoal"));
        const auto* lapis = recipes.Smelt("minecraft:lapis_ore", 1);
        CHECK(lapis && lapis->outputId == Id("lapis_lazuli"));
    }
    ItemStack potion;
    potion.networkId = Id("potion");
    potion.count = 1;
    potion.meta = 44;
    ItemStack loaded;
    CHECK(ItemFromNbt(ItemToNbt(potion, 0), nullptr, loaded) && loaded.Same(potion));
    std::printf("crafting recipes=%zu, brewing mixes=%d, transforms=%zu, trims=%zu\n",
                recipes.Crafting().size(), n, packet.smithingTransformRecipes.size(),
                packet.smithingTrimRecipes.size());
    server.Stop();
    fs::remove_all(cfg.dataDir);
    return g_failed ? 1 : 0;
}
