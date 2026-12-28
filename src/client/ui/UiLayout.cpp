#include "client/ui/UiLayout.hpp"
#include "client/ui/BackdropPolicy.hpp"
#include "client/ui/TenFont.hpp"
#include "util/Log.hpp"

#include <iterator>

namespace perlin::ui {
    namespace {
        constexpr int kMaxAnimationPasses = 8;

        size_t Hash(const DeferredFactory& factory, const Vars& vars) {
            const std::hash<std::string_view> hash;
            // A full chat can ask for hundreds of rows in one pass. Keep the path
            // components separate so a cache hit never needs a temporary string.
            size_t sum = hash(factory.ns) ^ (hash(factory.parentPath) * 31) ^ (hash(factory.key) * 997);
            for (const auto& [name, value] : vars)
                if (value.IsString())
                    sum += hash(name) ^ (hash(value.StringOrEmpty()) * 31);
                else if (value.IsNumber())
                    sum += hash(name) ^ std::hash<double>{}(value.NumberOr());
            return sum;
        }

        void DiscardPreviewNotifications(const jsonui::engine::UiServices& host) {
            // Perlin does not consume the standalone previewer's notification queue.
            if (host.anim)
                host.anim->notifications = {};
        }

        jsonui::engine::UiServices HostServices(const UiData& data, const UiServices& services) {
            auto host = static_cast<const jsonui::engine::UiServices&>(services);
            host.hostWidgetPresentation = true;
            host.cacheHostReads = true;
            if (!host.resolveFont)
                host.resolveFont = TenFont::Resolve;
            if (!host.alphaOverride) {
                host.alphaOverride = [&data](std::string_view reference,
                                             std::string_view path) -> std::optional<float> {
                    json::Value value;
                    const auto bound = [&](const char* name) -> std::optional<float> {
                        if (data.Global(name, value) && value.IsNumber())
                            return static_cast<float>(value.NumberOr());
                        return std::nullopt;
                    };
                    if (IsHudTextBackdrop(reference, path))
                        if (auto alpha = bound("#hud_text_background_alpha"))
                            return alpha;
                    if (reference.contains("chat"))
                        if (auto alpha = bound("#chat_alpha"))
                            return alpha;
                    if (HasPersistentHudTextBackdrop(reference) || HasPersistentHudTextBackdrop(path))
                        return 1.0f;
                    if (reference.contains("item_name"))
                        if (auto alpha = bound("#item_name_alpha"))
                            return alpha;
                    if (reference.contains("actionbar"))
                        if (auto alpha = bound("#actionbar_alpha"))
                            return alpha;
                    if (reference.contains("title"))
                        if (auto alpha = bound("#title_alpha"))
                            return alpha;
                    return std::nullopt;
                };
            }
            return host;
        }
    }

    void FactoryTemplates::Bind(UiServices& services, std::function<UiLibrary&()> library,
                                std::function<void(Node&)> prepare) {
        this->library = std::move(library);
        this->prepare = std::move(prepare);
        services.specializedFactoryTemplate = [this](const DeferredFactory& factory, const Vars& vars) {
            return Find(factory, vars);
        };
    }

    void FactoryTemplates::Clear() {
        entries.clear();
        index.clear();
        missing.clear();
    }

    std::shared_ptr<Node> FactoryTemplates::Find(const DeferredFactory& factory, const Vars& vars) {
        const auto hash = Hash(factory, vars);
        const auto [first, last] = index.equal_range(hash);
        for (auto it = first; it != last; ++it) {
            const auto entry = it->second;
            if (entry->ns == factory.ns && entry->parentPath == factory.parentPath &&
                entry->key == factory.key && entry->vars == vars) {
                entries.splice(entries.begin(), entries, entry);
                return entry->node;
            }
        }
        if (entries.size() >= kCacheLimit) {
            const auto oldest = std::prev(entries.end());
            const auto [begin, end] = index.equal_range(oldest->hash);
            for (auto it = begin; it != end; ++it)
                if (it->second == oldest) {
                    index.erase(it);
                    break;
                }
            entries.erase(oldest);
        }
        BuildReport report;
        auto node = jsonui::engine::SpecializeFactory(library(), factory, vars, report);
        if (node && prepare)
            prepare(*node);
        for (const auto& name : report.missingControls)
            if (missing.insert(name).second)
                Log("ui", "missing control {}", name);
        entries.push_front(Entry{hash, factory.ns, factory.parentPath, factory.key, vars, node});
        index.emplace(hash, entries.begin());
        return node;
    }

    std::unique_ptr<LNode> EvaluateTree(const Node& root, const UiData& data, const UiServices& services,
                                        float guiW, float guiH) {
        const auto host = HostServices(data, services);
        auto result = jsonui::engine::EvaluateTree(root, data, host, guiW, guiH);
        for (int pass = 1; pass < kMaxAnimationPasses && host.anim && host.anim->replayNeeded; ++pass)
            result = jsonui::engine::EvaluateTree(root, data, host, guiW, guiH);
        DiscardPreviewNotifications(host);
        return result;
    }

    const LNode* EvaluateTree(const Node& root, const UiData& data, const UiServices& services,
                              EvaluationCache& cache, float guiW, float guiH) {
        const auto host = HostServices(data, services);
        const LNode* result = jsonui::engine::EvaluateTree(root, data, host, cache, guiW, guiH);
        for (int pass = 1; pass < kMaxAnimationPasses && host.anim && host.anim->replayNeeded; ++pass)
            result = jsonui::engine::EvaluateTree(root, data, host, cache, guiW, guiH);
        DiscardPreviewNotifications(host);
        return result;
    }
}
