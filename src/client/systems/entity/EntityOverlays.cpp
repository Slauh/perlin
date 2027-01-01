#include "client/systems/entity/LightningBolt.hpp"
#include "client/systems/entity/EntityView.hpp"
#include "client/systems/entity/BedrockAnimation.hpp"
#include "client/systems/actor/ProjectileMotion.hpp"
#include "client/systems/entity/GeometryPolicy.hpp"
#include <string_view>
#include "client/systems/attachable/AnimationStyle.hpp"
#include "client/systems/entity/EntityRenderer.hpp"
#include "client/systems/entity/NametagGlyphMesh.hpp"
#include "client/systems/actor/ClassicVisuals.hpp"
#include "client/systems/text/FontTexture.hpp"
#include "client/systems/entity/EntityColor.hpp"
#include "world/level/block/Blocks.hpp"
#include "client/systems/entity/CapeGeometry.hpp"
#include "client/systems/entity/CapePhysics.hpp"

#include <cstdio>
#include "util/Env.hpp"
#include "client/systems/diagnostics/ProfileSettings.hpp"
#include "util/Paths.hpp"
#include "client/systems/entity/EntityQuery.hpp"
#include "client/systems/actor/EntityScale.hpp"
#include "client/systems/entity/JavaAnimation.hpp"
#include "client/systems/hand/HandRenderer.hpp"
#include "client/systems/sprites/ItemData.hpp"
#include "client/systems/sprites/Glint.hpp"

#include "client/systems/sprites/UiAssets.hpp"
#include "client/systems/text/FormatCodes.hpp"
#include "client/systems/text/McFont.hpp"
#include "client/systems/text/TextTokens.hpp"

#include <chrono>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <map>
#include <string>
#include <unordered_set>
#include <deque>
#include <cmath>
#include <ranges>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include "util/Log.hpp"
#include "client/systems/resources/Brand.hpp"
#include "client/systems/resources/TextureLoader.hpp"
#include "client/systems/sprites/ClientBadge.hpp"
#include "util/Strings.hpp"
#include "util/Angles.hpp"

namespace perlin::entity {
    using namespace std::string_view_literals;
    using attachable::Animation;
    using attachable::Pose;
    using molang::Value;

    static bool HiddenByPlugin(const Entity& e, const EntityRenderer::FrameIn& in) {
        return in.pluginCull && in.pluginCull->actor && !e.isSelf &&
               in.pluginCull->actor(e) != PluginCull::Actor::Draw;
    }

    void EntityRenderer::QueueHitboxes(const std::vector<Entity>& entities, const FrameIn& in) {
        const uint32_t white = 0xFFFFFFFFu, red = 0xFF0000FFu, blue = 0xFFFF0000u;
        for (const Entity& e : entities) {
            if (e.HiddenByMetadata() || (e.isSelf && in.firstPerson) || HiddenByPlugin(e, in))
                continue;
            const auto v = views.find(e.runtimeId);
            const glm::dvec3 pos = v != views.end() ? v->second->pos : e.pos;
            const double yawDeg = v != views.end() ? v->second->yaw : e.yaw;
            const auto [w, h] = HitBox(e);
            const double half = w * 0.5;
            AddBox({pos.x - half, pos.y, pos.z - half}, {pos.x + half, pos.y + h, pos.z + half}, white, 1.0f);
            if (!e.isPlayer)
                continue;
            const double eye = pos.y + (e.Has(flag::Sneaking) ? 1.27 : 1.62);
            AddBox({pos.x - half, eye - 0.01, pos.z - half}, {pos.x + half, eye + 0.01, pos.z + half}, red,
                   1.0f);
            const double yr = yawDeg * kDeg;
            lines.push_back({{pos.x, eye, pos.z},
                             {pos.x - std::sin(yr) * 2.0, eye, pos.z + std::cos(yr) * 2.0},
                             blue,
                             1.5f});
        }
    }

    void EntityRenderer::QueueScriptShapes(const std::vector<Entity>& entities, const FrameIn& in) {
        if (!in.scriptShapes || in.scriptShapes->Empty())
            return;
        const auto actor = [&](int64_t uniqueId) -> std::optional<glm::dvec3> {
            const auto found = std::ranges::find(entities, uniqueId, &Entity::uniqueId);
            if (found == entities.end())
                return std::nullopt;
            const auto view = views.find(found->runtimeId);
            return view != views.end() ? view->second->pos : found->pos;
        };
        in.scriptShapes->Draw(in.dimension, in.camera, actor, ScriptShapes::Clock::now(), scriptDrawing);
        for (const auto& line : scriptDrawing.lines)
            lines.push_back({line.a, line.b, line.colour, 1.0f});
        for (const auto& label : scriptDrawing.labels) {
            Tag& tag = tags.emplace_back();
            tag.text = ui::ExpandTextTokens(label.text);
            tag.at = label.at;
            tag.script = &label;
        }
    }

    void EntityRenderer::QueueModTexts(const std::vector<Entity>& entities, const FrameIn& in) {
        modLabels.clear();
        if (!in.modTexts)
            return;
        // The tags point at the labels, which must not move any more.
        modLabels.reserve(in.modTexts->size());
        for (const auto& text : *in.modTexts) {
            glm::dvec3 at = text.label.at;
            if (text.actor) {
                const auto found = std::ranges::find_if(entities, [&](const Entity& e) {
                    return *text.actor == 0 ? e.isSelf : e.runtimeId == *text.actor;
                });
                if (found == entities.end())
                    continue;
                const auto view = views.find(found->runtimeId);
                at += view != views.end() ? view->second->pos : found->pos;
            }
            if (text.maxDistance > 0.0 && glm::distance(at, in.camera) > text.maxDistance)
                continue;
            auto& label = modLabels.emplace_back(text.label);
            label.at = at;
            Tag& tag = tags.emplace_back();
            tag.text = ui::ExpandTextTokens(label.text);
            tag.at = at;
            tag.script = &label;
            tag.opacity = static_cast<float>(label.colour >> 24) / 255.0f;
        }
    }

    void EntityRenderer::DrawModItems(const FrameIn& in) {
        if (!in.modItems || !itemRenderer)
            return;
        for (const auto& piece : *in.modItems) {
            glm::vec3 light(1.0f);
            if (piece.light < 0) {
                if (in.light)
                    light = in.light(piece.at);
                SetPackLightAt(piece.at, in);
            } else {
                constexpr float kDarkest = 0.05f;
                light = glm::vec3(std::max(static_cast<float>(piece.light) / 15.0f, kDarkest));
                itemRenderer->SetPackLight(piece.light, piece.light);
            }
            glm::mat4 cell(piece.pose);
            cell[3] = glm::vec4(glm::vec3(piece.at) - piece.pose * glm::vec3(0.5f), 1.0f);
            itemRenderer->DrawWorldBlock(piece.item, cell, light);
            itemRenderer->SetPackLight(-1, -1);
        }
    }

    void EntityRenderer::AddModQuads(const Layer& layer, const glm::mat4& model, const FrameIn::ModLook& look,
                                     const float* tint, const FrameIn& in) {
        const float yaw = in.cameraYaw * kDeg, pitch = in.cameraPitch * kDeg;
        const glm::vec3 forward(-std::sin(yaw) * std::cos(pitch), -std::sin(pitch),
                                std::cos(yaw) * std::cos(pitch));
        const glm::vec3 right(-std::cos(yaw), 0.0f, -std::sin(yaw));
        const glm::vec3 up = glm::cross(right, forward);
        const float amount = look.overlay[3];
        const glm::vec3 wire = glm::mix(glm::vec3(tint[0], tint[1], tint[2]),
                                        glm::vec3(look.overlay[0], look.overlay[1], look.overlay[2]), amount);
        const uint32_t colour = PackColor(wire, tint[3]);
        const auto add = [&](const std::array<glm::vec3, 4>& corners) {
            if (look.wireframe)
                for (size_t i = 0; i < 4; ++i)
                    lines.push_back({corners[i], corners[(i + 1) % 4], colour, 0.4f});
            if (look.outlineWidth <= 0.0f)
                return;
            ActorOutline::Quad flat;
            for (size_t i = 0; i < 4; ++i) {
                const glm::vec3 to = glm::vec3(glm::dvec3(corners[i]) - in.camera);
                const float depth = glm::dot(to, forward);
                constexpr float kNear = 0.05f;
                if (depth < kNear)
                    return;
                flat[i] = {glm::dot(to, right) / depth, glm::dot(to, up) / depth};
                modShape.nearest =
                    modShape.outline.Empty() && i == 0 ? depth : std::min(modShape.nearest, depth);
            }
            modShape.outline.Add(flat);
        };
        const auto place = [&](const glm::mat4& pose, float x, float y, float z) {
            return glm::vec3(pose * glm::vec4(x, y, z, 1.0f));
        };
        if (layer.skin && !layer.bones.empty()) {
            const auto& vertices = layer.skin->vertices;
            for (size_t at = 0; at + 3 < vertices.size(); at += 4) {
                const SkinVertex* v = &vertices[at];
                if (v->bone >= layer.bones.size())
                    continue;
                const glm::mat4& bone = layer.bones[v->bone];
                if (bone[3][3] == 0.0f)
                    continue;
                const glm::mat4 pose = model * bone;
                std::array<glm::vec3, 4> corners;
                for (size_t i = 0; i < 4; ++i)
                    corners[i] = place(pose, v[i].x, v[i].y, v[i].z);
                add(corners);
            }
            return;
        }
        for (const attachable::Quad& quad : layer.quads) {
            std::array<glm::vec3, 4> corners;
            for (size_t i = 0; i < 4; ++i)
                corners[i] = place(model, quad.p[i].x, quad.p[i].y, quad.p[i].z);
            add(corners);
        }
    }

    void EntityRenderer::FinishModOutline(const FrameIn::ModLook& look, const FrameIn& in) {
        if (modShape.outline.Empty())
            return;
        const float pixel = in.pixelScale > 0.0f ? in.pixelScale : 0.002f;
        const auto runs = modShape.outline.Trace(pixel, look.outlineWidth * pixel);
        modShape.outline.Clear();
        if (runs.empty())
            return;
        const float yaw = in.cameraYaw * kDeg, pitch = in.cameraPitch * kDeg;
        const glm::vec3 forward(-std::sin(yaw) * std::cos(pitch), -std::sin(pitch),
                                std::cos(yaw) * std::cos(pitch));
        const glm::vec3 right(-std::cos(yaw), 0.0f, -std::sin(yaw));
        const glm::vec3 up = glm::cross(right, forward);
        FrameIn::ModMesh mesh;
        mesh.origin = in.camera;
        mesh.depthTest = !look.outlineThroughWalls;
        mesh.vertices.reserve(runs.size() * 6);
        const auto corner = [&](float x, float y) {
            const glm::vec3 at = (forward + right * x + up * y) * modShape.nearest;
            mesh.vertices.push_back({at.x, at.y, at.z, look.outlineColour, 0.0f, 0.0f});
        };
        for (const auto& run : runs) {
            corner(run.x0, run.y0);
            corner(run.x1, run.y0);
            corner(run.x1, run.y1);
            corner(run.x0, run.y0);
            corner(run.x1, run.y1);
            corner(run.x0, run.y1);
        }
        outlineMeshes.push_back(std::move(mesh));
    }

    void EntityRenderer::QueueChunkBorders(const FrameIn& in) {
        const int pcx = static_cast<int>(std::floor(in.playerPos.x)) >> 4,
                  pcz = static_cast<int>(std::floor(in.playerPos.z)) >> 4;
        const int sectionY = static_cast<int>(std::floor(in.playerPos.y)) >> 4;
        const double minY = -64.0, maxY = 320.0;
        const double x0 = pcx * 16.0, z0 = pcz * 16.0, x1 = x0 + 16.0, z1 = z0 + 16.0;
        const float thin = 1.0f / 2.5f, thick = 4.0f / 2.5f;
        const auto argb = [](int r, int g, int b) {
            return 0xFF000000u | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) |
                   static_cast<uint32_t>(r);
        };
        const uint32_t red = 0x800000FFu;
        const uint32_t cell = argb(0, 155, 155);
        const uint32_t yellow = argb(255, 255, 0);
        const uint32_t major = argb(64, 64, 255);
        for (int j = -16; j <= 32; j += 16)
            for (int i = -16; i <= 32; i += 16)
                lines.push_back({{x0 + i, minY, z0 + j}, {x0 + i, maxY, z0 + j}, red, thick});
        for (int k = 2; k < 16; k += 2) {
            const uint32_t c = k % 4 == 0 ? cell : yellow;
            lines.push_back({{x0 + k, minY, z0}, {x0 + k, maxY, z0}, c, thin});
            lines.push_back({{x0 + k, minY, z1}, {x0 + k, maxY, z1}, c, thin});
        }
        for (int k = 2; k < 16; k += 2) {
            const uint32_t c = k % 4 == 0 ? cell : yellow;
            lines.push_back({{x0, minY, z0 + k}, {x0, maxY, z0 + k}, c, thin});
            lines.push_back({{x1, minY, z0 + k}, {x1, maxY, z0 + k}, c, thin});
        }
        for (int y = static_cast<int>(minY); y <= static_cast<int>(maxY); y += 2) {
            const uint32_t c = y % 8 == 0 ? cell : yellow;
            lines.push_back({{x0, double(y), z0}, {x0, double(y), z1}, c, thin});
            lines.push_back({{x0, double(y), z1}, {x1, double(y), z1}, c, thin});
            lines.push_back({{x1, double(y), z1}, {x1, double(y), z0}, c, thin});
            lines.push_back({{x1, double(y), z0}, {x0, double(y), z0}, c, thin});
        }
        for (int j = 0; j <= 16; j += 16)
            for (int i = 0; i <= 16; i += 16)
                lines.push_back({{x0 + i, minY, z0 + j}, {x0 + i, maxY, z0 + j}, major, thick});
        AddBox({x0, sectionY * 16.0, z0}, {x1, sectionY * 16.0 + 16.0, z1}, major, thin);
        for (int y = static_cast<int>(minY); y <= static_cast<int>(maxY); y += 16) {
            lines.push_back({{x0, double(y), z0}, {x0, double(y), z1}, major, thick});
            lines.push_back({{x0, double(y), z1}, {x1, double(y), z1}, major, thick});
            lines.push_back({{x1, double(y), z1}, {x1, double(y), z0}, major, thick});
            lines.push_back({{x1, double(y), z0}, {x0, double(y), z0}, major, thick});
        }
    }

    void EntityRenderer::DrawLightning(std::span<const Entity* const> bolts, const FrameIn& in) {
        if (bolts.empty())
            return;
        std::vector<UiVertex> vertices;
        for (const Entity* bolt : bolts) {
            const auto view = views.find(bolt->runtimeId);
            const glm::dvec3 ground = view != views.end() ? view->second->pos : bolt->pos;
            // A strike flashes a few times, in another shape each time.
            const uint64_t flash =
                static_cast<uint64_t>(in.time * 4.0 + static_cast<double>(bolt->runtimeId % 4) * 0.25);
            const uint64_t seed = (bolt->runtimeId * 0x9E3779B97F4A7C15ull) ^ (flash * 0xBF58476D1CE4E5B9ull);
            AppendLightningBolt(vertices, glm::vec3(ground - in.camera), static_cast<uint32_t>(seed >> 32));
        }
        const uint32_t mesh =
            renderer->UiCreateFrameQuadMesh(vertices.data(), static_cast<uint32_t>(vertices.size()));
        if (!mesh)
            return;
        pendingMeshes.push_back(mesh);
        UiDraw draw;
        draw.mesh = mesh;
        draw.premultiplied = false;
        draw.blend = 1;
        draw.customBlend = true;
        draw.blendSrc = BlendFactor::SrcAlpha;
        draw.blendDst = BlendFactor::One;
        draw.depth = true;
        draw.depthWrite = false;
        glm::mat4 model(1.0f);
        model[3] = glm::vec4(glm::vec3(in.camera), 1.0f);
        std::copy_n(&model[0][0], 16, draw.model);
        draw.shadowOnly = shadowOnlyPass;
        draw.packKind = UiDraw::PackKind::Lightning;
        renderer->UiSubmit(UiLayer::World, draw);
    }

    void EntityRenderer::QueueFishingLines(std::span<const Entity* const> hooks,
                                           const std::vector<Entity>& entities, const FrameIn& in) {
        for (const Entity* entity : hooks) {
            const Entity& hook = *entity;
            const Entity* owner = nullptr;
            for (const Entity& o : entities)
                if (o.uniqueId == hook.ownerUid && !o.isItem) {
                    owner = &o;
                    break;
                }
            const auto hv = views.find(hook.runtimeId);
            if (!owner || hv == views.end())
                continue;
            const auto ov = views.find(owner->runtimeId);
            const double ownerYaw = ov != views.end() ? ov->second->yaw : owner->yaw;
            const glm::dvec3 ownerPos = ov != views.end() ? ov->second->pos : owner->pos;
            glm::dvec3 hand;
            if (owner->isSelf && in.firstPerson) {
                const double yr = in.cameraYaw * kDeg, pr = in.cameraPitch * kDeg;
                const glm::dvec3 fwd(-std::sin(yr) * std::cos(pr), -std::sin(pr),
                                     std::cos(yr) * std::cos(pr));
                const glm::dvec3 rgt(-std::cos(yr), 0.0, -std::sin(yr));
                const glm::dvec3 upv = glm::cross(rgt, fwd);
                hand = in.camera + fwd * 0.65 + rgt * 0.38 - upv * 0.32;
            } else {
                const double f = ownerYaw * kDeg, s = std::sin(f), c = std::cos(f);
                hand = ownerPos + glm::dvec3(-c * 0.35 - s * 0.8,
                                             1.62 * 0.8 + (owner->Has(flag::Sneaking) ? -0.1875 : 0.0),
                                             -s * 0.35 + c * 0.8);
            }
            const glm::dvec3 hookPos = hv->second->pos;
            const glm::dvec3 rel = hand - (hookPos + glm::dvec3(0.0, 0.25, 0.0));
            glm::dvec3 previous = hookPos + glm::dvec3(0.0, 0.25, 0.0);
            for (int i = 1; i <= 16; i++) {
                const double p = i / 16.0;
                const glm::dvec3 point =
                    hookPos + glm::dvec3(rel.x * p, rel.y * (p * p + p) * 0.5 + 0.25, rel.z * p);
                lines.push_back({previous, point, 0xFF000000u, 0.4f});
                previous = point;
            }
        }
    }

    void EntityRenderer::AddBox(const glm::dvec3& lo, const glm::dvec3& hi, uint32_t colour, float width) {
        const glm::dvec3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z},
                                 {lo.x, lo.y, hi.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z},
                                 {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
        static const int edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                         {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto& e : edges)
            lines.push_back({c[e[0]], c[e[1]], colour, width});
    }

    void EntityRenderer::AddShapeOutline(const std::vector<std::pair<glm::dvec3, glm::dvec3>>& boxes,
                                         uint32_t colour) {
        if (boxes.empty())
            return;
        std::vector<double> c[3];
        for (const auto& [lo, hi] : boxes)
            for (int a = 0; a < 3; a++) {
                c[a].push_back(lo[a]);
                c[a].push_back(hi[a]);
            }
        for (auto& v : c) {
            std::ranges::sort(v);
            v.erase(std::unique(v.begin(), v.end(),
                                [](double x, double y) {
                                    return std::fabs(x - y) < 1e-6;
                                }),
                    v.end());
        }
        const int n[3] = {static_cast<int>(c[0].size()) - 1, static_cast<int>(c[1].size()) - 1,
                          static_cast<int>(c[2].size()) - 1};
        if (n[0] < 1 || n[1] < 1 || n[2] < 1)
            return;
        const auto filled = [&](int i, int j, int k) {
            if (i < 0 || j < 0 || k < 0 || i >= n[0] || j >= n[1] || k >= n[2])
                return false;
            const glm::dvec3 centre((c[0][i] + c[0][i + 1]) * 0.5, (c[1][j] + c[1][j + 1]) * 0.5,
                                    (c[2][k] + c[2][k + 1]) * 0.5);
            for (const auto& [lo, hi] : boxes)
                if (centre.x > lo.x && centre.x < hi.x && centre.y > lo.y && centre.y < hi.y &&
                    centre.z > lo.z && centre.z < hi.z)
                    return true;
            return false;
        };
        for (int axis = 0; axis < 3; axis++) {
            const int u = (axis + 1) % 3, w = (axis + 2) % 3;
            for (int pu = 0; pu <= n[u]; pu++)
                for (int pw = 0; pw <= n[w]; pw++) {
                    int runStart = -1;
                    for (int t = 0; t <= n[axis]; t++) {
                        bool edge = false;
                        if (t < n[axis]) {
                            bool f[4];
                            for (int du = 0; du < 2; du++)
                                for (int dw = 0; dw < 2; dw++) {
                                    int idx[3];
                                    idx[axis] = t;
                                    idx[u] = pu - 1 + du;
                                    idx[w] = pw - 1 + dw;
                                    f[du * 2 + dw] = filled(idx[0], idx[1], idx[2]);
                                }
                            const int count = f[0] + f[1] + f[2] + f[3];
                            edge = count == 1 || count == 3 || (count == 2 && f[0] == f[3]);
                        }
                        if (edge && runStart < 0)
                            runStart = t;
                        if (!edge && runStart >= 0) {
                            glm::dvec3 a, b;
                            a[axis] = c[axis][runStart];
                            b[axis] = c[axis][t];
                            a[u] = b[u] = c[u][pu];
                            a[w] = b[w] = c[w][pw];
                            lines.push_back({a, b, colour});
                            runStart = -1;
                        }
                    }
                }
        }
    }

    void EntityRenderer::DrawLines(const FrameIn& in) {
        if (lines.empty())
            return;
        const double pixel = in.pixelScale > 0.0f ? in.pixelScale : 0.002;
        size_t lineIndex = 0;
        std::vector<Line> pieces;
        pieces.reserve(lines.size() * 2);
        const auto lerpColour = [](uint32_t c0, uint32_t c1, double t) {
            uint32_t out = 0;
            for (int sh = 0; sh < 32; sh += 8) {
                const double v0 = (c0 >> sh) & 0xFF, v1 = (c1 >> sh) & 0xFF;
                out |= static_cast<uint32_t>(std::lround(v0 + (v1 - v0) * t)) << sh;
            }
            return out;
        };
        size_t outlineFirstPiece = static_cast<size_t>(-1);
        for (size_t li = 0; li < lines.size(); li++) {
            const Line& l = lines[li];
            if (li == outlineLineStart)
                outlineFirstPiece = pieces.size();
            const double len = glm::length(l.b - l.a);
            constexpr double most = 256; // pieces, of lines longer than the view
            const int n = len > 8.0 ? static_cast<int>(std::min(std::ceil(len / 8.0), most)) : 1;
            const uint32_t endColour = l.colourEnd ? l.colourEnd : l.colour;
            for (int i = 0; i < n; i++) {
                const double t0 = static_cast<double>(i) / n, t1 = static_cast<double>(i + 1) / n;
                pieces.push_back({l.a + (l.b - l.a) * t0, l.a + (l.b - l.a) * t1,
                                  lerpColour(l.colour, endColour, t0), l.width,
                                  lerpColour(l.colour, endColour, t1)});
            }
        }
        if (outlineFirstPiece == static_cast<size_t>(-1))
            outlineFirstPiece = pieces.size();
        std::vector<UiVertex> vertices;
        vertices.reserve(pieces.size() * 4);
        double halfWidth = in.lineWidthPx * 0.5 * pixel;
        // Classic selection uses twelve line primitives at native resolution.
        // Our world pipeline submits triangles, so expand each edge by half a
        // pixel in screen space, independent of FOV, distance and view angle.
        const bool thinOutline = in.bedrockOutline && !in.upscaledOutline;
        glm::vec3 forward{};
        if (thinOutline && outlineFirstPiece < pieces.size()) {
            const float yaw = glm::radians(in.cameraYaw), pitch = glm::radians(in.cameraPitch);
            forward = {-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
        }
        for (const Line& l : pieces) {
            if (lineIndex == outlineFirstPiece && in.upscaledOutline) {
                const auto center = (in.outlineLo + in.outlineHi) * 0.5;
                const float distance = static_cast<float>(glm::distance(center, in.camera));
                const float factor = (distance - 2.0f) * 0.5f;
                halfWidth = factor > 3.0f ? 0.001f : 0.003f / std::max(1.0f, factor);
            }
            const bool outline = lineIndex++ >= outlineFirstPiece;
            const bool thin = outline && thinOutline;
            // The outside of a triangle strip can fall behind an adjoining
            // face (notably the floor). Bias toward the eye by a pixel without
            // changing the projected endpoints or disabling depth testing.
            const float layer = outline && in.bedrockOutline
                                    ? 1.0f - static_cast<float>(std::min(pixel, 0.003))
                                : outline ? 0.99975586f
                                          : 1.0f;
            const glm::vec3 a = glm::vec3(l.a - in.camera) * layer, b = glm::vec3(l.b - in.camera) * layer;
            const glm::vec3 dir = b - a;
            const float length = glm::length(dir);
            if (length < 1e-5f)
                continue;
            const glm::vec3 mid = (a + b) * 0.5f;
            const glm::vec3 normal = glm::cross(dir, mid);
            const glm::vec3 side = thin ? normal - forward * glm::dot(normal, forward) : normal;
            if (glm::length(side) < 1e-8f)
                continue;
            const auto radius = [&](glm::vec3 point) {
                if (thin)
                    return static_cast<float>(0.5 * pixel * glm::dot(point, forward));
                return static_cast<float>(halfWidth * l.width * glm::length(point));
            };
            const float halfA = radius(a), halfB = radius(b);
            const glm::vec3 sideDir = glm::normalize(side);
            const glm::vec3 along = dir / length;
            const glm::vec3 p0 = thin ? a : a - along * halfA;
            const glm::vec3 p1 = thin ? b : b + along * halfB;
            const glm::vec3 sideA = sideDir * halfA, sideB = sideDir * halfB;
            const uint32_t endColour = l.colourEnd ? l.colourEnd : l.colour;
            vertices.push_back({(p0 - sideA).x, (p0 - sideA).y, (p0 - sideA).z, l.colour, 0.0f, 0.0f});
            vertices.push_back({(p0 + sideA).x, (p0 + sideA).y, (p0 + sideA).z, l.colour, 0.0f, 0.0f});
            vertices.push_back({(p1 + sideB).x, (p1 + sideB).y, (p1 + sideB).z, endColour, 0.0f, 0.0f});
            vertices.push_back({(p1 - sideB).x, (p1 - sideB).y, (p1 - sideB).z, endColour, 0.0f, 0.0f});
        }
        lines.clear();
        if (vertices.empty())
            return;
        const uint32_t mesh =
            renderer->UiCreateFrameQuadMesh(vertices.data(), static_cast<uint32_t>(vertices.size()));
        if (!mesh)
            return;
        pendingMeshes.push_back(mesh);
        UiDraw draw;
        draw.mesh = mesh;
        draw.premultiplied = false;
        draw.blend = 1;
        draw.depth = true;
        draw.depthWrite = false;
        glm::mat4 model(1.0f);
        model[3] = glm::vec4(static_cast<float>(in.camera.x), static_cast<float>(in.camera.y),
                             static_cast<float>(in.camera.z), 1.0f);
        std::copy_n(&model[0][0], 16, draw.model);
        draw.shadowOnly = shadowOnlyPass;
        draw.packKind = UiDraw::PackKind::Line;
        renderer->UiSubmit(UiLayer::World, draw);
    }

    void EntityRenderer::DrawModMeshes(const FrameIn& in) {
        const auto show = [&](const FrameIn::ModMesh& m) {
            if (!m.mesh && m.vertices.size() < 3)
                return;
            std::vector<uint32_t> indices(m.vertices.size() - m.vertices.size() % 3);
            for (uint32_t i = 0; i < indices.size(); i++)
                indices[i] = i;
            const uint32_t mesh =
                m.mesh
                    ? m.mesh
                    : renderer->UiCreateFrameMesh(m.vertices.data(), static_cast<uint32_t>(m.vertices.size()),
                                                  indices.data(), static_cast<uint32_t>(indices.size()));
            if (!mesh)
                return;
            if (!m.mesh)
                pendingMeshes.push_back(mesh);
            UiDraw draw;
            draw.mesh = mesh;
            draw.texture = m.texture;
            draw.premultiplied = false;
            draw.blend = 1;
            draw.depth = m.depthTest;
            draw.depthWrite = false;
            draw.packKind = UiDraw::PackKind::ModMesh;
            glm::mat4 model(1.0f);
            model[3] = glm::vec4(glm::vec3(m.origin), 1.0f);
            std::copy_n(&model[0][0], 16, draw.model);
            renderer->UiSubmit(UiLayer::World, draw);
        };
        if (in.modMeshes)
            std::ranges::for_each(*in.modMeshes, show);
        std::ranges::for_each(outlineMeshes, show);
        outlineMeshes.clear();
    }

    // Implicit damping keeps the response stable when frame times vary.
    static glm::mat4 SpringModel(const EntityRenderer::FrameIn::AttachedMesh& m, double time) {
        auto& state = *m.spring;
        glm::mat4 model = *m.anchorModel;
        const glm::dvec3 pos(model[3]);
        const double elapsed = time - state.time;
        const auto delta = pos - state.previous;
        if (state.time < 0 || elapsed < 0 || elapsed > 0.25 || glm::dot(delta, delta) > 16) {
            state.bend = state.velocity = glm::dvec3(0);
        } else if (elapsed > 0) {
            const int steps = static_cast<int>(std::ceil(elapsed * 120));
            const double dt = elapsed / steps;
            const glm::dvec3 down = -glm::dvec3(model[1]);
            const glm::dvec3 gravity(0, -9.81 * m.gravity, 0);
            state.velocity -= glm::cross(down, delta) * 12.0;
            for (int i = 0; i < steps; ++i) {
                // A small rotation moves the tip by the cross product of bend and rest direction.
                const auto torque = glm::cross(down + glm::cross(state.bend, down), gravity);
                state.velocity = (state.velocity + dt * (torque - double(m.stiffness) * state.bend)) /
                                 (1 + dt * (m.damping + dt * m.stiffness));
                state.bend += state.velocity * dt;
                const double angle = glm::length(state.bend);
                if (angle > m.maxAngle) {
                    const auto axis = state.bend / angle;
                    state.bend = axis * double(m.maxAngle);
                    state.velocity -= axis * std::max(0.0, glm::dot(axis, state.velocity));
                }
            }
        }
        state.time = time;
        state.previous = pos;
        const double angle = glm::length(state.bend);
        if (angle > 1e-6) {
            const auto origin = model[3];
            model = glm::rotate(glm::mat4(1), float(angle), glm::vec3(state.bend / angle)) * model;
            model[3] = origin;
        }
        return model;
    }

    void EntityRenderer::DrawAttachedMeshes(const std::vector<Entity>& entities, const FrameIn& in) {
        if (!in.attachedMeshes)
            return;
        for (const FrameIn::AttachedMesh& m : *in.attachedMeshes) {
            if (m.vertices.size() < 3 || (m.spring && !m.anchorModel))
                continue;
            const Entity* target = nullptr;
            for (const Entity& e : entities)
                if (m.entity == 0 ? e.isSelf : e.runtimeId == m.entity) {
                    target = &e;
                    break;
                }
            if (!target)
                continue;
            if (target->isSelf && in.firstPerson && m.hideInFirstPerson)
                continue;
            if (HiddenByPlugin(*target, in))
                continue;

            const auto found = views.find(target->runtimeId);
            if (found == views.end() || !found->second)
                continue;
            const View& v = *found->second;
            const double kRad = 3.14159265358979323846 / 180.0;
            const bool head = m.anchor == 1;
            const double yaw = (m.anchor == 2 ? 0.0 : (head ? v.headYaw : v.yaw)) * kRad;
            const double pitch = head ? v.pitch * kRad : 0.0;

            const glm::dvec3 left(std::cos(yaw), 0.0, std::sin(yaw));
            const glm::dvec3 forward(-std::sin(yaw) * std::cos(pitch), -std::sin(pitch),
                                     std::cos(yaw) * std::cos(pitch));
            const glm::dvec3 up = glm::cross(forward, left);
            glm::dvec3 origin = v.pos;
            if (head) {
                const float h = target->boxHeight > 0.0f ? target->boxHeight : 1.8f;
                origin.y += target->isPlayer ? 1.62 : h * 0.9;
            }
            std::vector<uint32_t> indices(m.vertices.size() - m.vertices.size() % 3);
            for (uint32_t i = 0; i < indices.size(); i++)
                indices[i] = i;
            const uint32_t mesh =
                renderer->UiCreateFrameMesh(m.vertices.data(), static_cast<uint32_t>(m.vertices.size()),
                                            indices.data(), static_cast<uint32_t>(indices.size()));
            if (!mesh)
                continue;
            pendingMeshes.push_back(mesh);
            UiDraw draw;
            draw.mesh = mesh;
            draw.texture = m.texture;
            draw.premultiplied = false;
            draw.blend = 1;
            draw.depth = m.depthTest;
            draw.depthWrite = false;
            draw.packKind = UiDraw::PackKind::ModMesh;
            glm::mat4 model(1.0f);
            model[0] = glm::vec4(glm::vec3(left), 0.0f);
            model[1] = glm::vec4(glm::vec3(up), 0.0f);
            model[2] = glm::vec4(glm::vec3(forward), 0.0f);
            model[3] = glm::vec4(glm::vec3(origin), 1.0f);
            if (m.spring)
                model = SpringModel(m, in.time);
            std::copy_n(&model[0][0], 16, draw.model);
            renderer->UiSubmit(UiLayer::World, draw);
        }
    }

}
