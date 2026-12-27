#include "rd_resources.slang"

SAMPLER2D(s_sceneColor, 8, 9);
SAMPLER2D(s_sceneDepth, 10, 11);

[shader("vertex")]
float4 vsMain([[vk::location(0)]] float3 vertex : TEXCOORD0) : SV_Position
{
    return float4(vertex, 1.0);
}

struct TerrainPixel
{
    float4 color : SV_Target;
    float depth : SV_Depth;
};

[shader("fragment")]
TerrainPixel fsMain(float4 pixel : SV_Position)
{
    int3 at = int3(int2(pixel.xy), 0);
    const float d = s_sceneDepth.Load(at).x;
    if (d == 0.0)
        discard;
    TerrainPixel surface;
    surface.color = s_sceneColor.Load(at);
    surface.depth = d;
    return surface;
}
