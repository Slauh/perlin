#include "terrain_visibility_common.slang"

[shader("vertex")]
VisibilityVertex vsMain([[vk::location(0)]] float3 position : TEXCOORD0, uint vertex : SV_VertexID)
{
    return visibilityVertex(position, vertex);
}

[shader("fragment")]
uint fsMain(VisibilityVertex input) : SV_Target
{
    return visibleQuad(input);
}
