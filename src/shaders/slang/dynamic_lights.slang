#pragma once
// Fast sources are centered on cells by the CPU. One light level is
// lost per grid step. Evaluate once per vertex, without square roots.
float fastBlockLevel(vec3 relative)
{
    float best = 0.0;
    int count = clamp(int(u_dynParams.y), 0, 4);
    [loop] for (int i = 0; i < count; ++i)
    {
        vec3 steps = abs(floor(relative - u_dynLights[i].xyz + vec3_splat(0.5001)));
        steps *= u_dynColors[i].w;
        best = max(best, u_dynLights[i].w - steps.x - steps.y - steps.z);
    }
    return floor(best);
}

// Fancy evaluates the continuous light field at the visible fragment.
// Interpolate light levels through the texture sampler, never round to cells.
float dynamicLevel(vec3 rel)
{
    [branch] if (u_camera.w > 0.0 && dot(rel, rel) > u_camera.w)
        return 0.0;
    float best = 0.0;
    int count = clamp(int(u_dynParams.y), 0, 8);
    [loop] for (int i = 0; i < count; ++i)
    {
        vec3 d = rel - u_dynLights[i].xyz;
        float reach = u_dynLights[i].w - best;
        float d2 = dot(d, d) * u_dynColors[i].w * u_dynColors[i].w;
        if (reach > 0.0 && d2 < reach * reach)
            best = max(best, u_dynLights[i].w - sqrt(d2));
    }
    return min(best, 15.0);
}

float fancyBlockLevel(vec3 relative, float baked)
{
    [branch] if (u_dynParams.x > 1.5 && baked * 16.0 < u_dynParams.w)
        return max(baked, dynamicLevel(relative));
    return baked;
}
