#include "client/systems/renderer/gpu/pack/JavaPack.hpp"
#include "client/systems/renderer/gpu/pack/ProgramHelpers.hpp"
#include "util/Log.hpp"

#include <cstring>

namespace perlin::gpu {
    using namespace pack_detail;

    void JavaPack::ReleaseGeometryProbe() {
        if (probeDepth)
            gpu.DestroyTexture(probeDepth);
        if (probeReadback) {
            gpu.ForgetBuffer(probeReadback);
            gpu.Dev().destroy(probeReadback);
        }
        probeDepth = {};
        probeReadback = {};
        probeFrame = 0;
    }

    void JavaPack::ProbeGeometry(conduit::command_list& list, Program& p, const jshader::PackDrawState& draw,
                                 conduit::bind_group_handle textures) {
        constexpr uint32_t size = PackGeometryProbe::kSize;
        constexpr int attempts = 3;
        if (!gpuTerrain || geometry != PackGeometry::Unknown || probeFrame || probeAttempts >= attempts)
            return;
        const auto custom = [&] {
            geometry = PackGeometry::Custom;
        };
        if (p.patchControlPoints || p.gs || p.imageMask || !p.source ||
            p.source->fragment.text.contains("gl_FragDepth"))
            return custom();
        static const jshader::ExpandedSource vs = MakeSource(kFullscreenVertex),
                                             fs = MakeSource(kEmptyFragment);
        // A shader or pipeline that still compiles only postpones the probe, not the frame.
        const bool incomplete = frameIncomplete, pendingBefore = pipelinePending;
        const std::string error = lastError;
        Program* empty = GetProgram("builtin_depth_only", false, &vs, &fs);
        PipeState state;
        state.compactLight = meshes.ExtensionBytes() == kCompactPackBytes;
        state.colorCount = 0;
        state.depth = conduit::format::d32_float;
        state.depthTest = state.depthWrite = true;
        state.depthOp = conduit::compare_op::less_equal;
        state.mask = conduit::color_mask::none;
        conduit::pipeline_handle pipe;
        if (empty && empty->fs) {
            fragmentOverride = empty->fs;
            pipe = PipelineFor(p, state);
            fragmentOverride = {};
        }
        frameIncomplete = incomplete;
        pipelinePending = pendingBefore;
        lastError = error;
        if (!pipe)
            return;

        std::memcpy(&probeProjection, draw.projection, sizeof(probeProjection));
        glm::mat4 view;
        std::memcpy(&view, draw.modelView, sizeof(view));
        const auto corners = PackGeometryProbe::Corners(probeProjection, view);
        const uint32_t stride = state.compactLight ? kCompactPackBytes : kPackVertexBytes;
        const auto vertices = gpu.Ring(corners.size() * stride, 16);
        if (!vertices.data)
            return;
        std::memset(vertices.data, 0, corners.size() * stride);
        for (size_t i = 0; i < corners.size(); ++i) {
            uint8_t* out = vertices.data + i * stride;
            std::memcpy(out + kPos, &corners[i], sizeof(glm::vec3));
            std::memset(out + kColor, 255, 4);
            const uint16_t up[4] = {0, 0x3c00, 0, 0};
            std::memcpy(out + PackOffsetFor(kNormal, state.compactLight), up, sizeof(up));
            const float unknownBlock[2] = {-1.0f, 0.0f};
            std::memcpy(out + PackOffsetFor(kEntity, state.compactLight), unknownBlock, sizeof(unknownBlock));
        }
        ReleaseGeometryProbe();
        using conduit::texture_usage;
        probeDepth = MakeTexture(size, size, conduit::format::d32_float,
                                 texture_usage::depth_target | texture_usage::sampled | texture_usage::copy_src,
                                 "pack geometry probe", 1);
        conduit::buffer_desc desc;
        desc.size = uint64_t{size} * size * sizeof(float);
        desc.usage = conduit::buffer_usage::copy_dst;
        desc.memory = conduit::memory_class::readback;
        desc.name = "pack geometry probe";
        probeReadback = gpu.Dev().create_buffer(desc);
        if (!probeDepth || !probeReadback) {
            ReleaseGeometryProbe();
            return custom();
        }
        DeferClear({probeDepth, {}, size, size, true});
        BeginPass(list, {}, probeDepth, size, size, "pack geometry probe");
        if (BindUniforms(list, p, draw)) {
            list.set_bind_group(1, textures);
            BindStorage(list, p);
            list.set_pipeline(pipe);
            list.set_vertex_buffer(0, vertices.buffer, vertices.offset);
            list.draw(static_cast<uint32_t>(corners.size()), 1, 0, 0);
        }
        FinishPass(list);
        gpu.Transition(list, probeDepth, conduit::state::copy_src);
        conduit::buffer_texture_copy copy;
        copy.width = copy.height = size;
        copy.buffer_row_pitch = size * sizeof(float);
        list.copy_texture_to_buffer(probeReadback, probeDepth, std::span(&copy, 1));
        probeFrame = gpu.FrameNumber();
        ++probeAttempts;
    }

    void JavaPack::ReadGeometryProbe() {
        if (!probeFrame || gpu.FrameNumber() <= probeFrame + gpu.Frames())
            return;
        constexpr size_t count = size_t{PackGeometryProbe::kSize} * PackGeometryProbe::kSize;
        gpu.Dev().invalidate(probeReadback, 0, count * sizeof(float));
        auto result = PackGeometry::Custom;
        if (const auto* data = gpu.Dev().map(probeReadback))
            result = PackGeometryProbe::Judge({reinterpret_cast<const float*>(data), count}, probeProjection);
        ReleaseGeometryProbe();
        // An abandoned frame leaves nothing to read, so one bad result is not final.
        if (result == PackGeometry::Custom && probeAttempts < 3)
            return;
        geometry = result;
        Log("jshader", "terrain occlusion culling {}",
            geometry == PackGeometry::Custom ? "off: the pack moves or scales the terrain" : "on");
    }
}
