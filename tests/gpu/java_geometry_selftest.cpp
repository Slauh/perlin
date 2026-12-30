#include "client/systems/javashaders/PassPolicy.hpp"
#include "client/systems/javashaders/Transform.hpp"

#include <gtest/gtest.h>

#if PERLIN_TESS_TEST_NATIVE
#include "client/systems/javashaders/GlslangBridge.hpp"
#include "client/systems/javashaders/RhiBackend.hpp"
#include <SPIRV/GLSL.std.450.h>
#include <SPIRV/spirv.hpp11>
#endif
#include <cstdlib>
#include <fstream>
#include <iterator>
using namespace perlin::jshader;
namespace {
    ExpandedSource Source(const char* s) {
        ExpandedSource a;
        a.text = s;
        return a;
    }
    std::string Preprocess(const std::string& s, Stage, std::string&) {
        return s;
    }
#if PERLIN_TESS_TEST_NATIVE
    bool UsesNaNAwareMax(const std::vector<uint32_t>& words) {
        for (size_t i = 5; i < words.size();) {
            const uint32_t length = words[i] >> 16;
            if (!length || length > words.size() - i)
                return false;
            if (static_cast<spv::Op>(words[i] & 0xFFFF) == spv::Op::OpExtInst && length >= 6 &&
                words[i + 4] == GLSLstd450NMax)
                return true;
            i += length;
        }
        return false;
    }
#endif
}
TEST(JavaGeometry, TranslatesGeometryStages) {
    TransformOptions opts;
    opts.preprocess = Preprocess;
    opts.splitSamplers = std::getenv("PERLIN_TEST_COMBINED_SAMPLERS") == nullptr;
    opts.flipVertexY = true;
    opts.zeroToOneDepth = true;
    auto vs = Source(
        "#version 330 compatibility\nout vec4 vColor;\nvoid main(){vColor=gl_Color;gl_Position=gl_Vertex;}\n");
    auto gs = Source(R"(#version 330 compatibility
layout(triangles) in;
layout(triangle_strip, max_vertices = 6) out;
in vec4 vColor[];
out vec4 color;
void main(){ for(int j=0;j<2;j++){for(int i=0;i<3;i++){
  color=vColor[i]; gl_Position=gl_in[i].gl_Position;
  gl_Position.x += float(j)*0.5; EmitVertex(); } EndPrimitive();}}
)");
    auto fs = Source("#version 330 compatibility\nin vec4 color;\n"
                     "void main(){ gl_FragData[0]=max(color, vec4(0.0));}\n");
    const auto p = TransformProgram(vs, fs, opts, nullptr, nullptr, &gs);
    EXPECT_TRUE(p.ok()) << p.Error();
    EXPECT_TRUE(p.geometryEnabled);
    EXPECT_EQ(p.Stages().size(), 3);
    EXPECT_FALSE(p.vertex.glsl.contains("gl_Position.y = -gl_Position.y"));
    EXPECT_TRUE(p.geometry.glsl.contains("#define EmitVertex iris_emit_vertex"));
    EXPECT_TRUE(p.geometry.glsl.contains("gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5"));
    EXPECT_TRUE(p.geometry.glsl.contains("in vec4 vColor[]"));
    EXPECT_FALSE(p.vertex.glsl.contains("out vec4 color;"));
    auto bad = gs;
    bad.text.replace(bad.text.find("layout(triangles)"), 17, "layout(lines)");
    EXPECT_FALSE(TransformProgram(vs, fs, opts, nullptr, nullptr, &bad).ok());
#if PERLIN_TESS_TEST_NATIVE
    auto native = BuildRhiProgram(p, RhiShaderKind::SpirV, {});
    EXPECT_TRUE(native.ok) << native.error;
    EXPECT_FALSE(native.geometry.empty()) << native.error;
    const auto hlsl = BuildRhiProgram(p, RhiShaderKind::Hlsl, {});
    EXPECT_TRUE(hlsl.ok) << "HLSL geometry: " << hlsl.error;
    EXPECT_FALSE(hlsl.geometry.empty());
    EXPECT_FALSE(hlsl.vertex.empty());
    EXPECT_FALSE(hlsl.fragment.empty());
    const std::string geometryHlsl(hlsl.geometry.begin(), hlsl.geometry.end());
    EXPECT_FALSE(geometryHlsl.contains("gl_in[")) << "GLSL geometry built-in escaped HLSL conversion";
#ifdef _WIN32
    const auto dxbc = BuildRhiProgram(p, RhiShaderKind::Dxbc, SystemDxbcCompiler());
    EXPECT_TRUE(dxbc.ok) << "DXBC geometry: " << dxbc.error;
    EXPECT_FALSE(dxbc.geometry.empty()) << "DXBC geometry: " << dxbc.error;
#ifdef PERLIN_TEST_RUNTIME_DXC
    const auto dxil = BuildRhiProgram(p, RhiShaderKind::Dxbc, SystemDxbcCompiler(true));
    EXPECT_TRUE(dxil.ok) << "DXIL geometry: " << dxil.error;
    EXPECT_FALSE(dxil.geometry.empty()) << "DXIL geometry: " << dxil.error;
#endif
#endif
    std::array<std::vector<uint32_t>, 3> linked;
    std::vector<uint32_t> standalone;
    std::string log;
    EXPECT_TRUE(CompileGeometryToSpirv(p, linked, log))
        << "NaN-aware max missing from fragment SPIR-V: " << log;
    EXPECT_TRUE(UsesNaNAwareMax(linked[2]));
    EXPECT_TRUE(CompileToSpirv(p.fragment.glsl, Stage::Fragment, standalone, log));
    EXPECT_TRUE(UsesNaNAwareMax(standalone));
#endif
}

#if PERLIN_TESS_TEST_NATIVE
TEST(JavaCompute, ReflectActiveBindings) {
    ComputeResult program;
    program.stage.stage = Stage::Compute;
    program.stage.glsl = R"(#version 450
layout(local_size_x = 1) in;
layout(set = 1, binding = 6) uniform texture2D sourceTex;
layout(set = 1, binding = 7) uniform sampler sourceSampler;
layout(set = 1, binding = 8) uniform texture2D unusedTex;
layout(set = 2, binding = 2, rgba32f) uniform writeonly image2D destination;
layout(set = 2, binding = 4, rgba32f) uniform writeonly image2D unusedImage;
layout(set = 3, binding = 5, std430) readonly buffer Input { vec2 uv; } dataIn;
layout(set = 3, binding = 6, std430) readonly buffer Unused { vec2 uv; } unusedIn;
void main() {
    vec4 c = textureLod(sampler2D(sourceTex, sourceSampler), dataIn.uv, 0.0);
    imageStore(destination, ivec2(gl_GlobalInvocationID.xy), c);
}
)";
    const auto result = BuildRhiCompute(program, RhiShaderKind::SpirV, {});
    ASSERT_TRUE(result.ok) << result.error;
    if (!std::getenv("JSHADER_KEEP_UNUSED_SAMPLERS")) {
        EXPECT_EQ(result.bindings.sampled, 1ull << 3);
        EXPECT_EQ(result.bindings.images, 1u << 2);
        EXPECT_EQ(result.bindings.buffers, 1u << 5);
    }
    const auto pos = program.stage.glsl.find("set = 3");
    program.stage.glsl.replace(pos, 7, "set = 4");
    const auto fallback = BuildRhiCompute(program, RhiShaderKind::SpirV, {});
    ASSERT_TRUE(fallback.ok) << fallback.error;
    EXPECT_EQ(fallback.bindings.sampled, ~uint64_t{0});
    EXPECT_EQ(fallback.bindings.images, ~0u);
    EXPECT_EQ(fallback.bindings.buffers, ~0u);
}
#endif

#if PERLIN_TESS_TEST_NATIVE
TEST(JavaGeometry, OnlyActiveCodeDependsOnTheDraws) {
    const std::string text = R"(#version 130
#ifdef VOXELS
uniform writeonly image2D img;
void store() { imageStore(img, ivec2(0), vec4(0)); }
#endif
void main() { gl_Position = ftransform(); }
)";
    EXPECT_FALSE(DrawPartitionIndependent(text));
    EXPECT_TRUE(DrawPartitionIndependent(text, Stage::Vertex, {}));
    EXPECT_FALSE(DrawPartitionIndependent(text, Stage::Vertex, {{"VOXELS", "1"}}));
    EXPECT_FALSE(DrawPartitionIndependent("#version 130\n#if (\ngl_VertexID\n#endif\n", Stage::Vertex, {}))
        << "text that cannot be preprocessed counts as dependent";
}
#endif
