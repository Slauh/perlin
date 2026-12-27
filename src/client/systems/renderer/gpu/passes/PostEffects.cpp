#include "client/systems/renderer/gpu/passes/PostTargets.hpp"
#include "client/systems/renderer/gpu/passes/MenuBlurKernel.hpp"
#include "client/systems/renderer/gpu/passes/PostEffectPlan.hpp"
#include "client/systems/renderer/gpu/context/RenderContextRhi.hpp"
#include "util/Env.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <type_traits>

namespace perlin {
    using namespace post;

    namespace {
        // u_bloomParams.x in bloom.slang.
        constexpr float kExtractBloom = 0.0f;
        constexpr float kDownsampleBloom = 1.0f;
        constexpr float kUpsampleBloom = 2.0f;
        constexpr float kSunRays = 3.0f;
        constexpr size_t kSunGlowSlot = 25;
    }

    void RenderContext_rhi::FullscreenPass(View view, Program program, conduit::format colorFormat,
                                           uint32_t w, uint32_t h, bool additive,
                                           const conduit::rect* scissor) {
        ViewData& viewData = views[static_cast<size_t>(view)];
        viewData.x = viewData.y = 0;
        viewData.w = w;
        viewData.h = h;
        viewData.colorFormat = colorFormat;
        viewData.depthFormat = conduit::format::unknown;
        DrawState state = Base(program, false, false, conduit::compare_op::always);
        state.layout = gpu::VertexLayout::Position;
        state.mask = conduit::color_mask::all;
        state.cull = conduit::cull_mode::none;
        if (view == View::BlurDown && !plan.softened) {
            state.blend = true;
            state.srcColor = state.srcAlpha = conduit::blend_factor::one;
            state.dstColor = state.dstAlpha = conduit::blend_factor::inv_src_alpha;
        } else if (additive) {
            state.blend = true;
            state.srcColor = state.srcAlpha = conduit::blend_factor::one;
            state.dstColor = state.dstAlpha = conduit::blend_factor::one;
        }
        Submit(view, state, {screenTri, 0}, nullptr, conduit::index_type::u32, 0, 3, scissor);
    }

    void RenderContext_rhi::RecordBloom(float strength) {
        const float threshold = 0.82f - 0.12f * std::clamp(strength, 0.0f, 1.0f);
        const float W = static_cast<float>(std::max(1, width)), H = static_cast<float>(std::max(1, height));
        uni.Vec4("u_post", 0.0f, kOrigin, 0.0f, 0.0f);
        const bool bounded = post.worldFormat == conduit::format::rgba8_unorm &&
                             builtinPrograms[static_cast<size_t>(Program::Bloom)] && !PackRunning();
        const float cutoff = gpu::BloomPartialCutoff(threshold, bounded);
        const int paramsId = uni.Id("u_bloomParams");
        const int texelId = uni.Id("u_bloomTexel");
        constexpr int bloomLevels = std::extent_v<decltype(post.bloomW)>;
        const auto pass = [&](View view, int target, conduit::texture_handle source, float sourceScale,
                              float mode, bool additive) {
            const float params[4] = {mode, threshold, gpu::kBloomKnee, 0.0f};
            uni.Set(paramsId, params, 4);
            const bool fromWorld = source == post.worldColor && plan.scaled;
            const bool exactTent = additive && mode == kUpsampleBloom && target + 1 < bloomLevels &&
                                   static_cast<float>(post.bloomW[target + 1]) * sourceScale == W &&
                                   static_cast<float>(post.bloomH[target + 1]) * sourceScale == H;
            const float texel[4] = {
                fromWorld ? 1.0f / static_cast<float>(std::max(1, plan.w)) : sourceScale / W,
                fromWorld ? 1.0f / static_cast<float>(std::max(1, plan.h)) : sourceScale / H,
                view == View::Bloom0 ? cutoff : 0.0f, exactTent ? 1.0f : 0.0f};
            uni.Set(texelId, texel, 4);
            BindTexture("s_cur", source, gpu::SamplerKind::LinearClamp);
            FullscreenPass(view, Program::Bloom, kPostColor, post.bloomW[target], post.bloomH[target],
                           additive);
        };
        pass(View::Bloom0, 0, post.worldColor, 1.0f, kExtractBloom, false);
        pass(View::Bloom1, 1, post.bloom[0], 2.0f, kDownsampleBloom, false);
        pass(View::Bloom2, 2, post.bloom[1], 4.0f, kDownsampleBloom, false);
        pass(View::Bloom3, 3, post.bloom[2], 8.0f, kDownsampleBloom, false);
        pass(View::Bloom4, 2, post.bloom[3], 16.0f, kUpsampleBloom, true);
        pass(View::Bloom5, 1, post.bloom[2], 8.0f, kUpsampleBloom, true);
        pass(View::Bloom6, 0, post.bloom[1], 4.0f, kUpsampleBloom, true);
        RecordSunRays(W, H);
    }

    void RenderContext_rhi::RecordSunRays(float W, float H) {
        const SkyFrame& sky = frame.sky;
        if (!packActive || javaActive || !sky.enabled || frame.cameraMedium != 0)
            return;
        const float sunY = std::cos(sky.sunAngle);
        if (sunY < -0.06f)
            return;
        const glm::vec4 dir(-std::sin(sky.sunAngle), sunY, 0.0f, 0.0f);
        const glm::vec4 clip =
            glm::make_mat4(frame.skyViewProjection) * glm::vec4(glm::vec3(dir) * 100.0f, 1.0f);
        if (clip.w <= 0.001f)
            return;
        float sx = clip.x / clip.w * 0.5f + 0.5f;
        float sy = clip.y / clip.w * 0.5f + 0.5f;
        if (kOrigin < 0.5f)
            sy = 1.0f - sy;
        const float off = std::max(std::max(-sx, sx - 1.0f), std::max(-sy, sy - 1.0f));
        const float onScreen = 1.0f - std::clamp(off / 0.6f, 0.0f, 1.0f);
        const float low = 1.0f - std::clamp((sunY - 0.05f) / 0.6f, 0.0f, 1.0f);
        const float rain = std::clamp((1.0f - sky.rainBrightness) * 2.0f, 0.0f, 1.0f);
        const float strength = onScreen * (0.35f + 0.65f * low) * (1.0f - rain) *
                               std::clamp((sunY + 0.06f) / 0.1f, 0.0f, 1.0f) * 0.7f *
                               frame.packSettings[kSunGlowSlot];
        if (strength < 0.01f)
            return;
        const float warm = low;
        uni.Vec4("u_post", 0.0f, kOrigin, 0.0f, 0.0f);
        uni.Vec4("u_bloomParams", kSunRays, 0.0f, 0.0f, 0.0f);
        uni.Vec4("u_bloomTexel", 1.0f / std::max(1.0f, W * 0.25f), 1.0f / std::max(1.0f, H * 0.25f),
                 W / std::max(1.0f, H), 0.0f);
        uni.Vec4("u_rays", sx, sy, strength, 2.2f);
        uni.Vec4("u_raysColor", 1.0f, 0.92f - 0.18f * warm, 0.82f - 0.36f * warm, 1.0f);
        BindTexture("s_cur", post.bloom[1], gpu::SamplerKind::LinearClamp);
        FullscreenPass(View::Bloom6, Program::Bloom, kPostColor, post.bloomW[0], post.bloomH[0], true);
    }

    conduit::texture_handle RenderContext_rhi::RecordUpscale(conduit::texture_handle source, uint32_t sourceW,
                                                             uint32_t sourceH) {
        const FrameParams& params = frame;
        const float sharp = std::clamp(params.upscaleSharpness, 0.0f, 1.0f);
        const bool sharpen = sharp > 0.001f && ProgramIndex(Program::Upscale) >= 0;
        const uint32_t W = static_cast<uint32_t>(width), H = static_cast<uint32_t>(height);
        const auto spatialPass = [&](View view, conduit::texture_handle from, float mode, uint32_t fromW,
                                     uint32_t fromH) {
            uni.Vec4("u_post", 0.0f, kOrigin, 0.0f, 0.0f);
            const bool output = plan.fusedSpatial && (view == View::Up1 || !sharpen);
            uni.Vec4("u_up", mode, sharp, 0.0f, output ? 1.0f : 0.0f);
            uni.Vec4("u_upSize", static_cast<float>(fromW), static_cast<float>(fromH), static_cast<float>(W),
                     static_cast<float>(H));
            BindTexture("s_cur", from, gpu::SamplerKind::LinearClamp);
            FullscreenPass(view, Program::Upscale, output ? gpu.TargetFormat() : kPostColor, W, H, false);
        };
        if (!plan.temporal) {
            post.upHistoryValid = false;
            spatialPass(View::Up0, source, gpu::upscale_shader::SpatialMode(params.upscaler), sourceW,
                        sourceH);
            if (!sharpen)
                return plan.fusedSpatial ? conduit::texture_handle{} : post.up[0];
            spatialPass(View::Up1, post.up[0], gpu::upscale_shader::kSharpen, W, H);
            return plan.fusedSpatial ? conduit::texture_handle{} : post.up[1];
        }

        const int write = 1 - post.upHistory;
        const int read = post.upHistory;
        constexpr double maxHistoryAgeSeconds = 0.25;
        constexpr double maxProjectionDelta = 0.025;
        const bool useHistory = post.upHistoryValid && cam.havePrev && !cam.teleported &&
                                cam.firstPerson == cam.prevFirstPerson && cam.time >= cam.prevTime &&
                                cam.time - cam.prevTime < maxHistoryAgeSeconds &&
                                std::abs(cam.prevProj[0][0] - cam.proj[0][0]) < maxProjectionDelta &&
                                std::abs(cam.prevProj[1][1] - cam.proj[1][1]) < maxProjectionDelta;
        const double ratio = static_cast<double>(sourceW) / static_cast<double>(std::max(1u, W));
        const float alpha = static_cast<float>(0.08 + (1.0 - std::min(1.0, ratio)) * 0.2);
        const float ySign = kOrigin > 0.5f ? 1.0f : -1.0f;
        const glm::dmat4 shift = glm::translate(glm::dmat4(1.0), cam.eye);
        const glm::dmat4 curVp = cam.proj * cam.view * shift;
        const glm::dmat4 prevVp = cam.prevProj * cam.prevView * shift;
        float invVp[16], prevVpF[16];
        StoreMatrix(glm::inverse(curVp), invVp);
        StoreMatrix(prevVp, prevVpF);
        uni.Vec4("u_post", 0.0f, kOrigin, 0.0f, 0.0f);
        uni.Vec4("u_taa", alpha, useHistory ? 1.0f : 0.0f, ySign, 0.0f);
        uni.Vec4("u_taaSize", static_cast<float>(sourceW), static_cast<float>(sourceH), static_cast<float>(W),
                 static_cast<float>(H));
        uni.Vec4("u_taaJit", plan.jitterUv[0], plan.jitterUv[1], 0.0f, 0.0f);
        uni.Mat4("u_taaInvVp", invVp);
        uni.Mat4("u_taaPrevVp", prevVpF);
        BindTexture("s_cur", source, gpu::SamplerKind::PointClamp);
        BindTexture("s_depth", plan.packUpscale ? post.packDepth : post.worldDepth,
                    gpu::SamplerKind::PointClamp);
        BindTexture("s_hist", post.up[read], gpu::SamplerKind::LinearClamp);
        FullscreenPass(View::Up0, Program::Temporal, kPostColor, W, H, false);
        post.upHistory = write;
        post.upHistoryValid = true;
        if (!sharpen)
            return post.up[write];
        spatialPass(View::Up1, post.up[write], gpu::upscale_shader::kSharpen, W, H);
        return plan.fusedSpatial ? conduit::texture_handle{} : post.up[2];
    }

    void RenderContext_rhi::TrackObjectMotion(std::array<float, 3> centre, std::array<float, 3> movement,
                                              float radius, float halfHeight) {
        if (plan.blur && frame.motionBlur > 0.001f && frame.menuBlur <= 0.01f)
            objectMotion.push_back({glm::make_vec3(centre.data()), glm::make_vec3(movement.data()), radius,
                                    halfHeight});
    }

    // One residual motion vector and a reversed-Z interval per 6x6 cell.
    // Binning happens once per visible actor, independent of mesh or bone count.
    // The post shader tests actual pixel depth before using a cell.
    bool RenderContext_rhi::BuildVelocityField(float shutter) {
        if (objectMotion.empty() || !(shutter > 0.0f))
            return false;
        constexpr int cell = 6;
        const int w = (plan.w + cell - 1) / cell;
        const int h = (plan.h + cell - 1) / cell;
        const glm::vec2 size(plan.w, plan.h);
        const glm::mat4 current(cam.proj * cam.relativeView);
        const glm::mat4 previous(cam.proj * cam.prevRelativeView *
                                 glm::translate(glm::dmat4(1.0), cam.eye - cam.prevEye));
        const auto project = [](glm::vec4 p) { return glm::vec2(p.x, -p.y) * (0.5f / p.w); };
        const auto encode = [](float pixels) {
            const float x = std::clamp(pixels, -127.0f, 127.0f);
            return static_cast<uint8_t>(128 + std::lround(std::copysign(std::sqrt(std::abs(x) * 127.0f), x)));
        };
        const auto depthCode = [&](float distance) {
            const double z = cam.proj[3][2] / std::max(0.001f, distance) - cam.proj[2][2];
            return std::clamp(255.0 + 16.0 * std::log2(std::max(z, 0.00001)), 1.0, 255.0);
        };
        // The camera basis is identical for every actor in this frame.
        const auto radial = [&](int row) { return std::hypot(current[0][row], current[2][row]); };
        const float radialScale[] = {radial(0), radial(1), 0.0f, radial(3)};
        const bool fresh = !velocityField.handle;
        gpu::VelocityRegion occupied{w, h, 0, 0};
        bool active = false;
        for (const auto& obj : objectMotion) {
            const glm::vec4 p = current * glm::vec4(obj.centre, 1.0f);
            const glm::vec4 a = previous * glm::vec4(obj.centre, 1.0f);
            const glm::vec4 b = previous * glm::vec4(obj.centre + obj.displacement, 1.0f);
            if (!(p.w > 0.05f && a.w > 0.05f && b.w > 0.05f))
                continue;
            const glm::vec2 speed = (project(b) - project(a)) * size * shutter;
            const float length2 = glm::dot(speed, speed);
            if (!(length2 > 0.0625f && std::isfinite(length2)))
                continue;
            const auto axis = [&](int row) {
                return radialScale[row] * obj.radius +
                       std::abs(current[1][row]) * obj.halfHeight;
            };
            const float range = axis(3);
            const glm::vec2 centre = project(p);
            const glm::vec2 span = (glm::vec2(axis(0), axis(1)) * 0.5f + glm::abs(centre) * range) /
                                   std::max(p.w - range, 0.05f);
            const glm::vec2 lo = (centre + glm::vec2(0.5f) - span) * size;
            const glm::vec2 hi = (centre + glm::vec2(0.5f) + span) * size;
            if (!(hi.x >= 0 && hi.y >= 0 && lo.x < size.x && lo.y < size.y && range >= 0))
                continue;
            const int left = static_cast<int>(std::max(lo.x, 0.0f)) / cell;
            const int top = static_cast<int>(std::max(lo.y, 0.0f)) / cell;
            const int right = std::min(w - 1, static_cast<int>(std::min(hi.x, size.x)) / cell);
            const int bottom = std::min(h - 1, static_cast<int>(std::min(hi.y, size.y)) / cell);
            if (!active) {
                if (fresh)
                    velocityCells.assign(static_cast<size_t>(w) * h, {});
                else
                    previousVelocity.Clear(velocityCells.data(), w);
                active = true;
            }
            occupied.Include({left, top, right + 1, bottom + 1});
            const std::array<uint8_t, 4> packed{
                encode(speed.x), encode(speed.y), static_cast<uint8_t>(depthCode(p.w + range)),
                static_cast<uint8_t>(std::ceil(depthCode(p.w - range)))};
            for (int y = top; y <= bottom; ++y) {
                auto* row = velocityCells.data() + y * w;
                for (int x = left; x <= right; ++x)
                    if (packed[3] >= row[x][3])
                        row[x] = packed;
            }
        }
        if (!active)
            return false;
        if (!velocityField.handle &&
            !MakeTexture(velocityField, w, h, 1, 1, conduit::format::rgba8_unorm,
                         gpu::SamplerKind::PointClamp, "motion vectors"))
            return false;
        auto dirty = fresh ? gpu::VelocityRegion{0, 0, w, h} : previousVelocity;
        dirty.Include(occupied);
        gpu.WriteTexture(velocityField.handle, 0, dirty.left, dirty.top, dirty.right - dirty.left,
                         dirty.bottom - dirty.top, velocityCells.data() + dirty.top * w + dirty.left,
                         w * sizeof(velocityCells[0]));
        previousVelocity = occupied;
        return true;
    }

    void RenderContext_rhi::RecordHandExposure(float strength, uint32_t w, uint32_t h) {
        const auto& current = handAnchor;
        const auto& previous = previousHandAnchor;
        if (!frame.handMotionBlur || !current.texture || current.texture != previous.texture ||
            !screenDepth || screenDepthW != w || screenDepthH != h || !cam.havePrev ||
            cam.teleported || cam.firstPerson != cam.prevFirstPerson || !cam.firstPerson ||
            views[static_cast<size_t>(View::Hand)].draws.empty())
            return;

        const glm::vec2 step = previous.uv - current.uv;
        if (glm::dot(step, step) > 0.09f)
            return;
        const float exposure = gpu::MotionShutter(strength, cam.time - cam.prevTime) * 0.32f;
        const glm::vec2 sweep = step * glm::vec2(w, h) * exposure;
        const float speed = glm::length(sweep);
        if (!(speed > 0.65f && std::isfinite(speed)))
            return;

        auto overlay = std::ranges::find_if(stages, [](const Stage& s) {
            return s.toScreen && s.views.size() > 1 && s.views.front() == View::Hand;
        });
        if (overlay == stages.end())
            return;

        // Reuse the otherwise idle menu scratch image when its format matches.
        // Other swapchain formats need the exact target used by the hand PSOs.
        const auto fmt = gpu.TargetFormat();
        conduit::texture_handle layer{};
        if (post.worldW == w && post.worldH == h && post.worldFormat == fmt) {
            layer = post.hist[1 - post.read];
        } else {
            if (post.handColor) {
                const auto* desc = gpu.Dev().get_desc(post.handColor);
                if (!desc || desc->width != w || desc->height != h || desc->format != fmt)
                    ReleasePostTexture(post.handColor);
            }
            if (!post.handColor) {
                post.handColor = MakeTarget(gpu, w, h, fmt, kColorRt, "hand exposure");
                if (post.handColor)
                    postTextures.push_back(post.handColor);
            }
            layer = post.handColor;
        }
        if (!layer)
            return;

        // Keep capture and UnderHud before the hand. The separate composite
        // precedes every GUI draw, including the crosshair and paper doll.
        Stage hands;
        hands.target.color = layer;
        hands.target.depth = screenDepth;
        hands.target.colorFormat = fmt;
        hands.target.w = w;
        hands.target.h = h;
        hands.clearColor = hands.clearDepth = true;
        hands.clear[3] = 0.0f;
        hands.views = {View::Hand};
        Stage composite;
        composite.toScreen = true;
        composite.views = {View::BlurDown};
        overlay->views.erase(overlay->views.begin());
        overlay = stages.insert(overlay, std::move(hands));
        stages.insert(overlay + 1, std::move(composite));

        const float radius = std::min(9.0f, speed);
        uni.Vec4("u_post", 0.0f, kOrigin, 0.0f, 0.0f);
        uni.Vec4("u_handSweep", step.x * exposure / speed, step.y * exposure / speed, radius, 1.0f);
        BindTexture("s_cur", layer, gpu::SamplerKind::LinearClamp);
        BindTexture("s_hist", layer, gpu::SamplerKind::LinearClamp);
        const auto bounds = handBounds.Scissor(w, h);
        const conduit::rect region{bounds.x, bounds.y, bounds.width, bounds.height};
        const bool clipped = bounds.width < w || bounds.height < h;
        FullscreenPass(View::BlurDown, Program::Post, fmt, w, h, false, clipped ? &region : nullptr);
        uni.Vec4("u_handSweep", 0.0f, 0.0f, 0.0f, 0.0f);
    }

    namespace {
        uint32_t MaskPitch(uint32_t w, uint32_t alignment) {
            return (w * 4 + alignment - 1) / alignment * alignment;
        }
    }

    void RenderContext_rhi::ReleaseBlurFeedback() {
        if (post.blurFeedback) {
            gpu.ForgetBuffer(post.blurFeedback);
            gpu.Dev().destroy(post.blurFeedback);
            post.blurFeedback = {};
        }
        post.maskPolicy = {};
    }

    void RenderContext_rhi::ReadBlurCoverage() {
        if (!post.maskPolicy.Ready(gpu.FrameNumber(), gpu.Frames()))
            return;
        // Same completed-frame rule as FinishReadbacks. Only native backends
        // schedule probes. Never wait on the GPU or map an in-flight buffer.
        const uint32_t w = (post.worldW + 15) / 16;
        const uint32_t h = (post.worldH + 15) / 16;
        const uint32_t pitch = MaskPitch(w, gpu.Caps().limits.copy_row_pitch_alignment);
        gpu.Dev().invalidate(post.blurFeedback, 0, uint64_t(pitch) * h);
        post.maskPolicy.Observe(gpu.Dev().map(post.blurFeedback), pitch, w, h);
    }

    void RenderContext_rhi::CopyBlurCoverage(conduit::command_list& list) {
        const uint32_t w = (post.worldW + 15) / 16;
        const uint32_t h = (post.worldH + 15) / 16;
        const uint32_t pitch = MaskPitch(w, gpu.Caps().limits.copy_row_pitch_alignment);
        if (!post.blurFeedback) {
            conduit::buffer_desc desc;
            desc.size = uint64_t(pitch) * h;
            desc.usage = conduit::buffer_usage::copy_dst;
            desc.memory = conduit::memory_class::readback;
            desc.name = "motion blur coverage";
            post.blurFeedback = gpu.Dev().create_buffer(desc);
            if (!post.blurFeedback)
                return;
        }
        conduit::buffer_texture_copy copy{};
        copy.buffer_row_pitch = pitch;
        copy.width = w;
        copy.height = h;
        gpu.Transition(list, post.blurMask, conduit::state::copy_src);
        list.copy_texture_to_buffer(post.blurFeedback, post.blurMask,
                                    std::span<const conduit::buffer_texture_copy>(&copy, 1));
        post.maskPolicy.Issued(gpu.FrameNumber());
    }

    // Both textures are tied to the world target lifetime. A missing allocation
    // or pending pipeline leaves the normal per-tap depth path intact.
    bool RenderContext_rhi::RecordBlurMask() {
        const auto at = std::ranges::find_if(stages, [](const Stage& stage) {
            return stage.views.size() == 1 && stage.views.front() == View::Blur;
        });
        if (at == stages.end())
            return false;
        const uint32_t w = (post.worldW + 15) / 16;
        const uint32_t h = (post.worldH + 15) / 16;
        constexpr auto rangeFormat = conduit::format::rgba16_float;
        const auto ensure = [&](conduit::texture_handle& target, conduit::format fmt, const char* label) {
            if (!target) {
                target = MakeTarget(gpu, w, h, fmt, kColorRt, label);
                if (target)
                    postTextures.push_back(target);
            }
            return static_cast<bool>(target);
        };
        if (!ensure(post.blurRange, rangeFormat, "motion depth range") ||
            !ensure(post.blurMask, kPostColor, "motion depth mask"))
            return false;

        Stage passes[2];
        uni.Vec4("u_post", 0.0f, kOrigin, 0.0f, 0.0f);
        uni.Vec4("u_handSweep", 0.0f, 0.0f, 0.0f, 0.0f);
        uni.Vec4("u_aaSize", static_cast<float>(post.worldW), static_cast<float>(post.worldH),
                 static_cast<float>(w), static_cast<float>(h));
        BindTexture("s_depth", post.worldDepth, gpu::SamplerKind::PointClamp);
        BindTexture("s_hist", post.worldColor, gpu::SamplerKind::PointClamp);
        BindTexture("s_bloom", post.worldColor, gpu::SamplerKind::PointClamp);
        for (int i = 0; i < 2; ++i) {
            const View view = i == 0 ? View::BlurRange : View::BlurMask;
            Stage& stage = passes[i];
            stage.target.color = i == 0 ? post.blurRange : post.blurMask;
            stage.target.colorFormat = i == 0 ? rangeFormat : kPostColor;
            stage.target.w = w;
            stage.target.h = h;
            stage.overwrite = true;
            stage.views = {view};
            uni.Vec4("u_bloom", 0.0f, 0.0f, static_cast<float>(i + 1), 0.0f);
            BindTexture("s_cur", i == 0 ? post.worldColor : post.blurRange, gpu::SamplerKind::PointClamp);
            FullscreenPass(view, Program::Post, stage.target.colorFormat, w, h, false);
            const auto& draws = views[static_cast<size_t>(view)].draws;
            if (draws.empty() ||
                gpu.Dev().get_pipeline_status(draws.back().pipeline) != conduit::pipeline_status::ready)
                return false;
        }
        stages.insert(at, std::make_move_iterator(passes), std::make_move_iterator(passes + 2));
        return true;
    }

    void RenderContext_rhi::RecordPost() {
        if (plan.packUpscale) {
            RecordPackUpscale();
            return;
        }
        if (!plan.active || !post.worldColor)
            return;
        if (JavaChainReady()) {
            RecordJavaChain();
            if (plan.temporal)
                RecordTemporalOutput(RecordUpscale(post.javaFinal, plan.w, plan.h));
            else if (plan.finalAA)
                RecordTemporalOutput(post.javaFinal);
            return;
        }
        const FrameParams& params = frame;
        const float intensity = std::clamp(params.motionBlur, 0.0f, 1.0f);
        const float menuPx =
            plan.blur ? std::max({0.0f, params.menuBlur, params.modPost.enabled ? params.modPost.blur : 0.0f})
                      : 0.0f;
        const uint32_t worldW = static_cast<uint32_t>(plan.w), worldH = static_cast<uint32_t>(plan.h);
        const uint32_t W = static_cast<uint32_t>(width), H = static_cast<uint32_t>(height);

        if (plan.bloom)
            RecordBloom(params.bloom);

        const float frameSeconds = params.timeSeconds;
        const float elapsedSeconds = std::clamp(frameSeconds - post.lastTime, 1.0f / 480.0f, 0.1f);
        post.lastTime = frameSeconds;
        const bool builtinPost = builtinPrograms[static_cast<size_t>(Program::Post)];
        const bool motion = plan.blur && builtinPost && intensity > 0.001f && menuPx <= 0.01f;
        const bool moved = cam.eye != cam.prevEye || cam.relativeView != cam.prevRelativeView;
        bool depthIndependent = false;
        bool longTurn = false;
        float shutter = 0.0f;
        if (motion && post.histValid && post.worldDepth && cam.havePrev && !cam.teleported &&
            cam.relativeValid && cam.prevRelativeValid && cam.firstPerson == cam.prevFirstPerson &&
            (!objectMotion.empty() || moved)) {
            // Reproject in eye-relative coordinates. Use the same projection on
            // both sides so zoom and sprint FOV changes do not pump the blur.
            const glm::dvec3 travel = cam.eye - cam.prevEye;
            const glm::dmat4 delta = cam.prevRelativeView * glm::translate(glm::dmat4(1.0), travel) *
                                     glm::inverse(cam.relativeView);
            if (glm::dot(travel, travel) < 16.0 && delta[2][2] > 0.70710678) {
                float matrix[16], forward[16];
                const glm::dmat4 reprojection = cam.proj * delta * glm::inverse(cam.proj);
                const auto prediction = glm::inverse(reprojection);
                StoreMatrix(reprojection, matrix);
                StoreMatrix(prediction, forward);
                const auto finite = [](float x) { return std::isfinite(x); };
                if (std::ranges::all_of(matrix, finite) && std::ranges::all_of(forward, finite)) {
                    // Only x, y and w enter the screen projection. Test both
                    // actual transforms, including nonstandard pack projections.
                    const auto ignoresDepth = [](const glm::dmat4& m) {
                        return m[2].x == 0.0 && m[2].y == 0.0 && m[2].w == 0.0;
                    };
                    depthIndependent = ignoresDepth(reprojection) && ignoresDepth(prediction);
                    shutter = gpu::MotionShutter(intensity, cam.time - cam.prevTime);
                    // Estimate the projected center sweep only to schedule
                    // the optimization. The shader verifies actual depth bounds.
                    const double dx = reprojection[3].x * worldW;
                    const double dy = reprojection[3].y * worldH;
                    longTurn = (dx * dx + dy * dy) * shutter * shutter > 64.0 * 64.0;
                    uni.Mat4("u_blurReprojection", matrix);
                    uni.Mat4("u_blurForward", forward);
                }
            }
        }
        const bool velocities = BuildVelocityField(shutter);
        if (!moved && !velocities)
            shutter = 0.0f;
        // Record the exact shader decision for the later depth store policy.
        // Keep the default conservative for external and early-return paths.
        plan.colorOnlyBlur = motion && (shutter == 0.0f || (depthIndependent && !velocities));
        // External post shaders retain their original history interface.
        const float historyWeight = !builtinPost && plan.blur && post.histValid && !(menuPx > 0.01f)
                                        ? std::pow(0.95f * intensity, elapsedSeconds * 60.0f)
                                        : 0.0f;
        const bool filtered = !stages.empty() && std::ranges::any_of(stages, [](const Stage& s) {
            return !s.views.empty() && s.views.front() == View::Up0;
        });
        // For a native UNORM presentation with no downstream consumers,
        // BlurOut would just copy the intermediate image. Run the gather
        // directly in that stage. Keep Blur empty so RunStage skips its RT.
        const auto target = gpu.TargetFormat();
        const bool native = gpu.Api() == conduit::api::d3d12 || gpu.Api() == conduit::api::vulkan;
        const bool unorm = target == conduit::format::rgba8_unorm || target == conduit::format::bgra8_unorm;
        const bool direct = motion && shutter > 0.0f && native && unorm && post.worldFormat == kPostColor &&
                            worldW == W && worldH == H && !filtered && !plan.temporal && !plan.softened &&
                            !plan.fusedSpatial && !plan.sceneCopy && !plan.bloom && params.antiAliasing == 0 &&
                            !params.modPost.enabled && !packActive && !javaActive && !PackRunning() &&
                            !PERLIN_ENV("PERLIN_NO_POST_FUSION");
        const bool depthMask = native && longTurn && shutter > 0.0f && !depthIndependent &&
                               intensity >= 0.75f && worldH >= 720 && !plan.softened &&
                               !javaActive && !packActive && !PackRunning() &&
                               post.maskPolicy.UseMask(gpu.FrameNumber()) && RecordBlurMask();
        plan.probeBlurMask = depthMask && post.maskPolicy.Probe(gpu.FrameNumber());
        const int write = 1 - post.read;

        const auto fullscreen = [&](View view, conduit::texture_handle cur, conduit::texture_handle hist,
                                    float historyMix, float radius, float blurAxis, uint32_t outW,
                                    uint32_t outH, conduit::format fmt, bool aligned) {
            const auto blurKernel = gpu::BuildMenuBlurKernel(radius);
            uni.Vec4("u_post", historyMix, kOrigin, radius, blurAxis);
            uni.Vec4("u_handSweep", 0.0f, 0.0f, 0.0f, 0.0f);
            const bool gather = shutter > 0.0f && view == (direct ? View::BlurOut : View::Blur);
            uni.Vec4("u_shutter", gather ? shutter : 0.0f, motion ? 1.0f : 0.0f,
                     plan.temporal ? plan.jitterUv[0] : 0.0f, plan.temporal ? plan.jitterUv[1] : 0.0f);
            uni.Vec4("u_velocity", gather && velocities ? 1.0f : 0.0f, 1.0f / 6.0f,
                     gather && depthIndependent && !velocities ? 1.0f : 0.0f,
                     gather && velocities && !moved ? 1.0f : 0.0f);
            const bool sharp = view == View::BlurOut && !plan.softened;
            const bool underwater = sharp && packActive && params.cameraMedium == 1;
            uni.Vec4("u_postFx", underwater ? 1.0f : 0.0f, std::fmod(params.timeSeconds, 3600.0f),
                     aligned ? static_cast<float>(blurKernel.pairs) : 0.0f,
                     sharp ? static_cast<float>(params.antiAliasing) : 0.0f);
            const auto* sourceDesc = gpu.Dev().get_desc(cur);
            // The world depth limits edge AA to geometry edges. Every built-in
            // world view renders into it, and the hand and HUD are drawn later.
            const bool depthAA = sharp && params.antiAliasing > 0 && post.worldDepth && post.worldW > 0 &&
                                 post.worldH > 0 && builtinPrograms[static_cast<size_t>(Program::Post)];
            uni.Vec4("u_aaSize", static_cast<float>(sourceDesc ? sourceDesc->width : outW),
                     static_cast<float>(sourceDesc ? sourceDesc->height : outH),
                     depthAA ? static_cast<float>(post.worldW) : 0.0f,
                     depthAA ? static_cast<float>(post.worldH) : 0.0f);
            if (depthAA || (gather && !plan.colorOnlyBlur))
                BindTexture("s_depth", post.worldDepth, gpu::SamplerKind::PointClamp);
            else if (plan.colorOnlyBlur)
                BindTexture("s_depth", cur, gpu::SamplerKind::PointClamp);
            uni.Set("u_blurOffsets", blurKernel.offsets.data(), 4);
            uni.Set("u_blurWeights", blurKernel.weights.data(), 4);
            uni.Vec4("u_bloom", plan.bloom && view == View::BlurOut ? params.bloom * 0.55f : 0.0f,
                     gather && depthMask ? 1.0f : 0.0f, 0.0f, 0.0f);
            const auto& fx = params.modPost;
            const bool effect = fx.enabled && view == View::BlurOut;
            uni.Vec4("u_modColor", effect ? fx.brightness : 0.0f, effect ? fx.contrast : 1.0f,
                     effect ? fx.saturation : 1.0f, effect ? fx.gamma : 1.0f);
            uni.Vec4("u_modTint", fx.tint[0], fx.tint[1], fx.tint[2], effect ? fx.tintStrength : 0.0f);
            uni.Vec4("u_modExtra", effect ? fx.vignette : 0.0f, fx.vignetteRadius,
                     effect ? fx.grayscale : 0.0f, effect ? fx.invert : 0.0f);
            uni.Vec4("u_modEnabled", effect ? 1.0f : 0.0f, 0, 0, 0);
            BindTexture("s_cur", cur, gpu::SamplerKind::LinearClamp);
            if (gather && velocities)
                BindTexture("s_hist", velocityField.handle, gpu::SamplerKind::PointClamp);
            else
                BindTexture("s_hist", builtinPost ? cur : hist, gpu::SamplerKind::LinearClamp);
            if (gather && depthMask)
                BindTexture("s_bloom", post.blurMask, gpu::SamplerKind::PointClamp);
            else if (plan.bloom)
                BindTexture("s_bloom", post.bloom[0], gpu::SamplerKind::LinearClamp);
            FullscreenPass(view, Program::Post, fmt, outW, outH, false);
        };

        conduit::texture_handle shown = post.worldColor;
        const float worldPx = menuPx * static_cast<float>(worldW) / static_cast<float>(W);
        // A stationary view can feed the next pass directly. The planned
        // intermediate stage is empty and RunStage skips it.
        if (plan.blur && !direct && (!motion || shutter > 0.0f)) {
            fullscreen(View::Blur, post.worldColor, post.histValid ? post.hist[post.read] : post.worldColor,
                       historyWeight, worldPx, 0.0f, worldW, worldH, kPostColor, true);
            shown = post.hist[write];
        }
        if (plan.blur && plan.softened) {
            fullscreen(View::BlurDown, shown, shown, 0.0f, worldPx, 1.0f, worldW, worldH, kPostColor, true);
            shown = post.hist[post.read];
        }
        if (filtered)
            shown = RecordUpscale(shown, worldW, worldH);

        if (!plan.fusedSpatial)
            fullscreen(View::BlurOut, shown, shown, 0.0f, plan.softened ? 0.0f : menuPx, 1.0f, W, H,
                       gpu.TargetFormat(), filtered || (worldW == W && worldH == H));
        if (plan.blur && !plan.softened) {
            post.read = write;
            post.histValid = !builtinPost || motion;
            if (motion && frame.handMotionBlur)
                RecordHandExposure(intensity, W, H);
        } else {
            post.histValid = false;
        }
    }

}
