#include "client/features/mods/LocalForms.hpp"

#include <gtest/gtest.h>

namespace perlin {

    namespace {
        const auto kIcon = [](const abi::Item& item) {
            return item.name + ";0";
        };

        json::Value Json(const abi::LocalForm& form) {
            json::Value out;
            std::string error;
            EXPECT_TRUE(json::Value::Parse(mods::LocalFormJson(form, kIcon), out, error)) << error;
            return out;
        }

        int Pressed(const abi::LocalForm& form, const std::string& answer) {
            return mods::LocalFormAnswer(form, &answer).button;
        }
    }

    TEST(LocalForm, MenuAnswersCountDisabledButtons) {
        abi::LocalForm form{.id = "menu", .title = "Title"};
        form.buttons = {
            {.text = "a", .enabled = false}, {.text = "b"}, {.text = "c", .enabled = false}, {.text = "d"}};
        ASSERT_TRUE(mods::ValidLocalForm(form));
        EXPECT_EQ(Json(form).Find("elements")->ArrayOrEmpty().size(), 4u);
        EXPECT_EQ(Pressed(form, "0"), 1);
        EXPECT_EQ(Pressed(form, "1"), 3);
        EXPECT_TRUE(mods::LocalFormAnswer(form, nullptr).closed);
    }

    TEST(LocalForm, MessageHasTwoButtons) {
        abi::LocalForm form{.id = "m", .kind = abi::LocalFormKind::Message};
        form.buttons = {{.text = "Yes"}};
        EXPECT_FALSE(mods::ValidLocalForm(form));
        form.buttons.push_back({.text = "No"});
        ASSERT_TRUE(mods::ValidLocalForm(form));
        EXPECT_EQ(Pressed(form, "true"), 0);
        EXPECT_EQ(Pressed(form, "false"), 1);
    }

    TEST(LocalForm, CustomReturnsEveryField) {
        abi::LocalForm form{.id = "c", .kind = abi::LocalFormKind::Custom, .body = "Hello"};
        form.fields = {
            {.kind = abi::FormElement::Label, .label = "x"},
            {.kind = abi::FormElement::Toggle, .label = "t"},
            {.kind = abi::FormElement::Input, .label = "i"},
            {.kind = abi::FormElement::Slider, .label = "s", .low = 1, .high = 5, .step = 0.5, .number = 9},
            {.kind = abi::FormElement::Dropdown, .label = "d", .choices = {"a", "b"}}};
        const json::Value json = Json(form);
        EXPECT_EQ(json.Find("content")->ArrayOrEmpty()[4].Find("default")->NumberOr(), 5);
        const std::string answer = R"([null,null,true,"hi",2.5,1])";
        const auto event = mods::LocalFormAnswer(form, &answer);
        ASSERT_EQ(event.fields.size(), 5u);
        EXPECT_FALSE(event.closed);
        EXPECT_TRUE(event.fields[1].enabled);
        EXPECT_EQ(event.fields[2].text, "hi");
        EXPECT_EQ(event.fields[3].number, 2.5);
        EXPECT_EQ(event.fields[4].number, 1);
    }

    TEST(LocalForm, ChestHasOneCellPerSlot) {
        abi::LocalForm form{.id = "chest", .kind = abi::LocalFormKind::Chest, .rows = 2};
        form.slots = {{.slot = 11, .item = {.name = "minecraft:bow", .count = 3}},
                      {.slot = 0, .image = "textures/ui/icon"}};
        ASSERT_TRUE(mods::ValidLocalForm(form));
        const json::Value json = Json(form);
        const auto& cells = json.Find("elements")->ArrayOrEmpty();
        ASSERT_EQ(cells.size(), 18u);
        EXPECT_EQ(cells[11].Find("image")->Find("data")->StringOrEmpty(), "minecraft:bow;0");
        EXPECT_EQ(cells[11].Find("text")->StringOrEmpty(), "3");
        EXPECT_EQ(cells[0].Find("image")->Find("type")->StringOrEmpty(), "path");
        EXPECT_EQ(cells[5].Find("image"), nullptr);
        EXPECT_FALSE(json.Find("packLayout")->BoolOr(true));
        EXPECT_EQ(Pressed(form, "11"), 11);
        form.slots.push_back({.slot = 18});
        EXPECT_FALSE(mods::ValidLocalForm(form));
    }
}
