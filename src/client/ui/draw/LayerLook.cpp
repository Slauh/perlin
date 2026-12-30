#include "client/ui/draw/LayerLook.hpp"

#include "client/ui/draw/PlaceDraw.hpp"

namespace perlin::ui::draw {
    namespace {
        std::shared_ptr<const LayerLooks> gLooks;

        Affine InPixels(const LayerLook& look, float unit) {
            Affine at = Affine::Scale(unit, unit) * look.transform * Affine::Scale(1 / unit, 1 / unit);
            // Text of the game stays sharp when it only moves.
            if (unit != 1 && at.a == 1 && at.b == 0 && at.c == 0 && at.d == 1) {
                at.e = std::round(at.e);
                at.f = std::round(at.f);
            }
            return at;
        }

        void CutScissor(UiDraw& draw, const Box& box) {
            constexpr float kFar = 1e6f;
            const auto edge = [kFar](float v) {
                return static_cast<int>(std::clamp(v, -kFar, kFar));
            };
            int left = edge(std::floor(box.left)), top = edge(std::floor(box.top));
            int right = edge(std::ceil(box.right)), bottom = edge(std::ceil(box.bottom));
            if (draw.scissor) {
                left = std::max(left, draw.scissorRect[0]);
                top = std::max(top, draw.scissorRect[1]);
                right = std::min(right, draw.scissorRect[0] + draw.scissorRect[2]);
                bottom = std::min(bottom, draw.scissorRect[1] + draw.scissorRect[3]);
            }
            left = std::max(left, 0);
            top = std::max(top, 0);
            draw.scissor = true;
            draw.scissorRect[0] = left;
            draw.scissorRect[1] = top;
            draw.scissorRect[2] = std::max(0, right - left);
            draw.scissorRect[3] = std::max(0, bottom - top);
        }

        Box Scaled(const Box& box, float by) {
            return {box.left * by, box.top * by, box.right * by, box.bottom * by};
        }

        void ClipTo(UiEffect& effect, const Box& box, float corner) {
            effect.clip[0] = box.left;
            effect.clip[1] = box.top;
            effect.clip[2] = box.right;
            effect.clip[3] = box.bottom;
            effect.corner = corner;
        }
    }

    void SetLayerLooks(std::shared_ptr<const LayerLooks> looks) {
        gLooks = std::move(looks);
    }

    const LayerLook* FindLayerLook(std::string_view key) {
        if (!gLooks)
            return nullptr;
        const auto found = gLooks->find(key);
        return found == gLooks->end() ? nullptr : &found->second;
    }

    bool AnyLayerLook() {
        return gLooks != nullptr;
    }

    void PaintLayer(UiDraw& draw, UiEffect& effect, const LayerLook& look, float unit) {
        PlaceDraw(draw, InPixels(look, unit));
        draw.opacity *= look.alpha;
        if (look.clipped)
            CutScissor(draw, Scaled(look.clip, unit));
        if (look.blend == UiEffect::Kind::Alpha && !look.clipped)
            return;
        effect = {};
        effect.kind = look.blend;
        if (look.clipped)
            ClipTo(effect, Scaled(look.clip, unit), look.corner * unit);
        draw.effect = &effect;
    }

    void SubmitLayerBlur(RenderContext& renderer, UiLayer band, const LayerLook& look, float unit) {
        if (look.blur.empty() || look.alpha <= 0)
            return;
        const Affine at = InPixels(look, unit);
        const float grown = std::sqrt(std::abs(at.a * at.d - at.b * at.c));
        for (const LayerBlur& blur : look.blur) {
            const Box box = at.Bounds(blur.box);
            if (box.Empty() || blur.alpha <= 0)
                continue;
            const uint32_t tint =
                (blur.tint & 0xFF00FF00u) | (blur.tint >> 16 & 0xFFu) | (blur.tint & 0xFFu) << 16;
            UiVertex corners[4]{};
            for (int i = 0; i < 4; ++i) {
                corners[i].x = i == 1 || i == 2 ? box.right : box.left;
                corners[i].y = i >= 2 ? box.bottom : box.top;
                corners[i].abgr = tint;
            }
            constexpr uint32_t kIndices[6] = {0, 1, 2, 0, 2, 3};
            UiDraw draw;
            draw.mesh = renderer.UiCreateFrameMesh(corners, 4, kIndices, 6);
            if (!draw.mesh)
                return;
            UiEffect effect;
            effect.kind = UiEffect::Kind::Blur;
            effect.strength = blur.strength * grown;
            effect.saturation = blur.saturation;
            ClipTo(effect, box, blur.corner * grown);
            draw.effect = &effect;
            draw.depthWrite = false;
            draw.opacity = blur.alpha * look.alpha;
            if (look.clipped)
                CutScissor(draw, Scaled(look.clip, unit));
            renderer.UiSubmit(band, draw);
        }
    }
}
