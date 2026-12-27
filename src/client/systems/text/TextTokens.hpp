#pragma once
#include "client/systems/bindings/KeyMapping.hpp"
#include "client/systems/bindings/InputDevice.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace perlin::ui {
    struct TextTokenInput {
        // Java servers send plain text.
        bool enabled = true;
        InputDevice device = InputDevice::Mouse;
        KeyBindings keys = DefaultBindings();
        KeyBindings padKeys = DefaultPadBindings();
        bool operator==(const TextTokenInput&) const = default;
    };

    // Labels are laid out on the render thread, which also sets the controls.
    // The controls that ":_input_key.jump:" and its siblings name.
    void SetTextTokenInput(const TextTokenInput& input);
    // Changes with the controls, so that a cached label can be laid out again.
    uint32_t TextTokenRevision();

    // Bedrock writes the bound key for ":_input_key.<action>:" and a glyph of the font for
    // named symbols such as ":heart:". Text between colons that names neither stays as it is.
    std::string ExpandTextTokens(std::string text);
    std::string ExpandTextTokens(std::string text, const TextTokenInput& input);
}
