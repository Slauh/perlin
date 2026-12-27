#pragma once

// Fit the nonlinear sRGB branch to < 0.00006 absolute linear error.
// Only the final resolve needs a power function.
vec3 shutterLinear(vec3 c)
{
    vec3 p = (((((0.05446387 * c - 0.22567630) * c + 0.59497543) * c + 0.54649359)
              * c + 0.02867965) * c + 0.00109621);
    // Select the exact transfer branch per channel, without a float lerp.
    vec3 low = c / 12.92;
    return vec3(c.x < 0.04045 ? low.x : p.x,
                c.y < 0.04045 ? low.y : p.y,
                c.z < 0.04045 ? low.z : p.z);
}

vec3 shutterEncode(vec3 c)
{
    c = max(c, vec3_splat(0.0));
    vec3 encoded = 1.055 * pow(c, vec3_splat(1.0 / 2.4)) - 0.055;
    return mix(12.92 * c, encoded, step(vec3_splat(0.0031308), c));
}

vec2 shutterObject(vec4 data, float depth)
{
    [branch] if (u_velocity.x < 0.5 || depth <= 0.0)
        return vec2_splat(0.0);
    if (data.w < 1.0)
        return vec2_splat(0.0);
    float code = max(1.0, 255.0 + 16.0 * log2(depth));
    if (code < data.z || code > data.w)
        return vec2_splat(0.0);
    vec2 v = data.xy - vec2_splat(128.0);
    return v * abs(v) / 127.0;
}

float shutterDepthWeight(float other, float depth, float reject, float visible)
{
    float gap = abs(depth - other) / max(max(depth, other), 1.0e-7);
    return min(visible, 1.0 - reject * smoothstep(0.075, 0.38, gap));
}

// Stop each half of the shutter independently at a disocclusion. Rotation
// alone needs no depth rejection since it moves the whole image together.
float shutterVisibility(vec2 uv, vec2 pad, float depth, float reject, float visible)
{
    if (visible <= 0.0 || any(uv < pad) || any(uv > vec2_splat(1.0) - pad))
        return 0.0;
    [branch] if (reject > 0.0)
    {
        visible = shutterDepthWeight(perlinAADepth(uv), depth, reject, visible);
    }
    return visible;
}

// Keep the two texture requests independent of the preceding pair.
void shutterPair(vec2 uv, vec2 strideUV, vec2 bendUV, float invExtent, float distancePx,
                 vec3 base, inout vec3 sum, inout float total)
{
    vec2 offsetUV = strideUV * distancePx;
    vec2 arcUV = uv + bendUV * (distancePx * distancePx);
    vec3 a = texture2DLod(s_cur, arcUV + offsetUV, 0.0).rgb;
    vec3 b = texture2DLod(s_cur, arcUV - offsetUV, 0.0).rgb;
    float t = distancePx * invExtent;
    float w = 1.0 - t * t;
    float kernel = w * w;
    sum += (shutterLinear(a) - base) * kernel;
    sum += (shutterLinear(b) - base) * kernel;
    total += kernel + kernel;
}

vec3 perlinMotionBlur(vec2 uv, vec3 center)
{
    vec2 sizePx = max(u_aaSize.xy, vec2_splat(1.0));
    vec2 pad = 0.5 / sizePx;
    vec2 signUV = vec2(1.0, u_post.y > 0.5 ? 1.0 : -1.0);
    vec2 ndc = ((uv - u_shutter.zw) * 2.0 - vec2_splat(1.0)) * signUV;
    vec4 cellData = vec4_splat(0.0);
    [branch] if (u_velocity.x > 0.5)
    {
        ivec2 cell = ivec2(uv * u_aaSize.xy * u_velocity.y);
        cellData = round(texelFetch(s_hist, cell, 0) * 255.0);
        // With a stationary camera, empty cells are exact passthrough.
        [branch] if (u_velocity.w > 0.5 && cellData.w < 1.0)
            return center;
    }
    // The CPU verifies that both projections are independent of depth
    // and no actor velocities are present before enabling this shortcut.
    float depth = 0.0;
    [branch] if (u_velocity.z < 0.5)
        depth = perlinAADepth(uv);
    vec2 objectPx = shutterObject(cellData, depth);
    [branch] if (u_velocity.w > 0.5 && dot(objectPx, objectPx) == 0.0)
        return center;
    vec4 clip = vec4(ndc, depth, 1.0);
    vec4 prior = mul(u_blurReprojection, clip);
    vec4 future = mul(u_blurForward, clip);
    vec4 farClip = mul(u_blurReprojection, vec4(ndc, 0.0, 1.0));
    if (!(prior.w > 0.0001 && future.w > 0.0001 && farClip.w > 0.0001))
        return center;

    // Use a quadratic arc through the previous, current and predicted camera
    // projections. The actor field stores only the additional motion in pixels.
    vec2 px = signUV * sizePx * 0.5;
    vec2 back = (prior.xy / prior.w - ndc) * px;
    vec2 ahead = (future.xy / future.w - ndc) * px;
    vec2 sweep = (back - ahead) * (0.5 * u_shutter.x) + objectPx;
    float radius2 = dot(sweep, sweep);
    [branch] if (!(radius2 > 0.25))
        return center;

    float radius = sqrt(radius2);
    vec2 strideUV = sweep / (radius * sizePx);
    vec2 curve = (back + ahead) * (0.5 * u_shutter.x * u_shutter.x / radius2);
    // Limit prediction error when camera and object motion nearly cancel.
    curve *= min(1.0, 0.24 / max(0.0001, length(curve) * radius));
    vec2 bendUV = curve / sizePx;
    vec2 parallax = (prior.xy / prior.w - farClip.xy / farClip.w) * px * u_shutter.x;
    float reject = smoothstep(0.25, 2.0, max(length(parallax), length(objectPx)));

    // Keep the calibrated exposure through normal turns. Saturate smoothly
    // for extreme motion. The sample lattice never jitters or changes phase.
    float limitPx = clamp(sizePx.y / 45.0, 10.0, 24.0);
    float excess = max(0.0, radius - 0.6 * limitPx);
    float extent = radius - excess + excess / (1.0 + excess / (0.4 * limitPx));
    // A three-tap kernel needs its own normalization to avoid exaggerating
    // a slow pan. Solve 2w/(1+2w) = R^2/7 and blend into the wider kernel.
    float narrow = 1.0 - smoothstep(1.75, 2.1, radius);
    float pairWeight = radius2 / max(14.0 - 2.0 * radius2, 1.0);
    pairWeight *= smoothstep(0.5, 0.8, radius);
    float invExtent = 1.0 / max(extent, 1.01);
    // Bound both halves of the quadratic for every contributing tap.
    // Include the one-pixel narrow kernel and a UV rounding margin.
    float reach = max(extent, 1.01);
    vec2 guard = pad + reach * (abs(strideUV) + reach * abs(bendUV)) + vec2_splat(0.000002);
    vec2 margin = min(uv, vec2_splat(1.0) - uv);
    [branch] if (u_bloom.y > 0.5 && reject > 0.0 && radius >= 2.0)
    {
        ivec2 tile = ivec2(uv * sizePx) / 16;
        vec3 safe = texelFetch(s_bloom, tile, 0).rgb;
        // The shorter axis has one tile on each side. The bound includes
        // both shutter directions, curvature, and a half-texel safety margin.
        vec2 footprint = guard * sizePx;
        if (safe.x > 0.5 || (safe.y > 0.5 && footprint.y < 16.0) ||
            (safe.z > 0.5 && footprint.x < 16.0))
            reject = 0.0;
    }

    vec3 base = shutterLinear(center);
    vec3 sum = vec3_splat(0.0);
    float total = 1.0;
    // Every active shutter has a first pair. Handle its calibrated weight
    // once, so short exposures never enter a loop or compute the bounds.
    vec2 firstA = (uv + bendUV) + strideUV;
    vec2 firstB = (uv + bendUV) - strideUV;
    float va = shutterVisibility(firstA, pad, depth, reject, 1.0);
    float vb = shutterVisibility(firstB, pad, depth, reject, 1.0);
    if (va + vb <= 0.0)
        return center;
    float first = 1.0 - invExtent * invExtent;
    float weight = mix(first * first, pairWeight, narrow);
    sum += (shutterLinear(texture2DLod(s_cur, firstA, 0.0).rgb) - base) * (va * weight);
    sum += (shutterLinear(texture2DLod(s_cur, firstB, 0.0).rgb) - base) * (vb * weight);
    total += va * weight + vb * weight;
    [branch] if (2.0 * invExtent < 1.0)
    {
        bool interior = margin.x >= guard.x && margin.y >= guard.y;
        [branch] if (reject == 0.0 && interior)
        {
            // A saturated 1080p+ turn always contributes pairs 2 through 23.
            // Use the same floating-point comparisons as the general loop.
            [branch] if (23.0 * invExtent < 1.0 && 24.0 * invExtent >= 1.0)
            {
                [loop] for (int tap = 2; tap <= 23; ++tap)
                    shutterPair(uv, strideUV, bendUV, invExtent, float(tap), base, sum, total);
            }
            else if (15.0 * invExtent < 1.0 && 16.0 * invExtent >= 1.0)
            {
                // Same shortcut at 720p.
                [loop] for (int tap = 2; tap <= 15; ++tap)
                    shutterPair(uv, strideUV, bendUV, invExtent, float(tap), base, sum, total);
            }
            else
            {
                [loop] for (int tap = 2; tap <= 24; ++tap)
                {
                    if (float(tap) * invExtent >= 1.0)
                        break;
                    shutterPair(uv, strideUV, bendUV, invExtent, float(tap), base, sum, total);
                }
            }
        }
        else if (interior)
        {
            // Compute conservative plateaus of smoothstep(0.075, 0.38)
            // once. At a ratio below 0.619 or above 1.616 the relative
            // gap exceeds 0.38. Handle the denominator floor separately.
            float limitNear = 0.074 * depth;
            float innerLow = depth - limitNear;
            float innerHigh = depth + limitNear;
            float low = depth >= 1.0e-7 ? depth * 0.619 : 0.0;
            float high = max(1.0e-7, depth * 1.616);
            [loop] for (int tap = 2; tap <= 24; ++tap)
            {
                float distancePx = float(tap);
                float t = distancePx * invExtent;
                if (t >= 1.0)
                    break;
                float w = 1.0 - t * t;
                vec2 offsetUV = strideUV * distancePx;
                vec2 arcUV = uv + bendUV * (distancePx * distancePx);
                vec2 a = arcUV + offsetUV;
                vec2 b = arcUV - offsetUV;
                // The complete arc fits. No coordinate clamps or screen edge
                // tests are needed, even when parallax requires depth reads.
                float za = texture2DLod(s_depth, a, 0.0).x;
                float zb = texture2DLod(s_depth, b, 0.0).x;
                if (za < innerLow || za > innerHigh)
                    va = (za < low || za > high) ? 1.0 - reject : shutterDepthWeight(za, depth, reject, va);
                if (zb < innerLow || zb > innerHigh)
                    vb = (zb < low || zb > high) ? 1.0 - reject : shutterDepthWeight(zb, depth, reject, vb);
                if (va + vb <= 0.0)
                    break;
                float kernel = w * w;
                float wa = va * kernel;
                float wb = vb * kernel;
                // Once one side closes, only the other needs color samples.
                [branch] if (va > 0.0)
                    sum += (shutterLinear(texture2DLod(s_cur, a, 0.0).rgb) - base) * wa;
                [branch] if (vb > 0.0)
                    sum += (shutterLinear(texture2DLod(s_cur, b, 0.0).rgb) - base) * wb;
                total += wa + wb;
            }
        }
        else
        {
            [loop] for (int tap = 2; tap <= 24; ++tap)
            {
                float distancePx = float(tap);
                float t = distancePx * invExtent;
                if (t >= 1.0)
                    break;
                float w = 1.0 - t * t;
                vec2 offsetUV = strideUV * distancePx;
                vec2 arcUV = uv + bendUV * (distancePx * distancePx);
                vec2 a = arcUV + offsetUV;
                vec2 b = arcUV - offsetUV;
                va = shutterVisibility(a, pad, depth, reject, va);
                vb = shutterVisibility(b, pad, depth, reject, vb);
                if (va + vb <= 0.0)
                    break;
                float kernel = w * w;
                float wa = va * kernel;
                float wb = vb * kernel;
                [branch] if (va > 0.0)
                    sum += (shutterLinear(texture2DLod(s_cur, a, 0.0).rgb) - base) * wa;
                [branch] if (vb > 0.0)
                    sum += (shutterLinear(texture2DLod(s_cur, b, 0.0).rgb) - base) * wb;
                total += wa + wb;
            }
        }
    }
    if (all(sum == vec3_splat(0.0)))
        return center;
    return shutterEncode(base + sum / total);
}

// The hand layer has a transparent clear and premultiplied coverage. Normalize
// by accumulated coverage before encoding to avoid dark fringes on the sky.
vec4 shutterHandSample(vec2 uv)
{
    vec4 s = texture2DLod(s_cur, uv, 0.0);
    if (s.a <= 0.0)
        return vec4_splat(0.0);
    return vec4(shutterLinear(min(s.rgb / max(s.a, 0.0039), vec3_splat(1.0))) * s.a, s.a);
}

vec4 perlinHandBlur(vec2 uv)
{
    float extent = u_handSweep.z + 0.5;
    vec4 sum = shutterHandSample(uv);
    float total = 1.0;
    [loop] for (int tap = 1; tap <= 9; ++tap)
    {
        float t = float(tap) / extent;
        if (t >= 1.0)
            break;
        float w = 1.0 - t * t;
        vec2 offsetUV = u_handSweep.xy * float(tap);
        sum += (shutterHandSample(uv + offsetUV) + shutterHandSample(uv - offsetUV)) * (w * w);
        total += 2.0 * w * w;
    }
    if (sum.a <= 0.0)
        return vec4_splat(0.0);
    float coverage = sum.a / total;
    return vec4(shutterEncode(sum.rgb / max(sum.a, 0.00001)) * coverage, coverage);
}
