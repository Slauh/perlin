#include "client/systems/resources/SkinModel.hpp"

#include "util/JsonValue.hpp"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace perlin {
    namespace {
        constexpr size_t kMaxFile = 8u << 20;
        constexpr size_t kMaxParts = 20000;
        constexpr size_t kMaxParents = 8;

        struct Entry {
            std::string id, parent;
            const json::Value* value = nullptr;
            // The key of a model in files before 1.12.
            std::optional<std::string> key;
            size_t parts = 0;
        };

        Entry MakeEntry(const std::string& name, const json::Value& value) {
            Entry entry;
            const size_t colon = name.find(":geometry.");
            entry.id = name.substr(0, colon);
            if (colon != std::string::npos)
                entry.parent = name.substr(colon + 1);
            entry.value = &value;
            const auto count = [](const json::Value* list) {
                return list ? list->ArrayOrEmpty().size() : 0;
            };
            if (const json::Value* bones = value.Find("bones"))
                for (const json::Value& bone : bones->ArrayOrEmpty()) {
                    entry.parts += count(bone.Find("cubes"));
                    if (const json::Value* mesh = bone.Find("poly_mesh")) {
                        const json::Value* polys = mesh->Find("polys");
                        entry.parts += count(polys && polys->IsString() ? mesh->Find("positions") : polys);
                    }
                }
            return entry;
        }

        std::vector<Entry> ReadEntries(const json::Value& doc) {
            std::vector<Entry> entries;
            if (const json::Value* list = doc.Find("minecraft:geometry"))
                for (const json::Value& value : list->ArrayOrEmpty()) {
                    const json::Value* description = value.Find("description");
                    const json::Value* name = description ? description->Find("identifier") : nullptr;
                    if (name && !name->StringOr("").empty())
                        entries.push_back(MakeEntry(name->StringOr(""), value));
                }
            for (const auto& [key, value] : doc.ObjectOrEmpty())
                if (key.starts_with("geometry.") && value.IsObject()) {
                    entries.push_back(MakeEntry(key, value));
                    entries.back().key = key;
                }
            return entries;
        }

        // The model and what it builds on, or why it cannot be drawn.
        std::expected<std::vector<const Entry*>, std::string> WithParents(const std::vector<Entry>& entries,
                                                                          const Entry& model) {
            std::vector<const Entry*> chain{&model};
            size_t parts = model.parts;
            while (!chain.back()->parent.empty()) {
                const std::string& name = chain.back()->parent;
                const auto parent = std::ranges::find(entries, name, &Entry::id);
                if (parent == entries.end())
                    return std::unexpected("The model needs " + name + ", which is not in its file");
                if (chain.size() == kMaxParents)
                    return std::unexpected("The model builds on too many others");
                parts += parent->parts;
                chain.push_back(&*parent);
            }
            if (parts == 0)
                return std::unexpected("The model is empty");
            if (parts > kMaxParts)
                return std::unexpected("The model has too many parts");
            return chain;
        }
    }

    std::expected<SkinModel, std::string> ReadSkinModel(std::string_view text, std::string_view name) {
        if (text.size() > kMaxFile)
            return std::unexpected("The model file is too large");
        if (text.starts_with("\xEF\xBB\xBF"))
            text.remove_prefix(3);
        json::Value doc;
        std::string error;
        if (!json::Value::Parse(text, doc, error) || !doc.IsObject())
            return std::unexpected("The model file cannot be read");
        const std::vector<Entry> entries = ReadEntries(doc);

        const Entry* model = nullptr;
        if (!name.empty()) {
            const auto found =
                std::ranges::find(entries, name.substr(0, name.find(":geometry.")), &Entry::id);
            if (found == entries.end())
                return std::unexpected("The model " + std::string(name) + " is missing");
            model = &*found;
        } else {
            for (const Entry& entry : entries) {
                if (std::ranges::contains(entries, entry.id, &Entry::parent))
                    continue;
                if (model)
                    return std::unexpected("The file holds more than one model");
                model = &entry;
            }
            if (!model)
                return std::unexpected("There is no model in this file");
        }

        const auto chain = WithParents(entries, *model);
        if (!chain)
            return std::unexpected(chain.error());
        json::Value out = json::Value::MakeObject();
        const json::Value* version = doc.Find("format_version");
        out.Set("format_version", version ? *version : json::Value(model->key ? "1.8.0" : "1.12.0"));
        json::Value list = json::Value::MakeArray();
        for (const Entry* entry : *chain) {
            if (entry->key)
                out.Set(*entry->key, *entry->value);
            else
                list.Push(*entry->value);
        }
        if (!list.ArrayOrEmpty().empty())
            out.Set("minecraft:geometry", std::move(list));
        return SkinModel{model->id, out.Dump()};
    }

    std::filesystem::path SkinModelPath(const std::filesystem::path& skin) {
        return std::filesystem::path(skin).replace_extension(".json");
    }
}
