#pragma once
#include "client/systems/mods/PresentationOverrides.hpp"
#include "client/ui/Scene.hpp"
#include <algorithm>

namespace perlin::ui {
    static_assert(mods::kSceneThemes.size() == static_cast<size_t>(ui::Theme::Server) + 1);

    inline void ApplyWidgetOverrides(Scene& scene, const mods::WidgetOverrides& overrides) {
        const auto index = static_cast<size_t>(scene.theme);
        const auto theme = mods::kSceneThemes[index < mods::kSceneThemes.size() ? index : 0];
        auto apply = [&](auto& self, std::vector<ui::SceneNode>& nodes) -> void {
            std::erase_if(nodes, [&](ui::SceneNode& node) {
                if (!node.id.empty()) {
                    for (const auto& [plugin, rules] : overrides.owners)
                        for (const auto& patch : rules) {
                            if (patch.id != node.id || (patch.theme != "*" && patch.theme != theme))
                                continue;
                            if (patch.hidden)
                                return true;
                            node.x += patch.dx;
                            node.y += patch.dy;
                            if (patch.width > 0)
                                node.w = patch.width;
                            if (patch.height > 0)
                                node.h = patch.height;
                            if (patch.fontSize > 0)
                                node.size = patch.fontSize;
                            if (!patch.align.empty())
                                node.align = patch.align;
                            if (!patch.text.empty() &&
                                (node.kind == ui::SceneNode::Text || node.kind == ui::SceneNode::Label)) {
                                node.runs.resize(1);
                                node.runs[0].text = patch.text;
                                node.runs[0].colored.clear();
                            }
                            if (!patch.color.empty()) {
                                node.color = patch.color;
                                if (node.kind == ui::SceneNode::Image)
                                    node.tint = patch.color;
                                for (auto& run : node.runs)
                                    run.color = patch.color;
                            }
                        }
                }
                if (!node.children.empty())
                    self(self, node.children);
                return false;
            });
        };
        apply(apply, scene.nodes);
        for (auto& [key, nodes] : scene.lists)
            apply(apply, nodes);
    }
}
