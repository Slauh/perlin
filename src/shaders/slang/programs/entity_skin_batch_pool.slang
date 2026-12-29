// conduit:targets msl
// conduit:optional-program
#define PERLIN_SKIN_BATCH 1
#define PERLIN_SKIN_QUADS 1
#include "entity_skin_shared.slang"

[numthreads(64, 1, 1)]
void csMain(uint3 id : SV_DispatchThreadID)
{
    uint4 tail = batchParams.Load4(id.y * 112u + 96u);
    uint first = id.x * kSkinCorners;
    if (first >= tail.x)
        return;
    // The aligned input offset shares a word with the flat-shading bit.
    uint skinBase = tail.y & ~1u;
    tail.y &= 1u;
    skinVertex(first, loadSkinParams(id.y, tail), skinBase);
}
