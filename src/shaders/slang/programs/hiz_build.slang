[[vk::binding(0, 0)]] Texture2D<float> depthTex : register(t0, space0);
[[vk::binding(1, 0)]] RWStructuredBuffer<float> hiz : register(u1, space0);
#ifdef PERLIN_DEPTH_GATHER
[[vk::binding(2, 0)]] SamplerState depthClamp : register(s2, space0);
#endif

struct PushData
{
    uint srcWidth;
    uint srcHeight;
    uint dstWidth;
    uint dstHeight;
    uint srcOffset;
    uint fromDepth;
    uint outputLevels;
    uint pad;
    uint4 dstOffsets;
};
[[vk::push_constant]] ConstantBuffer<PushData> push : register(b0, space15);

groupshared float tile[64];

float reduceSource(uint x, uint y)
{
    uint x1 = min(x + 1u, push.srcWidth - 1u);
    uint y1 = min(y + 1u, push.srcHeight - 1u);
    // Valid destination lanes always start within the source extent.
    // Select the source once and reuse row addresses for the four samples.
    if (push.fromDepth != 0u)
    {
#ifdef PERLIN_DEPTH_GATHER
        // Aim halfway between texel centers. Clamp replicates the last
        // column and row for odd dimensions, just like the four loads.
        float2 uv = float2(x + 1u, y + 1u) / float2(push.srcWidth, push.srcHeight);
        float4 depths = depthTex.GatherRed(depthClamp, uv);
        return min(min(depths.w, depths.z), min(depths.x, depths.y));
#else
        return min(min(depthTex.Load(int3(int(x), int(y), 0)),
                       depthTex.Load(int3(int(x1), int(y), 0))),
                   min(depthTex.Load(int3(int(x), int(y1), 0)),
                       depthTex.Load(int3(int(x1), int(y1), 0))));
#endif
    }
    uint row0 = push.srcOffset + y * push.srcWidth;
    uint row1 = push.srcOffset + y1 * push.srcWidth;
    return min(min(hiz[row0 + x], hiz[row0 + x1]), min(hiz[row1 + x], hiz[row1 + x1]));
}

// terrain_cull expands both ends of each interval by one pixel. Mip zero
// is read only if BOTH expanded intervals still span <= 2 pixels, i.e.
// at a corner. An odd source extent can split its last pair across two
// texels. Higher levels are reduced from tile, never from these stores.
bool storeBase(uint2 p)
{
    return push.fromDepth == 0u || push.outputLevels == 1u ||
           ((p.x == 0u || p.x + 2u >= push.dstWidth) &&
            (p.y == 0u || p.y + 2u >= push.dstHeight));
}

[numthreads(8, 8, 1)]
void csMain(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    bool valid = id.x < push.dstWidth && id.y < push.dstHeight;
    if (push.outputLevels <= 1u && !valid)
        return;
    // For normalized depth the identity for minimum is 1. Padding with
    // it instead of reloading the last texel gives the same valid mip values.
    // Every lane still reaches all shared-memory barriers.
    float d = 1.0f;
    if (valid)
    {
        d = reduceSource(id.x * 2u, id.y * 2u);
        if (storeBase(id.xy))
            hiz[push.dstOffsets.x + id.y * push.dstWidth + id.x] = d;
    }
    if (push.outputLevels <= 1u)
        return;
    tile[lane] = d;
    GroupMemoryBarrierWithGroupSync();
    // Keep the 16, 4 and 1 active lanes contiguous, including on wave32.
    // Each owns a disjoint region and overwrites just its top-left slot.
    for (uint level = 1u; level < push.outputLevels; ++level)
    {
        uint side = 8u >> level;
        if (lane < side * side)
        {
            uint2 cell = uint2(lane & (side - 1u), lane >> (3u - level));
            uint at = (cell.y * 8u + cell.x) << level;
            uint stride = 1u << (level - 1u);
            d = min(min(tile[at], tile[at + stride]), min(tile[at + 8u * stride], tile[at + 9u * stride]));
            if (level + 1u < push.outputLevels)
                tile[at] = d;
            uint2 pos = group.xy * side + cell;
            uint w = ((push.dstWidth - 1u) >> level) + 1u;
            uint h = ((push.dstHeight - 1u) >> level) + 1u;
            if (pos.x < w && pos.y < h)
                hiz[push.dstOffsets[level] + pos.y * w + pos.x] = d;
        }
        // No subsequent shared-memory reader after the final output.
        if (level + 1u < push.outputLevels)
            GroupMemoryBarrierWithGroupSync();
    }
}
