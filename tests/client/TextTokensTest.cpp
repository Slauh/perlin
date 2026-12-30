#include "client/systems/text/TextTokens.hpp"

#include <gtest/gtest.h>

namespace {
    using namespace perlin;
    using ui::ExpandTextTokens;
    using ui::TextTokenInput;

    TextTokenInput Input(InputDevice device) {
        TextTokenInput input;
        input.device = device;
        return input;
    }

    TEST(TextTokens, ShowsTheKeyOfAnAction) {
        TextTokenInput input = Input(InputDevice::Mouse);
        EXPECT_EQ(ExpandTextTokens("Hold :_input_key.forward: to walk", input), "Hold W to walk");
        EXPECT_EQ(ExpandTextTokens(":_input_key.jump::_input_key.sneak:", input), "SPACESHIFT");
        EXPECT_EQ(ExpandTextTokens(":_input_key.attack:", input), "\xEE\x81\xA0");
        EXPECT_EQ(ExpandTextTokens(":_input_key.hotbar.4:", input), "4");
        input.keys[static_cast<size_t>(Action::Forward)] = Binding::KeyboardKey('I');
        EXPECT_EQ(ExpandTextTokens(":_input_key.forward:", input), "I") << "follows the player's own key";
        EXPECT_EQ(ExpandTextTokens(":_input_key.nothing:", input), "Unassigned");
    }

    TEST(TextTokens, FollowsTheDevice) {
        EXPECT_EQ(ExpandTextTokens(":_input_key.jump:", Input(InputDevice::Gamepad)), "\xEE\x80\x80");
        EXPECT_EQ(ExpandTextTokens(":_input_key.jump:", Input(InputDevice::Touch)), "\xEE\x82\x84");
    }

    TEST(TextTokens, ShowsNamedSymbols) {
        EXPECT_EQ(ExpandTextTokens("5 :heart:", Input(InputDevice::Mouse)), "5 \xEE\x84\x8C");
        EXPECT_EQ(ExpandTextTokens(":_gamepad_face_button_down:", Input(InputDevice::Mouse)), "\xEE\x80\x80");
    }

    TEST(TextTokens, LeavesOtherTextAlone) {
        const TextTokenInput input = Input(InputDevice::Mouse);
        for (const char* text :
             {"", ":", "::", "12:30:45", "a: b: c", ":unknown_name:", "http://example.test:80/"})
            EXPECT_EQ(ExpandTextTokens(text, input), text);
        EXPECT_EQ(ExpandTextTokens("12:30:heart:", input), "12:30\xEE\x84\x8C")
            << "a closing colon opens the next name";
        TextTokenInput java = input;
        java.enabled = false;
        EXPECT_EQ(ExpandTextTokens(":heart:", java), ":heart:");
    }

    TEST(TextTokens, CountsChanges) {
        TextTokenInput input;
        ui::SetTextTokenInput(input);
        const auto before = ui::TextTokenRevision();
        ui::SetTextTokenInput(input);
        EXPECT_EQ(ui::TextTokenRevision(), before);
        input.keys[static_cast<size_t>(Action::Jump)] = Binding::KeyboardKey('J');
        ui::SetTextTokenInput(input);
        EXPECT_NE(ui::TextTokenRevision(), before);
        EXPECT_EQ(ExpandTextTokens(":_input_key.jump:"), "J");
        ui::SetTextTokenInput({});
    }

    TEST(TextTokens, AnotherDeviceOnlyCountsWhenALabelNamesAControl) {
        // Other controls leave no label behind that names one.
        TextTokenInput input = Input(InputDevice::Mouse);
        input.keys[static_cast<size_t>(Action::Jump)] = Binding::KeyboardKey('J');
        ui::SetTextTokenInput(input);
        const auto before = ui::TextTokenRevision();
        EXPECT_EQ(ExpandTextTokens("5 :heart:"), "5 \xEE\x84\x8C");
        input.device = InputDevice::Touch;
        ui::SetTextTokenInput(input);
        EXPECT_EQ(ui::TextTokenRevision(), before);
        EXPECT_EQ(ExpandTextTokens(":_input_key.jump:"), "\xEE\x82\x84");
        input.device = InputDevice::Mouse;
        ui::SetTextTokenInput(input);
        EXPECT_NE(ui::TextTokenRevision(), before);
        ui::SetTextTokenInput({});
    }
}
