#pragma once
#include "client/systems/javashaders/Transform.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace perlin::jshader {

    enum class RhiShaderKind { SpirV, Hlsl, Dxbc, Msl, Wgsl };

    using DxbcCompiler = std::function<bool(const std::string& hlsl, Stage stage, std::vector<uint8_t>& dxbc,
                                            std::string& error)>;

    struct RhiSampler {
        std::string name;
        int slot = 0;
        bool shadow = false;
        std::string type;
    };

    struct RhiProgram {
        bool ok = false;
        std::string error;
        RhiShaderKind kind = RhiShaderKind::SpirV;
        std::vector<uint8_t> vertex, fragment, tessControl, tessEvaluation, geometry;
        std::vector<RhiSampler> samplers;

        std::vector<std::string> images;
        int uniformRegs = 0;
        uint32_t fullOutputs = 0;
        std::string vertexSource, fragmentSource;
    };

    RhiProgram BuildRhiProgram(const ProgramResult& program, RhiShaderKind kind, const DxbcCompiler& dxbc);

    // Default to the full layout when reflection is unavailable. The pack
    // uses two descriptors per sampler and one per storage binding.
    struct ComputeBindings {
        uint64_t sampled = ~uint64_t{0};
        uint32_t images = ~0u;
        uint32_t buffers = ~0u;
    };

    struct RhiCompute {
        ComputeBindings bindings;
        bool ok = false;
        std::string error;
        RhiShaderKind kind = RhiShaderKind::SpirV;
        std::vector<uint8_t> code;
        std::string source;
        std::vector<RhiSampler> samplers;
        std::vector<std::string> images;
        int uniformRegs = 0;
    };

    RhiCompute BuildRhiCompute(const ComputeResult& program, RhiShaderKind kind, const DxbcCompiler& dxbc);

    DxbcCompiler SystemDxbcCompiler(bool modern = false);

    std::string
    MergeHlslSamplers(const std::string& hlsl,
                      const std::function<std::string(const std::string& texture, bool comparison)>& keyOf);
}
