#pragma once
#include "perlin/abi.hpp"
#include "util/JsonValue.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>

namespace perlin::mods {
    // Forms of plugins travel to the form screen and back as the JSON of server forms. These turn one
    // into that text and an answer into what the plugin gets.
    inline constexpr int kMaxFormRows = 6;

    inline bool ValidLocalForm(const abi::LocalForm& form) {
        const auto kind = static_cast<uint8_t>(form.kind);
        if (form.id.empty() || form.id.size() > 64 ||
            kind > static_cast<uint8_t>(abi::LocalFormKind::Chest) || form.buttons.size() > 1024 ||
            form.fields.size() > 256)
            return false;
        if (form.kind == abi::LocalFormKind::Message && form.buttons.size() != 2)
            return false;
        if (form.kind == abi::LocalFormKind::Chest &&
            (form.rows < 1 || form.rows > kMaxFormRows ||
             !std::ranges::all_of(form.slots, [&](const abi::LocalFormSlot& slot) {
                 return slot.slot >= 0 && slot.slot < form.rows * 9;
             })))
            return false;
        return std::ranges::all_of(form.fields, [](const abi::LocalFormField& field) {
            const auto element = static_cast<int32_t>(field.kind);
            return element >= 0 && element <= static_cast<int32_t>(abi::FormElement::Divider) &&
                   std::isfinite(field.low) && std::isfinite(field.high) && std::isfinite(field.step) &&
                   std::isfinite(field.number);
        });
    }

    inline json::Value LocalFormImage(const std::string& image) {
        json::Value out = json::Value::MakeObject();
        out.Set("type", json::Value(image.starts_with("https://") ? "url" : "path"));
        out.Set("data", json::Value(image));
        return out;
    }

    inline json::Value LocalFormFieldJson(const abi::LocalFormField& field) {
        using abi::FormElement;
        json::Value out = json::Value::MakeObject();
        out.Set("text", json::Value(field.label));
        const auto choices = [&](const char* key) {
            json::Value list = json::Value::MakeArray();
            for (const std::string& choice : field.choices)
                list.Push(json::Value(choice));
            out.Set(key, std::move(list));
            out.Set("default", json::Value(std::floor(field.number)));
        };
        switch (field.kind) {
        case FormElement::Label:
            out.Set("type", json::Value("label"));
            break;
        case FormElement::Header:
            out.Set("type", json::Value("header"));
            break;
        case FormElement::Divider:
            out.Set("type", json::Value("divider"));
            break;
        case FormElement::Toggle:
            out.Set("type", json::Value("toggle"));
            out.Set("default", json::Value(field.enabled));
            break;
        case FormElement::Input:
            out.Set("type", json::Value("input"));
            out.Set("placeholder", json::Value(field.placeholder));
            out.Set("default", json::Value(field.text));
            break;
        case FormElement::Slider:
            out.Set("type", json::Value("slider"));
            out.Set("min", json::Value(field.low));
            out.Set("max", json::Value(std::max(field.low, field.high)));
            out.Set("step", json::Value(field.step > 0 ? field.step : 1.0));
            out.Set("default",
                    json::Value(std::clamp(field.number, field.low, std::max(field.low, field.high))));
            break;
        case FormElement::StepSlider:
            out.Set("type", json::Value("step_slider"));
            choices("steps");
            break;
        case FormElement::Dropdown:
            out.Set("type", json::Value("dropdown"));
            choices("options");
            break;
        }
        return out;
    }

    // `iconOf` gives the key that the UI draws an item by.
    inline std::string LocalFormJson(const abi::LocalForm& form,
                                     const std::function<std::string(const abi::Item&)>& iconOf) {
        json::Value out = json::Value::MakeObject();
        out.Set("title", json::Value(form.title));
        out.Set("canClose", json::Value(form.canClose));
        out.Set("packLayout", json::Value(form.packLayout && form.kind != abi::LocalFormKind::Chest));
        json::Value list = json::Value::MakeArray();
        switch (form.kind) {
        case abi::LocalFormKind::Message:
            out.Set("type", json::Value("modal"));
            out.Set("content", json::Value(form.body));
            out.Set("button1", json::Value(form.buttons.at(0).text));
            out.Set("button2", json::Value(form.buttons.at(1).text));
            break;
        case abi::LocalFormKind::Custom:
            out.Set("type", json::Value("custom_form"));
            // Bedrock has no body here, so it becomes a label in front of the fields.
            if (!form.body.empty())
                list.Push(LocalFormFieldJson({.kind = abi::FormElement::Label, .label = form.body}));
            for (const auto& field : form.fields)
                list.Push(LocalFormFieldJson(field));
            out.Set("content", std::move(list));
            if (!form.buttons.empty())
                out.Set("submit", json::Value(form.buttons.front().text));
            break;
        case abi::LocalFormKind::Menu:
            out.Set("type", json::Value("form"));
            out.Set("content", json::Value(form.body));
            for (const auto& button : form.buttons) {
                json::Value row = json::Value::MakeObject();
                row.Set("type", json::Value(button.enabled ? "button" : "label"));
                row.Set("text", json::Value(button.text));
                if (!button.image.empty())
                    row.Set("image", LocalFormImage(button.image));
                list.Push(std::move(row));
            }
            out.Set("elements", std::move(list));
            break;
        case abi::LocalFormKind::Chest: {
            out.Set("type", json::Value("form"));
            out.Set("content", json::Value(form.body));
            out.Set("rows", json::Value(static_cast<double>(form.rows)));
            std::vector<const abi::LocalFormSlot*> slots(static_cast<size_t>(form.rows) * 9);
            for (const auto& slot : form.slots)
                slots[static_cast<size_t>(slot.slot)] = &slot;
            for (const abi::LocalFormSlot* slot : slots) {
                json::Value cell = json::Value::MakeObject();
                cell.Set("type", json::Value("button"));
                if (slot && !slot->image.empty()) {
                    cell.Set("image", LocalFormImage(slot->image));
                } else if (slot && !slot->item.Empty()) {
                    json::Value icon = json::Value::MakeObject();
                    icon.Set("type", json::Value("item"));
                    icon.Set("data", json::Value(iconOf(slot->item)));
                    cell.Set("image", std::move(icon));
                }
                if (slot && slot->item.count > 1)
                    cell.Set("text", json::Value(std::to_string(slot->item.count)));
                list.Push(std::move(cell));
            }
            out.Set("elements", std::move(list));
            break;
        }
        }
        return out.Dump();
    }

    // `answer` is the text a server would get, null when the player closed the form.
    inline abi::EventLocalForm LocalFormAnswer(const abi::LocalForm& form, const std::string* answer) {
        abi::EventLocalForm out;
        out.id = form.id;
        json::Value value;
        std::string error;
        if (!answer || !json::Value::Parse(*answer, value, error)) {
            out.closed = true;
            return out;
        }
        if (form.kind == abi::LocalFormKind::Message) {
            out.button = value.BoolOr() ? 0 : 1;
        } else if (form.kind == abi::LocalFormKind::Custom) {
            out.fields = form.fields;
            out.button = 0;
            const auto& values = value.ArrayOrEmpty();
            const size_t first = form.body.empty() ? 0 : 1;
            for (size_t i = 0; i < out.fields.size() && i + first < values.size(); ++i) {
                const json::Value& now = values[i + first];
                abi::LocalFormField& field = out.fields[i];
                if (field.kind == abi::FormElement::Toggle)
                    field.enabled = now.BoolOr();
                else if (field.kind == abi::FormElement::Input)
                    field.text = now.StringOrEmpty();
                else if (now.IsNumber())
                    field.number = now.NumberOr();
            }
        } else {
            out.button = static_cast<int32_t>(value.NumberOr(-1));
            if (form.kind == abi::LocalFormKind::Menu)
                // Answers count only what can be pressed.
                for (size_t i = 0; i < form.buttons.size() && static_cast<int32_t>(i) <= out.button; ++i)
                    if (!form.buttons[i].enabled)
                        ++out.button;
        }
        return out;
    }
}
