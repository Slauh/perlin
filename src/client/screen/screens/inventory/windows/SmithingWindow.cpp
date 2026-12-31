#include "client/screen/screens/inventory/windows/WindowDrawing.hpp"

#include "client/systems/i18n/Lang.hpp"
#include "world/item/ArmorTrim.hpp"

#include <algorithm>
#include <array>
#include <span>

namespace perlin::ui {
    namespace {
        // The columns of ui_smithing_hints.png.
        enum Hint {
            TrimTemplate,
            UpgradeTemplate,
            Helmet,
            Chestplate,
            Leggings,
            Boots,
            Sword,
            Pickaxe,
            Axe,
            Shovel,
            Hoe,
            Ingot,
            Redstone,
            Lapis,
            Quartz,
            Diamond,
            Emerald,
            Amethyst
        };
        enum class Template { None, Trim, Upgrade };

        constexpr int templates[]{TrimTemplate, UpgradeTemplate};
        constexpr int armor[]{Helmet, Chestplate, Leggings, Boots};
        constexpr int equipment[]{Helmet, Sword, Chestplate, Pickaxe, Leggings, Axe, Boots, Hoe, Shovel};
        constexpr int netherite[]{Ingot};
        constexpr int materials[]{Ingot, Redstone, Lapis, Quartz, Diamond, Emerald, Amethyst};

        std::string Text(const std::string& key, const char* fallback) {
            return i18n::TrOr(("container.smithing_table." + key).c_str(), fallback);
        }

        class SmithingWindow final : public InventoryWindow {
        public:
            explicit SmithingWindow(SlotRef result) : result(result) {}

            glm::ivec2 SlotAt(SlotRef slot) const override {
                return {slot == result ? 97 : 7 + slot.index * 18, 47};
            }
            void DrawBackground(SceneBuilder& b, const InventoryView&) const override {
                AddSprite(b, "ui_smithing.png", 0, 0, 176, 166, 0, 0);
            }
            void DrawContents(SceneBuilder& b, const InventoryView& view, glm::ivec2 panel) const override {
                DrawText(b, panel.x + 44, panel.y + 15, view.title);
                for (int i = 0; i < inventory::kSmithingSlots; ++i) {
                    const auto hints = HintsOf(i, view);
                    const auto step = static_cast<size_t>(view.hintStep);
                    DrawSlot(b, view, panel, Input(i),
                             hints.empty() ? SlotArt{}
                                           : SlotArt{.icon = "ui_smithing_hints.png",
                                                     .iconColumn = hints[step % hints.size()]});
                }
                DrawSlot(b, view, panel, result);
                if (Fails(view)) {
                    kit::Begin(b, static_cast<float>(panel.x + 65), static_cast<float>(panel.y + 46), 28, 21,
                               {}, {}, "3")
                        .target = ControlRef{ControlKind::SmithingError};
                    AddSprite(b, "ui_smithing_error.png", 0, 0, 28, 21, 0, 0);
                    b.End();
                }
                DrawInventoryLabel(b, panel);
                DrawPlayerSlots(b, view, panel);
            }

            std::vector<TooltipLine> Tooltip(ControlRef control, const InventoryView&) const override {
                if (control.kind != ControlKind::SmithingError)
                    return {};
                return {{ErrorText()}};
            }
            std::string EmptySlotHint(SlotRef slot, const InventoryView& view) const override {
                if (slot.part != SlotPart::Container || slot == result)
                    return {};
                if (slot.index == inventory::kSmithingTemplate)
                    return Text("template_slot_tooltip", "Add Smithing Template");
                const auto kind = TemplateIn(view);
                if (kind == Template::None)
                    return {};
                const bool trim = kind == Template::Trim;
                if (slot.index == inventory::kSmithingBase)
                    return trim ? Text("input_slot_tooltip_armor_trim", "Add a piece of armor")
                                : Text("input_slot_tooltip_netherite", "Add Diamond armor, weapon, or tool");
                return trim ? Text("material_slot_tooltip_armor_trim", "Add ingot or crystal")
                            : Text("material_slot_tooltip_netherite", "Add Netherite Ingot");
            }
            bool CyclesHints() const override {
                return true;
            }
            const HudItem* StandItem(const InventoryView& view) const override {
                return ItemAt(view, result);
            }

            std::string PackScreen(const InventoryView&) const override {
                return "smithing_table.smithing_table_screen";
            }
            std::optional<SlotRef> PackSlot(std::string_view collection, int index) const override {
                if (const auto slot = PackSlotOf(collection))
                    return index == 0 ? slot : std::nullopt;
                return InventoryWindow::PackSlot(collection, index);
            }
            int PackSlotCount(std::string_view collection, const InventoryView& view) const override {
                return PackSlotOf(collection) ? 1 : InventoryWindow::PackSlotCount(collection, view);
            }
            std::optional<json::Value> PackBinding(std::string_view name,
                                                   const InventoryView& view) const override {
                const auto kind = TemplateIn(view);
                const auto empty = [&](int slot) {
                    return Empty(view, Input(slot));
                };
                if (name == "#cross_out_icon")
                    return json::Value(Fails(view));
                if (name == "#no_result_arrow_tooltip")
                    return json::Value(ErrorText());
                if (name == "#show_input_overlay_templates")
                    return json::Value(empty(inventory::kSmithingTemplate));
                if (name == "#show_input_overlay_armors")
                    return json::Value(kind == Template::Trim && empty(inventory::kSmithingBase));
                if (name == "#show_input_overlay_armors_and_tools")
                    return json::Value(kind == Template::Upgrade && empty(inventory::kSmithingBase));
                if (name == "#show_material_overlay_all")
                    return json::Value(kind == Template::Trim && empty(inventory::kSmithingAddition));
                if (name == "#show_material_overlay_ingot")
                    return json::Value(kind == Template::Upgrade && empty(inventory::kSmithingAddition));
                if (name == "#close_button_visible")
                    return json::Value(true);
                return std::nullopt;
            }

        private:
            static SlotRef Input(int slot) {
                return {SlotPart::Container, slot};
            }
            static bool Empty(const InventoryView& view, SlotRef slot) {
                const HudItem* item = ItemAt(view, slot);
                return !item || item->Empty();
            }
            static std::string ErrorText() {
                return Text("arrow_tooltip_cannot_craft", "Item can't be upgraded this way");
            }
            // The template says what the other two slots take.
            static Template TemplateIn(const InventoryView& view) {
                const HudItem* item = ItemAt(view, Input(inventory::kSmithingTemplate));
                if (!item || item->Empty())
                    return Template::None;
                if (!TrimPatternOf(item->name).empty())
                    return Template::Trim;
                return item->name == "minecraft:netherite_upgrade_smithing_template" ? Template::Upgrade
                                                                                     : Template::None;
            }
            static std::span<const int> HintsOf(int slot, const InventoryView& view) {
                if (slot == inventory::kSmithingTemplate)
                    return templates;
                const auto kind = TemplateIn(view);
                if (kind == Template::None)
                    return {};
                if (slot == inventory::kSmithingBase)
                    return kind == Template::Trim ? std::span<const int>(armor) : equipment;
                return kind == Template::Trim ? std::span<const int>(materials) : netherite;
            }
            std::optional<SlotRef> PackSlotOf(std::string_view collection) const {
                if (collection == "smithing_table_template_items")
                    return Input(inventory::kSmithingTemplate);
                if (collection == "smithing_table_input_items")
                    return Input(inventory::kSmithingBase);
                if (collection == "smithing_table_material_items")
                    return Input(inventory::kSmithingAddition);
                if (collection == "smithing_table_result_items")
                    return result;
                return std::nullopt;
            }
            // Every slot is filled, but nothing comes out.
            bool Fails(const InventoryView& view) const {
                for (int slot = 0; slot < inventory::kSmithingSlots; ++slot)
                    if (Empty(view, Input(slot)))
                        return false;
                return Empty(view, result);
            }

            SlotRef result;
        };

        const SmithingWindow smithing{{SlotPart::Output}};
        // A Java menu numbers its result after the inputs.
        const SmithingWindow javaSmithing{{SlotPart::Container, inventory::kSmithingSlots}};
    }

    const InventoryWindow& smithingWindow = smithing;
    const InventoryWindow& javaSmithingWindow = javaSmithing;
}
