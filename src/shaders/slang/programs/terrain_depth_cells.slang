[[vk::binding(0, 1)]] Texture2D<float> depthTex : register(t0, space1);
[[vk::binding(0, 0)]] RWStructuredBuffer<float> cells : register(u0, space0);

groupshared float tile[64];

[numthreads(8, 8, 1)]
void csMain(uint3 pixel : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    uint width, height;
    depthTex.GetDimensions(width, height);
    float depth = 1.0;
    if (pixel.x < width && pixel.y < height)
    {
        depth = depthTex.Load(int3(pixel.xy, 0));
        depth = depth >= 0.0 && depth <= 1.0 ? depth : 0.0;
    }
    tile[lane] = depth;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 32; stride > 1; stride >>= 1)
    {
        if (lane < stride)
            tile[lane] = min(tile[lane], tile[lane + stride]);
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0)
        cells[group.y * (((width - 1) >> 3) + 1) + group.x] = min(tile[0], tile[1]);
}
