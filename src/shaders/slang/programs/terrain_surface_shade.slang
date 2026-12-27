#include "rd_resources.slang"

SAMPLER2D(s_sceneColor, 8, 9);
SAMPLER2D(s_sceneDepth, 10, 11);
SAMPLER2D(s_colortex1, 50, 51);

[shader("vertex")]
float4 vsMain([[vk::location(0)]] float3 vertex : TEXCOORD0) : SV_Position
{
    return float4(vertex, 1.0);
}

struct ShadedSurface
{
    float4 color : SV_Target;
    float depth : SV_Depth;
};

[shader("fragment")]
ShadedSurface fsMain(float4 pixel : SV_Position)
{
    int3 at = int3(int2(pixel.xy), 0);
    const float d = s_sceneDepth.Load(at).x;
    const float4 base = s_sceneColor.Load(at);
    if (d == 0.0)
        discard;
    const float3 properties = s_colortex1.Load(at).xyz;
    const float3 lit = base.rgb * texture2D(s_lightmap, properties.xy).rgb;
    ShadedSurface surface;
    surface.color = float4(lerp(lit, u_fogColor.rgb, properties.z), base.a);
    surface.depth = d;
    return surface;
}
