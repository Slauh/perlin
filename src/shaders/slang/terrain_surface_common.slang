#pragma once
#include "rd_resources.slang"
#include "rd_common.slang"
#include "rd_block_sampling.slang"
#include "terrain_clip.slang"

struct TerrainSurfaceVertex
{
    float4 position : SV_Position;
    [[vk::location(0)]] vec4 tint : TEXCOORD0;
    [[vk::location(1)]] vec2 uv : TEXCOORD1;
    [[vk::location(2)]] vec2 lightUV : TEXCOORD2;
    [[vk::location(3)]] float fog : TEXCOORD3;
    [[vk::location(4)]] nointerpolation float layer : TEXCOORD4;
};

struct TerrainSurfaceOutput
{
    float4 color : SV_Target0;
    float4 parameters : SV_Target1;
};

TerrainSurfaceVertex surfaceVertex(vec3 position, vec4 tint, vec2 uv, vec4 lightAndLayer)
{
    TerrainSurfaceVertex result;
    vec3 relative;
    result.position = rdTerrainClip(position, relative);
    result.tint = tint;
    result.uv = uv;
    const vec2 light = floor(lightAndLayer.xy * 255.0 + 0.5);
    result.lightUV = clamp(light / 256.0 + vec2_splat(0.5 / 16.0), vec2_splat(0.5 / 16.0), vec2_splat(15.5 / 16.0));
    result.layer = floor(lightAndLayer.z * 255.0 + 0.5) + floor(lightAndLayer.w * 255.0 + 0.5) * 256.0;
    result.fog = u_fogColor.w == 0.0 ? 0.0 : max(rdFog(relative), 0.0);
    return result;
}

TerrainSurfaceOutput surfaceFragment(TerrainSurfaceVertex input, bool cutout)
{
    const vec4 texel = sampleBlock(input.uv, input.layer);
    if (cutout && texel.a < 0.5)
        discard;
    TerrainSurfaceOutput result;
    result.color = float4(texel.rgb * input.tint.rgb, cutout ? texel.a : input.tint.a);
    result.parameters = float4(input.lightUV, input.fog, 0.0);
    return result;
}
