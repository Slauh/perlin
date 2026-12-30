#include "client/features/mods/ModHudState.hpp"
#include "client/systems/mods/GfxGeometry.hpp"
#include "client/systems/mods/ModManager.hpp"
#include "client/systems/gfx/RenderContext.hpp"

#include <string>
#include <algorithm>
#include <utility>
#include <type_traits>
#include <vector>

namespace perlin {
    void ModHost::SyncModGfxTextures() {
        // Read before taking the snapshot so a racing edit always triggers another refresh.
        const auto revision = deps.manager.GfxTextureRevision();
        if (modTextureRevision == revision)
            return;
        modTextureRevision = revision;
        for (const mods::GfxTexture& texture : deps.manager.GfxTextures()) {
            if (!texture.rgba || texture.rgba->size() != static_cast<size_t>(texture.width) *
                                                             static_cast<size_t>(texture.height) * 4)
                continue;
            const std::string key = texture.plugin + "/" + std::to_string(texture.id);
            ModGfxTexture& slot = modGfxTextures[key];
            slot.seen = revision;
            if (slot.gpu == 0 || slot.version != texture.version) {
                const bool partial = slot.gpu != 0 && slot.version == texture.rectFrom &&
                                     slot.width == texture.width && slot.height == texture.height &&
                                     slot.linear == texture.linear && texture.rx1 > texture.rx0 &&
                                     texture.ry1 > texture.ry0;
                bool updated =
                    partial && deps.renderer->UiUpdateTexture(
                                   slot.gpu, texture.rx0, texture.ry0, texture.rx1 - texture.rx0,
                                   texture.ry1 - texture.ry0,
                                   texture.rgba->data() +
                                       (static_cast<size_t>(texture.ry0) * texture.width + texture.rx0) * 4,
                                   texture.width * 4);
                if (!updated && slot.gpu && slot.width == texture.width && slot.height == texture.height &&
                    slot.linear == texture.linear)
                    updated = deps.renderer->UiUpdateTexture(slot.gpu, 0, 0, texture.width, texture.height,
                                                             texture.rgba->data(), texture.width * 4);
                if (!updated) {
                    if (slot.gpu)
                        deps.renderer->UiDestroyTexture(slot.gpu);
                    slot.gpu = deps.renderer->UiCreateTexture(texture.width, texture.height,
                                                              texture.rgba->data(), texture.linear);
                    slot.width = texture.width;
                    slot.height = texture.height;
                    slot.linear = texture.linear;
                }
                slot.version = texture.version;
                if (!slot.gpu)
                    modTextureRevision = 0;
            }
        }
        for (auto it = modGfxTextures.begin(); it != modGfxTextures.end();) {
            if (it->second.seen == revision) {
                ++it;
                continue;
            }
            if (it->second.gpu)
                deps.renderer->UiDestroyTexture(it->second.gpu);
            it = modGfxTextures.erase(it);
        }
    }

    void ModHost::RefreshModGfxLayers() {
        const auto revision = deps.manager.GfxLayerRevision();
        if (modLayerRevision == revision)
            return;
        modLayerRevision = revision;
        // Both bands draw from the same snapshot, including layers that changed bands.
        if (!deps.manager.UpdateGfxLayers(modGfxLayerSnapshot))
            return;
        modLayerSlots.clear();
        modDrawOrder.clear();
        for (const auto& layer : modGfxLayerSnapshot) {
            auto& slot = modGfxCache[layer.plugin + "/" + layer.name];
            slot.seen = revision;
            modDrawOrder.push_back(modLayerSlots.size());
            modLayerSlots.push_back(&slot);
        }
        // Tie-break by original registry position, including when a layer changes bands.
        std::ranges::sort(modDrawOrder, [this](size_t a, size_t b) {
            const auto az = modGfxLayerSnapshot[a].z, bz = modGfxLayerSnapshot[b].z;
            return az == bz ? a < b : az < bz;
        });
        modHudEnd = static_cast<size_t>(std::ranges::partition_point(modDrawOrder, [this](size_t i) {
            return modGfxLayerSnapshot[i].z < abi::kGfxScreenZ;
        }) - modDrawOrder.begin());
        for (auto it = modGfxCache.begin(); it != modGfxCache.end();) {
            if (it->second.seen != revision) {
                if (it->second.mesh)
                    deps.renderer->UiDestroyMesh(it->second.mesh);
                it = modGfxCache.erase(it);
            } else
                ++it;
        }
    }

    void ModHost::DrawModGfx(int fbW, int fbH, bool hudBand) {
        if (!deps.renderer)
            return;
        if (hudBand) {
            SyncModGfxTextures();
            RefreshModGfxLayers();
        }
        if (fbW <= 0 || fbH <= 0 || !hudArea || deps.replayHidesHud())
            return;
        // One bounded workspace per rendering thread, shared across retained layers.
        // Failed uploads leave the decoded data in the layer for the next attempt.
        static thread_local std::vector<UiVertex> vertices;
        static thread_local std::vector<uint32_t> indices;
        auto recycle = [](auto& data, auto& scratch) {
            data.clear();
            if (data.capacity() > scratch.capacity() &&
                data.capacity() <= (1024 * 1024) / sizeof(data[0]))
                data.swap(scratch);
            std::remove_reference_t<decltype(data)>().swap(data);
        };
        const size_t end = hudBand ? modHudEnd : modDrawOrder.size();
        if (hudBand)
            hudArea->RefreshHosted();
        size_t hosted = 0;
        const UiLayer band = hudBand ? UiLayer::Gui : UiLayer::Top;
        for (size_t pos = hudBand ? 0 : modHudEnd; pos < end; ++pos) {
            const size_t i = modDrawOrder[pos];
            const auto& layer = modGfxLayerSnapshot[i];
            hudArea->DrawHosted(*this, hosted, layer.z, hudBand);
            if (!layer.visible || !layer.data)
                continue;
            auto& cached = *modLayerSlots[i];
            if (cached.serial != layer.serial || cached.streaming != layer.streaming) {
                auto& next = cached.geometry;
                if (!layer.streaming) {
                    if (!next.vertices.capacity())
                        next.vertices.swap(vertices);
                    if (!next.indices.capacity())
                        next.indices.swap(indices);
                }
                if (!mods::gfx_detail::DecodeValidated(*layer.data, next))
                    continue;
                if (cached.mesh) {
                    const bool reuse =
                        !layer.streaming && !next.vertices.empty() && !next.indices.empty() &&
                        deps.renderer->UiUpdateMesh(
                            cached.mesh, next.vertices.data(), static_cast<uint32_t>(next.vertices.size()),
                            next.indices.data(), static_cast<uint32_t>(next.indices.size()));
                    if (reuse) {
                        recycle(next.vertices, vertices);
                        recycle(next.indices, indices);
                    } else {
                        deps.renderer->UiDestroyMesh(cached.mesh);
                        cached.mesh = 0;
                    }
                }

                cached.serial = layer.serial;
                cached.streaming = layer.streaming;
            }
            auto& geometry = cached.geometry;
            if (geometry.ranges.empty())
                continue;
            uint32_t mesh = cached.mesh;
            if (!mesh) {
                if (geometry.vertices.empty() || geometry.indices.empty())
                    continue;
                const auto vertexCount = static_cast<uint32_t>(geometry.vertices.size()),
                           indexCount = static_cast<uint32_t>(geometry.indices.size());
                if (layer.streaming)
                    mesh = deps.renderer->UiCreateFrameMesh(geometry.vertices.data(), vertexCount,
                                                            geometry.indices.data(), indexCount);
                else {
                    mesh = deps.renderer->UiCreateMesh(geometry.vertices.data(), vertexCount,
                                                       geometry.indices.data(), indexCount);
                    if (mesh) {
                        cached.mesh = mesh;
                        // The static GPU mesh owns its own backing; keep only draw ranges.
                        recycle(geometry.vertices, vertices);
                        recycle(geometry.indices, indices);
                    }
                }
            }
            if (!mesh)
                continue;
            const ui::draw::LayerLook* look =
                ui::draw::AnyLayerLook() ? ui::draw::FindLayerLook(layer.plugin + "/" + layer.name) : nullptr;
            if (look)
                ui::draw::SubmitLayerBlur(*deps.renderer, band, *look, 1);
            uint32_t lastTexture = 0, lastGpu = 0;
            for (const auto& range : geometry.ranges) {
                const int x0 =
                    mods::gfx_detail::ClipEdge(range.clip[0], layer.scaleX, layer.translateX, fbW, false);
                const int y0 =
                    mods::gfx_detail::ClipEdge(range.clip[1], layer.scaleY, layer.translateY, fbH, false);
                const int x1 =
                    mods::gfx_detail::ClipEdge(range.clip[2], layer.scaleX, layer.translateX, fbW, true);
                const int y1 =
                    mods::gfx_detail::ClipEdge(range.clip[3], layer.scaleY, layer.translateY, fbH, true);
                if (x1 <= x0 || y1 <= y0)
                    continue;
                UiDraw draw;
                draw.mesh = mesh;
                draw.firstIndex = range.first;
                draw.indexCount = range.count;
                if (range.texture) {
                    if (lastTexture != range.texture) {
                        lastTexture = range.texture;
                        const auto it =
                            modGfxTextures.find(layer.plugin + "/" + std::to_string(range.texture));
                        lastGpu = it != modGfxTextures.end() ? it->second.gpu : 0;
                    }
                    draw.texture = lastGpu;
                }
                draw.model[0] = layer.scaleX;
                draw.model[5] = layer.scaleY;
                draw.model[12] = layer.translateX;
                draw.model[13] = layer.translateY;
                draw.premultiplied = false;
                draw.blend = 1;
                draw.scissor = true;
                draw.scissorRect[0] = x0;
                draw.scissorRect[1] = y0;
                draw.scissorRect[2] = x1 - x0;
                draw.scissorRect[3] = y1 - y0;
                ++submittedGfxRanges;
                UiEffect effect;
                if (look)
                    ui::draw::PaintLayer(draw, effect, *look, 1);
                deps.renderer->UiSubmit(band, draw);
            }
        }
        hudArea->DrawHosted(*this, hosted, INT64_MAX, hudBand);
    }
}
