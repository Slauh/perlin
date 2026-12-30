#pragma once

// How plugins put their own layers on the picture. Used on the main thread only.

#include "client/systems/gfx/RenderContext.hpp"
#include "client/ui/draw/Affine.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace perlin::ui::draw {
    struct LayerBlur {
        Box box; // framebuffer pixels
        float corner = 0, strength = 0;
        uint32_t tint = 0; // ARGB
        float saturation = 1, alpha = 1;
        bool operator==(const LayerBlur& o) const {
            return box.left == o.box.left && box.top == o.box.top && box.right == o.box.right &&
                   box.bottom == o.box.bottom && corner == o.corner && strength == o.strength &&
                   tint == o.tint && saturation == o.saturation && alpha == o.alpha;
        }
    };

    // Lengths are in the unit in which the layer was drawn, those of the blur always in framebuffer pixels.
    struct LayerLook {
        Affine transform;
        float alpha = 1;
        UiEffect::Kind blend = UiEffect::Kind::Alpha;
        bool clipped = false;
        Box clip; // stays where it is when the layer moves
        float corner = 0;
        std::vector<LayerBlur> blur;

        bool Plain() const {
            return transform == Affine{} && alpha == 1 && blend == UiEffect::Kind::Alpha && !clipped &&
                   blur.empty();
        }
    };

    // The keys are "<plugin>/<layer>".
    using LayerLooks = std::map<std::string, LayerLook, std::less<>>;
    void SetLayerLooks(std::shared_ptr<const LayerLooks> looks);
    // Null for a layer without changes.
    const LayerLook* FindLayerLook(std::string_view key);
    bool AnyLayerLook();
    // Scene boxes with this view key hold a layer of a plugin.
    inline constexpr std::string_view kLayerView = "layer:";

    // `unit` is the size of the unit of the layer in framebuffer pixels. `effect` has to live until the
    // draw is submitted.
    void PaintLayer(UiDraw& draw, UiEffect& effect, const LayerLook& look, float unit);
    void SubmitLayerBlur(RenderContext& renderer, UiLayer band, const LayerLook& look, float unit);
}
