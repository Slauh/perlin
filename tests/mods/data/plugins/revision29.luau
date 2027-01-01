papi.on("Load", function()
    local spring = {spring = {id = 1, actor = 9, bone = "head", meshId = "x",
        stiffness = 20, damping = 3, gravityScale = 1, maxAngleDeg = 35}}
    assert(papi.ActorSpringSet(spring))
    assert(papi.ActorSpringRemove({id = 1}))
    assert(papi.ActorSpringSet(spring))
    assert(papi.ActorSpringClear({actor = 9}))
    assert(papi.ActorSpringSet(spring))

    local label = {hologram = {id = "x", text = "A", x = 1, y = 2, z = 3,
        scale = 1, color = 0xffffffff, billboard = true, shadow = true, maxDistance = 32}}
    assert(papi.ClientHologramSet(label))
    assert(papi.ClientHologramRemove({id = "x"}))
    assert(papi.ClientHologramSet(label))
    assert(papi.ClientHologramClear())
    assert(papi.ClientHologramSet(label))

    local beam = {beam = {id = 1, x1 = 1, y1 = 2, z1 = 3, x2 = 4, y2 = 5, z2 = 6,
        width = 0.2, color = 0xffffffff, emissive = 1, segments = 3, sag = 0.5}}
    assert(papi.ClientBeamSet(beam))
    assert(papi.ClientBeamRemove({id = 1}))
    assert(papi.ClientBeamSet(beam))
    assert(papi.ClientBeamClear())
    assert(papi.ClientBeamSet(beam))

    local target = assert(papi.GpuTargetCreate({target = {id = "x",
        width = 17, height = 11, format = 4, withDepth = true}}))
    local result, status = papi.GpuTargetCapture(target)
    assert(result == nil and status == -4)
    assert(papi.GpuTargetDestroy(target))
end)
