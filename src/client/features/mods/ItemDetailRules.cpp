#include "client/features/mods/ItemDetailRules.hpp"
#include "client/systems/multiplayer/NbtJson.hpp"
#include "network/java/JavaProtocol.hpp"
#include "util/Nbt.hpp"
#include "util/Strings.hpp"
#include "world/item/Items.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <utility>

namespace perlin::mods {
    namespace {
        constexpr size_t kMaxStacks = 1024;

        // One payload of the big-endian NBT that Java writes.
        bool ReadJava(java::Reader& in, uint8_t type, nbt::Value& out, int depth) {
            if (depth > 32 || type > nbt::LongArray)
                return false;
            out.type = static_cast<nbt::Tag>(type);
            const auto text = [&] {
                const auto raw = in.Raw(in.U16());
                return std::string(raw.begin(), raw.end());
            };
            switch (type) {
            case nbt::Byte:
                out.integer = static_cast<int8_t>(in.U8());
                break;
            case nbt::Short:
                out.integer = static_cast<int16_t>(in.U16());
                break;
            case nbt::Int:
                out.integer = static_cast<int32_t>(in.U32());
                break;
            case nbt::Long:
                out.integer = static_cast<int64_t>(in.U64());
                break;
            case nbt::Float:
                out.real = in.F32();
                break;
            case nbt::Double:
                out.real = in.F64();
                break;
            case nbt::String:
                out.text = text();
                break;
            case nbt::ByteArray: {
                const auto raw = in.Raw(in.U32());
                out.bytes.assign(raw.begin(), raw.end());
                break;
            }
            case nbt::IntArray:
            case nbt::LongArray: {
                const uint32_t count = in.U32();
                if (count > in.Remaining() / (type == nbt::IntArray ? 4 : 8))
                    return false;
                for (uint32_t i = 0; i < count; ++i)
                    out.numbers.push_back(type == nbt::IntArray ? static_cast<int32_t>(in.U32())
                                                                : static_cast<int64_t>(in.U64()));
                break;
            }
            case nbt::List: {
                const uint8_t element = in.U8();
                const uint32_t count = in.U32();
                if (!in.ok || element > nbt::LongArray || count > in.Remaining() || (!element && count))
                    return false;
                out.listType = static_cast<nbt::Tag>(element);
                out.list.resize(count);
                for (nbt::Value& entry : out.list)
                    if (!ReadJava(in, element, entry, depth + 1))
                        return false;
                break;
            }
            case nbt::Compound:
                for (;;) {
                    const uint8_t child = in.U8();
                    if (!in.ok)
                        return false;
                    if (child == nbt::End)
                        break;
                    std::string name = text();
                    nbt::Value value;
                    if (!ReadJava(in, child, value, depth + 1))
                        return false;
                    out.compound.push_back({std::move(name), std::move(value)});
                }
                break;
            default:
                return false;
            }
            return in.ok;
        }

        const json::Value* Get(const json::Value* from, std::string_view key) {
            return from && from->IsObject() ? from->Find(std::string(key)) : nullptr;
        }
        const json::Value* Get(const json::Value& from, std::initializer_list<std::string_view> keys) {
            for (const auto key : keys)
                if (const auto* found = Get(&from, key))
                    return found;
            return nullptr;
        }
        // Single bytes can come as booleans.
        int32_t Whole(const json::Value* value, int32_t fallback = 0) {
            if (!value)
                return fallback;
            if (value->IsBool())
                return value->BoolOr() ? 1 : 0;
            if (!value->IsNumber())
                return fallback;
            const double number = value->NumberOr(fallback);
            constexpr double low = std::numeric_limits<int32_t>::min(),
                             high = std::numeric_limits<int32_t>::max();
            return number >= low && number <= high ? static_cast<int32_t>(number) : fallback;
        }
        std::string Text(const json::Value* value) {
            return value && value->IsString() ? value->StringOrEmpty() : std::string{};
        }
        int32_t Count(const json::Value* list) {
            return list && list->IsArray() ? static_cast<int32_t>(list->ArrayOrEmpty().size()) : -1;
        }

        std::vector<abi::BannerLayer> ReadLayers(const json::Value* list) {
            std::vector<abi::BannerLayer> layers;
            if (list && list->IsArray())
                for (const auto& layer : list->ArrayOrEmpty())
                    if (layers.size() < 64)
                        layers.push_back({Text(Get(&layer, "Pattern")), Whole(Get(&layer, "Color"))});
            return layers;
        }

        struct Food {
            std::string_view name;
            int nutrition;
            float saturation;
        };
        constexpr auto kFoods = std::to_array<Food>({
            {"apple", 4, 2.4f},
            {"baked_potato", 5, 6.0f},
            {"beef", 3, 1.8f},
            {"beetroot", 1, 1.2f},
            {"beetroot_soup", 6, 7.2f},
            {"bread", 5, 6.0f},
            {"carrot", 3, 3.6f},
            {"chicken", 2, 1.2f},
            {"chorus_fruit", 4, 2.4f},
            {"cod", 2, 0.4f},
            {"cooked_beef", 8, 12.8f},
            {"cooked_chicken", 6, 7.2f},
            {"cooked_cod", 5, 6.0f},
            {"cooked_mutton", 6, 9.6f},
            {"cooked_porkchop", 8, 12.8f},
            {"cooked_rabbit", 5, 6.0f},
            {"cooked_salmon", 6, 9.6f},
            {"cookie", 2, 0.4f},
            {"dried_kelp", 1, 0.6f},
            {"enchanted_golden_apple", 4, 9.6f},
            {"glow_berries", 2, 0.4f},
            {"golden_apple", 4, 9.6f},
            {"golden_carrot", 6, 14.4f},
            {"honey_bottle", 6, 1.2f},
            {"melon_slice", 2, 1.2f},
            {"mushroom_stew", 6, 7.2f},
            {"mutton", 2, 1.2f},
            {"poisonous_potato", 2, 1.2f},
            {"porkchop", 3, 1.8f},
            {"potato", 1, 0.6f},
            {"pufferfish", 1, 0.2f},
            {"pumpkin_pie", 8, 4.8f},
            {"rabbit", 3, 1.8f},
            {"rabbit_stew", 10, 12.0f},
            {"rotten_flesh", 4, 0.8f},
            {"salmon", 2, 0.4f},
            {"spider_eye", 2, 3.2f},
            {"suspicious_stew", 6, 7.2f},
            {"sweet_berries", 2, 0.4f},
            {"tropical_fish", 1, 0.2f},
        });

        // How long an item keeps a furnace burning.
        int FuelTicks(std::string_view name) {
            constexpr std::pair<std::string_view, int> kFuels[] = {
                {"lava_bucket", 20000}, {"coal_block", 16000}, {"dried_kelp_block", 4000},
                {"blaze_rod", 2400},    {"coal", 1600},        {"charcoal", 1600},
                {"stick", 100},         {"bamboo", 50},        {"crafting_table", 300},
                {"bookshelf", 300},     {"chest", 300},        {"trapped_chest", 300},
                {"ladder", 300},        {"bow", 300},          {"fishing_rod", 300}};
            for (const auto& [id, ticks] : kFuels)
                if (name == id)
                    return ticks;
            constexpr std::string_view kNoFire[] = {"crimson_", "warped_", "stripped_crimson_",
                                                    "stripped_warped_"};
            if (std::ranges::any_of(kNoFire, [&](auto prefix) {
                    return name.starts_with(prefix);
                }))
                return 0;
            if (name.ends_with("_planks") || name.ends_with("_log") || name.ends_with("_wood"))
                return 300;
            if (name.ends_with("_sapling"))
                return 100;
            constexpr std::string_view kWooden[] = {"wooden_sword", "wooden_pickaxe", "wooden_axe",
                                                    "wooden_shovel", "wooden_hoe"};
            return std::ranges::contains(kWooden, name) ? 200 : 0;
        }

        // Damage of a hit in the tooltip of the game.
        float AttackDamage(const items::ItemDefinition& rules) {
            using items::Material;
            using items::ToolKind;
            const auto tier = [&]() -> int {
                switch (rules.material) {
                case Material::Stone:
                case Material::Copper:
                    return 1;
                case Material::Iron:
                    return 2;
                case Material::Diamond:
                    return 3;
                case Material::Netherite:
                    return 4;
                default:
                    return 0;
                }
            }();
            switch (rules.tool) {
            case ToolKind::Sword:
                return static_cast<float>(4 + tier);
            case ToolKind::Axe: {
                constexpr std::array<float, 5> kAxe{7, 9, 9, 9, 10};
                return kAxe[static_cast<size_t>(tier)];
            }
            case ToolKind::Pickaxe:
                return static_cast<float>(2 + tier);
            case ToolKind::Shovel:
                return 2.5f + static_cast<float>(tier);
            case ToolKind::Hoe:
                return 1;
            case ToolKind::Trident:
                return 9;
            case ToolKind::Mace:
                return 6;
            default:
                return 0;
            }
        }
    }

    std::optional<std::vector<uint8_t>> NetworkTag(std::span<const uint8_t> tag, bool java) {
        nbt::Value root;
        if (tag.empty())
            return std::nullopt;
        if (java) {
            java::Reader in{tag};
            if (in.U8() != nbt::Compound)
                return std::nullopt;
            in.Raw(in.U16());
            if (!ReadJava(in, nbt::Compound, root, 0))
                return std::nullopt;
        } else {
            size_t used = 0;
            if (!nbt::Read(tag, nbt::Encoding::LittleEndian, root, nullptr, &used) || used != tag.size()) {
                root = {};
                if (!nbt::Read(tag, nbt::Encoding::Network, root))
                    return std::nullopt;
            }
        }
        std::vector<uint8_t> out;
        nbt::Write(root, nbt::Encoding::Network, out);
        return out;
    }

    json::Value TagJson(const std::vector<uint8_t>& networkTag) {
        json::Value out;
        return NetworkNbtToJson(networkTag, out) && out.IsObject() ? out : json::Value::MakeObject();
    }

    std::vector<abi::ContainerStack> ReadStacks(const json::Value* list) {
        std::vector<abi::ContainerStack> stacks;
        if (!list || !list->IsArray())
            return stacks;
        int32_t index = 0;
        for (const auto& entry : list->ArrayOrEmpty()) {
            const int32_t place = index++;
            if (stacks.size() >= kMaxStacks)
                break;
            std::string name = Text(Get(entry, {"Name", "id", "name"}));
            if (name.empty())
                continue;
            abi::ContainerStack stack;
            stack.slot = Whole(Get(entry, {"Slot"}), place);
            stack.item.name = name.contains(':') ? std::move(name) : "minecraft:" + name;
            stack.item.count = Whole(Get(entry, {"Count"}), 1);
            stack.item.aux = Whole(Get(entry, {"Damage"}));
            if (const auto* tag = Get(entry, {"tag"})) {
                stack.item.damage = Whole(Get(tag, "Damage"));
                stack.item.customName = Text(Get(Get(tag, "display"), "Name"));
                const auto* enchants = Get(*tag, {"ench", "Enchantments", "StoredEnchantments"});
                stack.item.enchanted = Count(enchants) > 0;
                if (enchants && enchants->IsArray())
                    for (const auto& enchant : enchants->ArrayOrEmpty())
                        if (const auto* id = Get(&enchant, "id"); id && id->IsNumber())
                            stack.item.enchants.emplace_back(Whole(id), Whole(Get(&enchant, "lvl"), 1));
            }
            if (stack.item.count > 0)
                stacks.push_back(std::move(stack));
        }
        return stacks;
    }

    void ReadTagDetails(const json::Value& tag, abi::ItemDetails& out) {
        if (!tag.IsObject())
            return;
        for (const auto& [name, value] : tag.ObjectOrEmpty())
            out.components.push_back(name);
        std::ranges::sort(out.components);
        out.nbtTags = static_cast<uint32_t>(out.components.size());
        out.repairCost = Whole(Get(&tag, "RepairCost"));
        out.unbreakable = Whole(Get(&tag, "Unbreakable")) != 0;
        if (const auto* trim = Get(&tag, "Trim")) {
            out.trimPattern = Text(Get(*trim, {"Pattern", "pattern"}));
            out.trimMaterial = Text(Get(*trim, {"Material", "material"}));
        }
        // Java keeps what belongs to the block in a tag of its own.
        const auto* block = Get(&tag, "BlockEntityTag");
        out.banner = ReadLayers(Get(block ? *block : tag, {"Patterns"}));
        const auto* stacks = Get(tag, {"storage_item_component_content", "Items", "ChargedProjectiles"});
        if (!stacks)
            stacks = Get(block, "Items");
        out.contents = ReadStacks(stacks);
        if (const auto* charged = Get(&tag, "chargedItem"); charged && out.contents.empty()) {
            json::Value list = json::Value::MakeArray();
            list.Push(*charged);
            out.contents = ReadStacks(&list);
        }
        out.bees = Count(block ? Get(block, "Bees") : Get(&tag, "Occupants"));
        if (const auto* honey = Get(Get(&tag, "BlockStateTag"), "honey_level")) {
            const std::string level = Text(honey);
            out.honey = level.size() == 1 && std::isdigit(static_cast<unsigned char>(level[0]))
                            ? level[0] - '0'
                            : Whole(honey, -1);
        }
        out.bookPages = Count(Get(&tag, "pages"));
        if (out.canPlaceOn.empty())
            if (const auto* blocks = Get(&tag, "CanPlaceOn"); blocks && blocks->IsArray())
                for (const auto& name : blocks->ArrayOrEmpty())
                    if (name.IsString() && out.canPlaceOn.size() < 256)
                        out.canPlaceOn.push_back(name.StringOrEmpty());
    }

    abi::BlockEntityDetails ReadBlockEntity(const json::Value& nbt) {
        abi::BlockEntityDetails out;
        if (!nbt.IsObject())
            return out;
        out.found = true;
        out.type = Text(Get(&nbt, "id"));
        out.customName = Text(Get(&nbt, "CustomName"));
        if (const auto* items = Get(&nbt, "Items"); items && items->IsArray()) {
            out.itemsKnown = true;
            out.items = ReadStacks(items);
        }
        out.command = Text(Get(&nbt, "Command"));
        out.commandOutput = Text(Get(&nbt, "LastOutput"));
        const auto side = [&](const json::Value* face) {
            std::string text = Text(Get(face, "Text"));
            if (text.empty())
                return;
            for (size_t start = 0;;) {
                const size_t end = text.find('\n', start);
                out.text.push_back(text.substr(start, end - start));
                if (end == std::string::npos)
                    break;
                start = end + 1;
            }
        };
        side(Get(&nbt, "FrontText") ? Get(&nbt, "FrontText") : &nbt);
        side(Get(&nbt, "BackText"));
        out.bees = Count(Get(nbt, {"Occupants", "Bees"}));
        out.banner = ReadLayers(Get(&nbt, "Patterns"));
        out.note = Whole(Get(&nbt, "note"), -1);
        return out;
    }

    std::string ItemId(std::string_view name) {
        if (name.empty() || name.size() > 128 || std::ranges::any_of(name, [](unsigned char c) {
                return !(std::isalnum(c) || c == '_' || c == ':' || c == '.' || c == '-' || c == '/');
            }))
            return {};
        return name.contains(':') ? std::string(name) : "minecraft:" + std::string(name);
    }

    abi::ItemTraits TraitsOf(std::string_view id, const items::ItemDefinition& rules) {
        using items::Material;
        using items::ToolKind;
        using items::UseKind;
        constexpr std::array<const char*, 11> kMaterials{"",        "wooden",    "stone",   "copper",
                                                         "iron",    "golden",    "diamond", "netherite",
                                                         "leather", "chainmail", "turtle"};
        constexpr std::array<const char*, 11> kUses{
            "", "eat", "drink", "bow", "crossbow", "trident", "spear", "shield", "spyglass", "brush", "horn"};
        abi::ItemTraits out;
        const std::string_view name = str::StripNamespace(id);
        if (rules.tool <= ToolKind::Sword)
            out.tool = static_cast<abi::Tool>(rules.tool);
        out.material = kMaterials[std::min(static_cast<size_t>(rules.material), kMaterials.size() - 1)];
        out.armorSlot = static_cast<int32_t>(rules.armorSlot);
        out.armor = rules.armorPoints;
        if (rules.armorSlot != items::ArmorSlot::None)
            out.toughness = rules.material == Material::Netherite ? 3.0f
                            : rules.material == Material::Diamond ? 2.0f
                                                                  : 0.0f;
        out.attack = AttackDamage(rules);
        out.use = kUses[std::min(static_cast<size_t>(rules.useKind), kUses.size() - 1)];
        out.useTicks = rules.useTicks;
        const auto food = std::ranges::find(kFoods, name, &Food::name);
        const bool eats = rules.useKind == UseKind::Eat || rules.useKind == UseKind::Drink;
        if (food != kFoods.end() && eats) {
            out.nutrition = food->nutrition;
            out.saturation = food->saturation;
        }
        out.rarity = static_cast<int32_t>(rules.rarity);
        out.offhand = rules.allowedInOffhand;
        out.fuelTicks = FuelTicks(name);

        const auto tag = [&](std::string text) {
            out.tags.push_back("minecraft:" + std::move(text));
        };
        constexpr std::array<const char*, 7> kTools{"",       "is_pickaxe", "is_axe",  "is_shovel",
                                                    "is_hoe", "is_shears",  "is_sword"};
        if (rules.tool != ToolKind::None && rules.tool <= ToolKind::Sword) {
            tag(kTools[static_cast<size_t>(rules.tool)]);
            if (rules.tool != ToolKind::Shears && rules.material != Material::None) {
                tag("is_tool");
                tag(out.material + "_tier");
            }
        }
        if (rules.armorSlot != items::ArmorSlot::None && rules.armorPoints > 0)
            tag("is_armor");
        if (food != kFoods.end() && eats)
            tag("is_food");
        for (const std::string_view family : {"planks", "log", "wool"})
            if (name.ends_with("_" + std::string(family)))
                tag(family == "log" ? "logs" : std::string(family));
        return out;
    }

    std::string EnchantmentKey(std::string_view label) {
        std::string key(label);
        for (char& c : key)
            c = c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return key;
    }
}
