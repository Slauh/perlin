#include "client/systems/text/TextTokens.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <utility>

namespace perlin::ui {
    namespace {
        constexpr uint32_t kMouseLeft = 0xE060, kMouseRight = 0xE061, kMouseMiddle = 0xE062;
        constexpr std::string_view kUnassigned = "Unassigned";
        constexpr std::string_view kInputKey = "_input_key.";
        constexpr std::string_view kGamepad = "_gamepad_";
        constexpr size_t kLongestToken = 64;

        // Sorted by name.
        constexpr std::pair<std::string_view, uint16_t> kSymbols[] = {
            {"armor", 0xE101},
            {"camera", 0xE10D},
            {"code_builder_button", 0xE103},
            {"craftable_toggle_off", 0xE0A1},
            {"craftable_toggle_on", 0xE0A0},
            {"crafting_table", 0xE10A},
            {"furnace", 0xE10B},
            {"heart", 0xE10C},
            {"hollow_star", 0xE106},
            {"immersive_reader_button", 0xE104},
            {"light_mouse_button", 0xE073},
            {"light_mouse_left_button", 0xE070},
            {"light_mouse_middle_button", 0xE072},
            {"light_mouse_right_button", 0xE071},
            {"minecoin", 0xE102},
            {"mouse_button", 0xE063},
            {"mouse_left_button", 0xE060},
            {"mouse_middle_button", 0xE062},
            {"mouse_right_button", 0xE061},
            {"nbsp", 0xE0FF},
            {"ps4_bumper_left", 0xE024},
            {"ps4_bumper_right", 0xE025},
            {"ps4_dpad_down", 0xE02E},
            {"ps4_dpad_left", 0xE02D},
            {"ps4_dpad_right", 0xE02F},
            {"ps4_dpad_up", 0xE02C},
            {"ps4_face_button_down", 0xE020},
            {"ps4_face_button_left", 0xE022},
            {"ps4_face_button_right", 0xE021},
            {"ps4_face_button_up", 0xE023},
            {"ps4_left_stick_down", 0xE0D2},
            {"ps4_left_stick_left", 0xE0D1},
            {"ps4_left_stick_right", 0xE0D3},
            {"ps4_left_stick_up", 0xE0D0},
            {"ps4_right_stick_down", 0xE0D2},
            {"ps4_right_stick_left", 0xE0D1},
            {"ps4_right_stick_right", 0xE0D3},
            {"ps4_right_stick_up", 0xE0D0},
            {"ps4_select", 0xE028},
            {"ps4_start", 0xE029},
            {"ps4_stick_left", 0xE02A},
            {"ps4_stick_right", 0xE02B},
            {"ps4_trigger_left", 0xE026},
            {"ps4_trigger_right", 0xE027},
            {"shank", 0xE100},
            {"solid_star", 0xE107},
            {"switch_bumper_left", 0xE044},
            {"switch_bumper_right", 0xE045},
            {"switch_dpad_down", 0xE04E},
            {"switch_dpad_left", 0xE04D},
            {"switch_dpad_right", 0xE04F},
            {"switch_dpad_up", 0xE04C},
            {"switch_face_button_down", 0xE040},
            {"switch_face_button_left", 0xE042},
            {"switch_face_button_right", 0xE041},
            {"switch_face_button_up", 0xE043},
            {"switch_left_stick_down", 0xE0D2},
            {"switch_left_stick_left", 0xE0D1},
            {"switch_left_stick_right", 0xE0D3},
            {"switch_left_stick_up", 0xE0D0},
            {"switch_right_stick_down", 0xE0D2},
            {"switch_right_stick_left", 0xE0D1},
            {"switch_right_stick_right", 0xE0D3},
            {"switch_right_stick_up", 0xE0D0},
            {"switch_select", 0xE048},
            {"switch_start", 0xE049},
            {"switch_stick_left", 0xE04A},
            {"switch_stick_right", 0xE04B},
            {"switch_trigger_left", 0xE046},
            {"switch_trigger_right", 0xE047},
            {"tip_crosshair", 0xE017},
            {"tip_touch_back", 0xE057},
            {"tip_touch_fly_down", 0xE05D},
            {"tip_touch_fly_up", 0xE05C},
            {"tip_touch_forward", 0xE055},
            {"tip_touch_inventory", 0xE05B},
            {"tip_touch_jump", 0xE059},
            {"tip_touch_left", 0xE056},
            {"tip_touch_right", 0xE058},
            {"tip_touch_sneak", 0xE05A},
            {"tip_virtual_button_action_attack_or_destroy", 0xE015},
            {"tip_virtual_button_action_build_or_use", 0xE018},
            {"tip_virtual_button_dismount", 0xE01D},
            {"tip_virtual_button_fly_down", 0xE01C},
            {"tip_virtual_button_fly_up", 0xE01B},
            {"tip_virtual_button_jump", 0xE014},
            {"tip_virtual_button_sneak", 0xE019},
            {"tip_virtual_button_sprint", 0xE01A},
            {"tip_virtual_joystick", 0xE016},
            {"token", 0xE105},
            {"touch_back", 0xE082},
            {"touch_chat", 0xE08A},
            {"touch_fly_down", 0xE087},
            {"touch_fly_up", 0xE086},
            {"touch_forward", 0xE080},
            {"touch_jump", 0xE084},
            {"touch_left", 0xE081},
            {"touch_right", 0xE083},
            {"touch_sneak", 0xE085},
            {"touch_sprint", 0xE01A},
            {"touch_sprint_double_tap", 0xE064},
            {"touch_stop_flying", 0xE088},
            {"touch_virtual_joystick_back", 0xE08E},
            {"touch_virtual_joystick_forward", 0xE08C},
            {"touch_virtual_joystick_left", 0xE08D},
            {"touch_virtual_joystick_right", 0xE08F},
            {"wood_pickaxe", 0xE108},
            {"wood_sword", 0xE109},
            {"xbox_bumper_left", 0xE004},
            {"xbox_bumper_right", 0xE005},
            {"xbox_dpad_down", 0xE00E},
            {"xbox_dpad_left", 0xE00D},
            {"xbox_dpad_right", 0xE00F},
            {"xbox_dpad_up", 0xE00C},
            {"xbox_face_button_down", 0xE000},
            {"xbox_face_button_left", 0xE002},
            {"xbox_face_button_right", 0xE001},
            {"xbox_face_button_up", 0xE003},
            {"xbox_left_stick_down", 0xE0D2},
            {"xbox_left_stick_left", 0xE0D1},
            {"xbox_left_stick_right", 0xE0D3},
            {"xbox_left_stick_up", 0xE0D0},
            {"xbox_right_stick_down", 0xE0D2},
            {"xbox_right_stick_left", 0xE0D1},
            {"xbox_right_stick_right", 0xE0D3},
            {"xbox_right_stick_up", 0xE0D0},
            {"xbox_select", 0xE008},
            {"xbox_start", 0xE009},
            {"xbox_stick_left", 0xE00A},
            {"xbox_stick_right", 0xE00B},
            {"xbox_trigger_left", 0xE006},
            {"xbox_trigger_right", 0xE007},
        };
        static_assert(std::ranges::is_sorted(kSymbols, {}, &std::pair<std::string_view, uint16_t>::first));

        struct NamedAction {
            std::string_view name;
            Action action;
            uint16_t touch;
        };
        constexpr NamedAction kActions[] = {
            {"attack", Action::Attack, 0xE015},
            {"use", Action::Use, 0xE018},
            {"chat", Action::Chat, 0xE08A},
            {"drop", Action::Drop, 0},
            {"emote", Action::Emotes, 0xE089},
            {"jump", Action::Jump, 0xE084},
            {"sneak", Action::Sneak, 0xE085},
            {"sprint", Action::Sprint, 0xE01A},
            {"forward", Action::Forward, 0xE080},
            {"back", Action::Back, 0xE082},
            {"left", Action::Left, 0xE081},
            {"right", Action::Right, 0xE083},
            {"inventory", Action::Inventory, 0},
            {"togglePerspective", Action::CyclePerspective, 0},
            {"pickItem", Action::PickBlock, 0},
            {"command", Action::Command, 0},
            {"menuCancel", Action::MenuBack, 0},
            {"cycleItemLeft", Action::CycleItemLeft, 0},
            {"cycleItemRight", Action::CycleItemRight, 0},
        };

        void AppendUtf8(std::string& out, uint32_t code) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }

        std::string Glyph(uint32_t code) {
            std::string out;
            AppendUtf8(out, code);
            return out;
        }

        std::optional<uint16_t> Symbol(std::string_view name) {
            const auto found =
                std::ranges::lower_bound(kSymbols, name, {}, &std::pair<std::string_view, uint16_t>::first);
            if (found == std::end(kSymbols) || found->first != name)
                return std::nullopt;
            return found->second;
        }

        std::string PadGlyph(int button) {
            switch (button) {
            case Pad::A:
                return Glyph(0xE000);
            case Pad::B:
                return Glyph(0xE001);
            case Pad::X:
                return Glyph(0xE002);
            case Pad::Y:
                return Glyph(0xE003);
            case Pad::LeftShoulder:
                return Glyph(0xE004);
            case Pad::RightShoulder:
                return Glyph(0xE005);
            case Pad::LeftTrigger:
                return Glyph(0xE006);
            case Pad::RightTrigger:
                return Glyph(0xE007);
            case Pad::Back:
                return Glyph(0xE008);
            case Pad::Start:
                return Glyph(0xE009);
            case Pad::LeftStick:
                return Glyph(0xE00A);
            case Pad::RightStick:
                return Glyph(0xE00B);
            case Pad::DpadUp:
                return Glyph(0xE00C);
            case Pad::DpadLeft:
                return Glyph(0xE00D);
            case Pad::DpadDown:
                return Glyph(0xE00E);
            case Pad::DpadRight:
                return Glyph(0xE00F);
            case Pad::LeftStickUp:
            case Pad::RightStickUp:
                return Glyph(0xE0D0);
            case Pad::LeftStickLeft:
            case Pad::RightStickLeft:
                return Glyph(0xE0D1);
            case Pad::LeftStickDown:
            case Pad::RightStickDown:
                return Glyph(0xE0D2);
            case Pad::LeftStickRight:
            case Pad::RightStickRight:
                return Glyph(0xE0D3);
            default:
                return std::string(kUnassigned);
            }
        }

        std::string BoundKey(const Binding& binding) {
            if (binding.device == Binding::Device::Gamepad)
                return PadGlyph(binding.code);
            if (binding.device == Binding::Device::Mouse) {
                switch (binding.code) {
                case Mouse::Left:
                    return Glyph(kMouseLeft);
                case Mouse::Right:
                    return Glyph(kMouseRight);
                case Mouse::Middle:
                    return Glyph(kMouseMiddle);
                default:
                    return "Button" + std::to_string(binding.code + 1);
                }
            }
            if (binding.device == Binding::Device::None)
                return std::string(kUnassigned);
            constexpr std::string_view prefix = "key.keyboard.";
            std::string name = KeyName(binding.code);
            if (!name.starts_with(prefix))
                return std::string(kUnassigned);
            name.erase(0, prefix.size());
            for (char& c : name)
                c = c == '.' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return name;
        }

        std::string InputKey(std::string_view name, const TextTokenInput& input) {
            std::optional<Action> action;
            uint16_t touch = 0;
            constexpr std::string_view hotbar = "hotbar.";
            if (name.size() == hotbar.size() + 1 && name.starts_with(hotbar) && name.back() >= '1' &&
                name.back() <= '9') {
                action = static_cast<Action>(static_cast<int>(Action::Hotbar1) + (name.back() - '1'));
            } else if (const auto found = std::ranges::find(kActions, name, &NamedAction::name);
                       found != std::end(kActions)) {
                action = found->action;
                touch = found->touch;
            }
            if (!action)
                return std::string(kUnassigned);
            if (input.device == InputDevice::Touch)
                return touch ? Glyph(touch) : std::string(kUnassigned);
            const auto& bindings = input.device == InputDevice::Gamepad ? input.padKeys : input.keys;
            return BoundKey(bindings[static_cast<size_t>(*action)]);
        }

        std::optional<std::string> Token(std::string_view name, const TextTokenInput& input) {
            if (name.starts_with(kInputKey))
                return InputKey(name.substr(kInputKey.size()), input);
            if (name.starts_with(kGamepad)) {
                const auto symbol = Symbol("xbox_" + std::string(name.substr(kGamepad.size())));
                return symbol ? std::optional(Glyph(*symbol)) : std::nullopt;
            }
            const auto symbol = Symbol(name);
            return symbol ? std::optional(Glyph(*symbol)) : std::nullopt;
        }

        struct Current {
            TextTokenInput input;
            uint32_t revision = 0;
            bool namesKeys = false; // a label of this revision shows a control
        };

        Current& State() {
            static Current current;
            return current;
        }

        bool HasToken(std::string_view text) {
            const size_t first = text.find(':');
            return first != std::string_view::npos && text.find(':', first + 1) != std::string_view::npos;
        }
    }

    void SetTextTokenInput(const TextTokenInput& input) {
        Current& current = State();
        if (current.input == input)
            return;
        const bool sameControls = current.input.enabled == input.enabled &&
                                  current.input.keys == input.keys && current.input.padKeys == input.padKeys;
        current.input = input;
        // Players switch between touch, mouse and keys all the time, and few labels name a control.
        if (sameControls && !current.namesKeys)
            return;
        ++current.revision;
        current.namesKeys = false;
    }

    uint32_t TextTokenRevision() {
        return State().revision;
    }

    std::string ExpandTextTokens(std::string text) {
        if (!HasToken(text))
            return text;
        Current& current = State();
        current.namesKeys = current.namesKeys || text.find(kInputKey) != std::string::npos;
        return ExpandTextTokens(std::move(text), current.input);
    }

    std::string ExpandTextTokens(std::string text, const TextTokenInput& input) {
        if (!input.enabled || !HasToken(text))
            return text;
        std::string out;
        out.reserve(text.size());
        for (size_t at = 0; at < text.size();) {
            const size_t open = text.find(':', at);
            if (open == std::string::npos) {
                out.append(text, at);
                break;
            }
            out.append(text, at, open - at);
            size_t close = open + 1;
            const size_t limit = std::min(text.size(), open + 1 + kLongestToken);
            while (close < limit && (std::isalnum(static_cast<unsigned char>(text[close])) ||
                                     text[close] == '_' || text[close] == '.'))
                ++close;
            if (close < text.size() && text[close] == ':' && close > open + 1)
                if (auto token = Token(std::string_view(text).substr(open + 1, close - open - 1), input)) {
                    out += *token;
                    at = close + 1;
                    continue;
                }
            // The closing colon can open the next token.
            out += ':';
            at = open + 1;
        }
        return out;
    }
}
