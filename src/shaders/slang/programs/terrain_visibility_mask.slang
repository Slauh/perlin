[[vk::binding(0, 0)]] RWStructuredBuffer<uint> visibleQuads : register(u0, space0);
struct ProbeParams { uint4 layout; };
[[vk::binding(1, 0)]] ConstantBuffer<ProbeParams> params : register(b1, space0);
[[vk::binding(0, 1)]] Texture2D<uint> quadIds : register(t0, space1);

uint readId(uint2 at)
{
    return all(at < params.layout.xy) ? quadIds.Load(int3(at, 0)) : 0u;
}

void markQuad(uint id)
{
    uint quad = id & 0x00ffffffu;
    if (quad == 0u)
        return;
    --quad;
    uint page = id >> 24u;
    if (page < params.layout.w && quad / 32u < params.layout.z)
        InterlockedOr(visibleQuads[page * params.layout.z + quad / 32u], 1u << (quad & 31u));
}

[numthreads(8, 8, 1)]
void csMain(uint3 pixel : SV_DispatchThreadID)
{
    uint2 at = pixel.xy * 2u;
    uint a = readId(at);
    uint b = readId(at + uint2(1u, 0u));
    uint c = readId(at + uint2(0u, 1u));
    uint d = readId(at + uint2(1u, 1u));

    markQuad(a);
    if (b != a)
        markQuad(b);
    if (c != a && c != b)
        markQuad(c);
    if (d != a && d != b && d != c)
        markQuad(d);
}
