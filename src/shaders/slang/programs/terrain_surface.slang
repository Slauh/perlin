#include "terrain_surface_common.slang"

[shader("vertex")]
TerrainSurfaceVertex vsMain([[vk::location(0)]] vec3 position : TEXCOORD0, [[vk::location(2)]] vec4 tint : TEXCOORD2,
                           [[vk::location(4)]] vec2 uv : TEXCOORD4, [[vk::location(5)]] vec4 lightAndLayer : TEXCOORD5)
{
    return surfaceVertex(position, tint, uv, lightAndLayer);
}

[shader("fragment")]
TerrainSurfaceOutput fsMain(TerrainSurfaceVertex input)
{
    return surfaceFragment(input, false);
}
