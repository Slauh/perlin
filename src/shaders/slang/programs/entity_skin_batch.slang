#define PERLIN_SKIN_BATCH 1
#include "entity_skin_shared.slang"

[numthreads(64, 1, 1)]
void csMain(uint3 id : SV_DispatchThreadID)
{
    uint4 tail = batchParams.Load4(id.y * 112u + 96u);
    if (id.x >= tail.x)
        return;
    skinVertex(id.x, loadSkinParams(id.y, tail));
}
