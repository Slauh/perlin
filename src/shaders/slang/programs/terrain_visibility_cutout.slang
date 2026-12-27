#define PERLIN_VISIBILITY_CUTOUT 1
#include "terrain_visibility_common.slang"

[shader("vertex")]
VisibilityVertex vsMain([[vk::location(0)]] float3 position : TEXCOORD0, uint vertex : SV_VertexID,
                        [[vk::location(4)]] vec2 uv : TEXCOORD4, [[vk::location(5)]] vec4 lighting : TEXCOORD5)
{
    return visibilityVertex(position, vertex, uv, lighting);
}

[shader("fragment")]
uint fsMain(VisibilityVertex input) : SV_Target
{
    return visibleQuad(input);
}
