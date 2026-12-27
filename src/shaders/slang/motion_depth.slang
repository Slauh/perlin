// Positive, normalized reversed-Z. Reduce each 16x16 square, replicating
// the last texel at a partial tile. This pass never filters scene color.
vec4 shutterRange(ivec2 cell)
{
    ivec2 last = ivec2(u_aaSize.xy) - ivec2(1, 1);
    vec4 lower = vec4_splat(1.0);
    vec4 upper = vec4_splat(0.0);
    [loop] for (int y = 0; y < 16; y += 2)
    {
        [loop] for (int x = 0; x < 16; x += 2)
        {
            ivec2 p = cell * 16 + ivec2(x, y);
            vec4 z = vec4(texelFetch(s_depth, min(p, last), 0).x,
                          texelFetch(s_depth, min(p + ivec2(1, 0), last), 0).x,
                          texelFetch(s_depth, min(p + ivec2(0, 1), last), 0).x,
                          texelFetch(s_depth, min(p + ivec2(1, 1), last), 0).x);
            lower = min(lower, z);
            upper = max(upper, z);
        }
        if (lower.x < upper.x * 0.928)
            return vec4(0.0, 1.0, 0.0, 1.0);
    }
    float lo = min(min(lower.x, lower.y), min(lower.z, lower.w));
    float hi = max(max(upper.x, upper.y), max(upper.z, upper.w));
    return vec4(lo, hi, 0.0, 1.0);
}

// Two neighboring tiles in every direction cover 32 pixels. The largest
// offset is 24 * (1 + 0.24) < 30 pixels, including the quadratic bend.
// Require a 7.2% spread or less (7.5% rejection onset), and normal half
// precision depths, leaving margin for both endpoints rounding in RGBA16F.
// RGB tests cover 5x5, 5x3 and 3x5 tiles respectively. The red channel
// is also the conservative, direction-independent coverage probe.
vec4 shutterMask(ivec2 cell)
{
    ivec2 last = ivec2(u_aaSize.zw) - ivec2(1, 1);
    vec3 lo = vec3_splat(1.0);
    vec3 hi = vec3_splat(0.0);
    [loop] for (int y = -2; y <= 2; ++y)
    {
        [loop] for (int x = -2; x <= 2; ++x)
        {
            ivec2 p = clamp(cell + ivec2(x, y), ivec2(0, 0), last);
            vec2 limits = texelFetch(s_cur, p, 0).xy;
            lo.x = min(lo.x, limits.x);
            hi.x = max(hi.x, limits.y);
            if (abs(y) <= 1)
            {
                lo.y = min(lo.y, limits.x);
                hi.y = max(hi.y, limits.y);
            }
            if (abs(x) <= 1)
            {
                lo.z = min(lo.z, limits.x);
                hi.z = max(hi.z, limits.y);
            }
        }
    }
    vec3 safe = step(max(hi * 0.928, vec3_splat(0.0001)), lo);
    return vec4(safe, 1.0);
}
