#pragma once
#include "compat.slang"
#include "rd_resources.slang"
#include "terrain_clip.slang"
#ifdef PERLIN_VISIBILITY_CUTOUT
#include "rd_block_sampling.slang"
#endif

struct VisibilityVertex
{
    float4 position : SV_Position;
    nointerpolation uint quad : TEXCOORD0;
#ifdef PERLIN_VISIBILITY_CUTOUT
    vec2 uv : TEXCOORD1;
    nointerpolation float layer : TEXCOORD2;
#endif
};

VisibilityVertex visibilityVertex(float3 position, uint vertex
#ifdef PERLIN_VISIBILITY_CUTOUT
                       , vec2 uv, vec4 lighting
#endif
                       )
{
    VisibilityVertex output;
    float3 relative;
    output.position = rdTerrainClip(position, relative);
    output.quad = (uint(u_chunk.y) << 24u) | (vertex / 4u + 1u);
#ifdef PERLIN_VISIBILITY_CUTOUT
    output.uv = uv;
    output.layer = floor(lighting.z * 255.0 + 0.5) + floor(lighting.w * 255.0 + 0.5) * 256.0;
    for (uint i = 0u; i < uint(u_chunk.z); ++i)
        if (output.layer == u_dynLights[i / 4u][i % 4u])
            output.quad = 0u;
#endif
    return output;
}

uint visibleQuad(VisibilityVertex input)
{
#ifdef PERLIN_VISIBILITY_CUTOUT
    if (input.quad == 0u || sampleBlock(input.uv, input.layer).a < 0.5)
        discard;
#endif
    return input.quad;
}
