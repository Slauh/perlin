#include "client/ui/HudOverrides.hpp"
#include "util/Strings.hpp"

#include <charconv>
#include <cstdio>

namespace perlin::ui {
    namespace {
        std::shared_ptr<const HudOverrides>& Shared() {
            static std::shared_ptr<const HudOverrides> current;
            return current;
        }
    }

    const HudOverrides* CurrentHudOverrides() {
        return Shared().get();
    }

    void SetHudOverrides(std::shared_ptr<const HudOverrides> next) {
        Shared() = std::move(next);
    }

    const HudControlView* HudOverrides::Find(std::string_view id, std::string_view renderer) const {
        if (controls.empty())
            return nullptr;
        if (!id.empty())
            if (const auto found = controls.find(id); found != controls.end())
                return &found->second;
        if (!renderer.empty())
            if (const auto found = controls.find(renderer); found != controls.end())
                return &found->second;
        return nullptr;
    }

    const HudBarView* HudOverrides::Bar(std::string_view name) const {
        const auto found = bars.find(name);
        return found == bars.end() ? nullptr : &found->second;
    }

    bool HudOverrides::SameScene(const HudOverrides& other) const {
        if (texts != other.texts || bars != other.bars || scoreboard != other.scoreboard ||
            tab != other.tab || record != other.record || hotbar.has_value() != other.hotbar.has_value() ||
            controls.size() != other.controls.size())
            return false;
        // These are placed while the scene is built.
        for (const char* placed : {"hotbar_selection_renderer", "cursor_renderer"}) {
            const auto mine = controls.find(placed), theirs = other.controls.find(placed);
            if (mine != controls.end() && theirs != other.controls.end() && mine->second != theirs->second)
                return false;
        }
        for (auto left = controls.begin(), right = other.controls.begin(); left != controls.end();
             ++left, ++right)
            if (left->first != right->first || left->second.hidden != right->second.hidden ||
                left->second.layer != right->second.layer || left->second.tint != right->second.tint)
                return false;
        return true;
    }

    HudViewState HudViewNow(const HudOverrides* overrides, std::string_view key, const draw::Box& box) {
        using draw::Affine;
        HudControlView view;
        if (key.starts_with(kPlacedView)) {
            // "<rotation>:<alpha>"
            const auto values = key.substr(kPlacedView.size());
            const auto split = values.find(':');
            view.rotation = static_cast<float>(str::ParseDouble(values.substr(0, split)).value_or(0));
            if (split != std::string_view::npos)
                view.alpha = static_cast<float>(str::ParseDouble(values.substr(split + 1)).value_or(1));
        } else if (!overrides) {
            return {};
        } else if (key.starts_with(kHotbarSlotView)) {
            if (!overrides->hotbar)
                return {};
            const HudHotbarView& bar = *overrides->hotbar;
            // "hotbar item:<slot>:<selected>:<width of a slot>"
            int slot = 0, selected = 0;
            float width = 20;
            const char* const end = key.data() + key.size();
            auto at = std::from_chars(key.data() + kHotbarSlotView.size(), end, slot);
            if (at.ptr < end)
                at = std::from_chars(at.ptr + 1, end, selected);
            if (at.ptr < end)
                width =
                    static_cast<float>(str::ParseDouble(std::string_view(at.ptr + 1, end)).value_or(width));
            view.scaleX = view.scaleY = bar.itemScale;
            view.dx = bar.scroll * width;
            if (slot == selected)
                view.dy = -bar.bob;
        } else if (const auto found = overrides->controls.find(key); found != overrides->controls.end()) {
            view = found->second;
        }
        HudViewState out;
        out.alpha = view.alpha;
        if (view.scaleX == 1 && view.scaleY == 1 && view.rotation == 0) {
            out.transform = Affine::Move(view.dx, view.dy);
            return out;
        }
        const float x = (box.left + box.right) * 0.5f, y = (box.top + box.bottom) * 0.5f;
        out.transform = Affine::Move(x + view.dx, y + view.dy) * Affine::Turn(view.rotation) *
                        Affine::Scale(view.scaleX, view.scaleY) * Affine::Move(-x, -y);
        return out;
    }

    std::string HudTint(uint32_t argb) {
        char out[12];
        std::snprintf(out, sizeof(out), "%08x", static_cast<unsigned>(argb));
        return out;
    }

    std::vector<HudControlSeen>& SeenHudControls() {
        static std::vector<HudControlSeen> seen;
        return seen;
    }

    std::vector<HudControlSeen>& SeenServerControls() {
        static std::vector<HudControlSeen> seen;
        return seen;
    }

    uint64_t& SeenHudControlsVersion() {
        static uint64_t version = 0;
        return version;
    }
}
