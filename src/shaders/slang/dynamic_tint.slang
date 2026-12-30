#pragma once

// What the colours of the dynamic lights do to a surface: only the light they add is coloured.
// White while no light has a colour. `before` and `after` are its block and sky light in bytes. Needs the uniforms and the lightmap.
vec3 dynamicTint(vec3 rel, vec2 before, vec2 after)
{
    [branch] if (fract(u_dynParams.y) < 0.25 || after.x <= before.x)
        return vec3_splat(1.0);
    vec3 color = vec3_splat(0.0);
    float weights = 0.0;
    int count = clamp(int(u_dynParams.y), 0, 8);
    [loop] for (int i = 0; i < count; i++)
    {
        float level = max(u_dynLights[i].w - length(rel - u_dynLights[i].xyz) * u_dynColors[i].w, 0.0);
        color += u_dynColors[i].rgb * level;
        weights += level;
    }
    if (weights <= 0.0)
        return vec3_splat(1.0);
    vec2 low = vec2_splat(0.5 / 16.0), high = vec2_splat(15.5 / 16.0);
    vec3 unlit = texture2DLod(s_lightmap, clamp(before / 256.0 + low, low, high), 0.0).rgb;
    vec3 lit = texture2DLod(s_lightmap, clamp(after / 256.0 + low, low, high), 0.0).rgb;
    color /= weights;
    vec3 added = max(lit - unlit, vec3_splat(0.0));
    // The light of the game is warm and has little blue. A strong colour takes the brightness only.
    float strength = max(color.r, max(color.g, color.b)) - min(color.r, min(color.g, color.b));
    added = mix(added, vec3_splat(max(added.r, max(added.g, added.b))), strength);
    return (unlit + added * color) / max(lit, vec3_splat(0.001));
}
