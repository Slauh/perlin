#include "client/screen/screens/inventory/RecipeBook.hpp"

#include "client/screen/screens/inventory/CreativeCatalogView.hpp"
#include "client/screen/screens/inventory/windows/WindowDrawing.hpp"
#include "client/systems/multiplayer/GameSession.hpp"
#include "client/systems/multiplayer/HudItemConvert.hpp"
#include "client/systems/sprites/UiAssets.hpp"
#include "util/Strings.hpp"

#include <algorithm>
#include <array>
#include <unordered_set>

namespace perlin::ui {
    namespace {
        constexpr auto refreshInterval = std::chrono::milliseconds(300);
        constexpr int columns = 5, rows = 4, perPage = columns * rows;
        constexpr int width = 147;
        // In the order of creative::kTabCategories.
        constexpr std::array<std::string_view, 4> tabNames{"construction", "equipment", "items", "nature"};

        constexpr int BookLeft(int guiW) {
            return (guiW - width) / 2 - 86;
        }
    }

    bool RecipeBook::NeedsRecipes(TimePoint now) const {
        return now - refreshed > refreshInterval;
    }

    bool RecipeBook::ValidTab(std::string_view tab) {
        return tab.empty() || std::ranges::contains(tabNames, tab);
    }

    void RecipeBook::SetRecipes(std::vector<session::RecipeEntry> recipes, TimePoint now,
                                const GameSession* live) {
        if (!search.empty()) {
            const std::string wanted = str::Lower(search);
            std::erase_if(recipes, [&](const auto& recipe) {
                return !str::Lower(recipe.out.name).contains(wanted) &&
                       !str::Lower(UiAssets::Instance().ItemName(recipe.out.name, recipe.out.aux))
                            .contains(wanted);
            });
        }
        // Java servers send no list of the tabs.
        if (const auto* catalog = live ? &live->Carried().creative : nullptr;
            !tab.empty() && catalog && !catalog->items.empty()) {
            const int category = creative::kTabCategories[static_cast<size_t>(
                std::ranges::find(tabNames, tab) - tabNames.begin())];
            std::unordered_set<std::string> members;
            for (const auto& item : catalog->items)
                if (item.group >= 0 && static_cast<size_t>(item.group) < catalog->groups.size() &&
                    catalog->groups[static_cast<size_t>(item.group)].category == category)
                    members.insert(item.info.name);
            std::erase_if(recipes, [&](const auto& recipe) {
                return !members.contains(recipe.out.name);
            });
        }
        std::ranges::stable_partition(recipes, &session::RecipeEntry::craftable);
        if (onlyCraftable)
            std::erase_if(recipes, [](const auto& recipe) {
                return !recipe.craftable;
            });
        entries = std::move(recipes);
        refreshed = now;
    }

    void RecipeBook::Show(InventoryView& view) {
        const int count = static_cast<int>(entries.size());
        view.bookPages = std::max(1, (count + perPage - 1) / perPage);
        page = std::clamp(page, 0, view.bookPages - 1);
        view.bookPage = page;
        for (int i = page * perPage; i < std::min(count, (page + 1) * perPage); ++i) {
            const auto& entry = entries[static_cast<size_t>(i)];
            view.recipes.push_back({perlin::ToHudItem(entry.out), entry.craftable, entry.index});
        }
    }

    bool RecipeBook::Press(ControlRef control, const InventoryView& view, GameSession& live) {
        switch (control.kind) {
        case ControlKind::PreviousRecipes:
            --page;
            return true;
        case ControlKind::NextRecipes:
            ++page;
            return true;
        case ControlKind::Recipe:
            if (static_cast<size_t>(control.index) < view.recipes.size())
                live.Inventory().FillRecipe(view.recipes[static_cast<size_t>(control.index)].index);
            return true;
        default:
            return false;
        }
    }

    void DrawRecipeBook(SceneBuilder& b, const InventoryView& view, int guiW, int top) {
        const int left = BookLeft(guiW);
        kit::Begin(b, static_cast<float>(left), static_cast<float>(top), width, 166, {}, "bookpanel", "2");
        AddSprite(b, "ui_recipe_book.png", 0, 0, width, 166, 0, 0);
        b.End();
        for (int i = 0; i < static_cast<int>(view.recipes.size()); ++i) {
            const RecipeCard& card = view.recipes[static_cast<size_t>(i)];
            kit::Begin(b, static_cast<float>(left + 11 + i % columns * 25),
                       static_cast<float>(top + 31 + i / columns * 25), 25, 25, "rc", {}, "3")
                .target = ControlRef{ControlKind::Recipe, i};
            AddSprite(b, "ui_recipe_slots.png", card.craftable ? 0 : 25, 0, 25, 25, 0, 0);
            kit::Item(b, 4, 4, 16, 16, card.out.Key(), "4");
            if (card.out.count > 1)
                kit::Label(b, 3, 13, 19, "cnt", kit::Plain(std::to_string(card.out.count)), "6");
            b.End();
        }
        if (view.bookPage > 0)
            DrawPageArrow(b, left + 38, top + 137, {ControlKind::PreviousRecipes}, false);
        if (view.bookPage + 1 < view.bookPages)
            DrawPageArrow(b, left + 93, top + 137, {ControlKind::NextRecipes}, true);
        kit::Label(b, static_cast<float>(left + 54), static_cast<float>(top + 141), 0, "label",
                   kit::Plain(std::to_string(view.bookPage + 1) + "/" + std::to_string(view.bookPages)), "6");
    }

    void DrawRecipeBookButton(SceneBuilder& b, glm::ivec2 at) {
        kit::Begin(b, static_cast<float>(at.x), static_cast<float>(at.y), 20, 18, "rbtn", {}, "6").target =
            ControlRef{ControlKind::RecipeBook};
        kit::Begin(b, 0, 0, 0, 0, "rn");
        AddSprite(b, "ui_recipe_button.png", 0, 0, 20, 18, 0, 0);
        b.End();
        kit::Begin(b, 0, 0, 0, 0, "rh");
        AddSprite(b, "ui_recipe_button.png", 0, 18, 20, 18, 0, 0);
        b.End();
        b.End();
    }

    bool OverRecipeBook(const InventoryView& view, float x, int guiW) {
        const auto left = static_cast<float>(BookLeft(guiW));
        return view.bookOpen && x >= left && x < left + width;
    }
}
