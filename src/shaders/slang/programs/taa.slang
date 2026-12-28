#include "compat.slang"

UNIFORMS_BEGIN
    vec4 u_post;
    vec4 u_taa;
    vec4 u_taaSize;
    vec4 u_taaJit;
    mat4 u_taaInvVp;
    mat4 u_taaPrevVp;
UNIFORMS_END

SAMPLER2D(s_cur, 28, 29);
SAMPLER2D(s_hist, 30, 31);
SAMPLER2D(s_depth, 34, 35);

struct VsIn
{
    [[vk::location(0)]] vec3 a_position : TEXCOORD0;
};
struct VsOut
{
    float4 clipPosition : SV_Position;
    [[vk::location(0)]] vec2 v_texcoord0 : TEXCOORD0;
};
struct FsIn
{
    float4 fragCoord : SV_Position;
    [[vk::location(0)]] vec2 v_texcoord0 : TEXCOORD0;
};

namespace vs_stage
{
static vec4 gl_Position;
static vec3 a_position;
static vec2 v_texcoord0;

void stageMain()
{
    gl_Position = vec4(a_position.xy, 0.0, 1.0);
    vec2 uv = a_position.xy * 0.5 + 0.5;
    uv.y = u_post.y > 0.5 ? uv.y : 1.0 - uv.y;
    v_texcoord0 = uv;
}
}

namespace fs_stage
{
static vec4 gl_FragColor;
static vec4 gl_FragCoord;
static vec2 v_texcoord0;

vec3 fetchCur(vec2 texel)
{
    // The source is point-clamped, and every tap is already integral.
    int2 at = int2(clamp(texel, vec2_splat(0.0), u_taaSize.xy - 1.0));
    return s_cur.Load(int3(at, 0)).rgb;
}

#ifdef PERLIN_DEPTH_GATHER
void gatherDepth(vec2 base, out float centreDepth, out float nearest, out vec2 depthTexel)
{
    vec2 inv = 1.0 / u_taaSize.xy;
    float4 a = s_depth.GatherRed(s_depth_s, base * inv);
    float4 b = s_depth.GatherRed(s_depth_s, (base + vec2(1.0, 0.0)) * inv);
    float4 c = s_depth.GatherRed(s_depth_s, (base + vec2(0.0, 1.0)) * inv);
    float4 d = s_depth.GatherRed(s_depth_s, (base + 1.0) * inv);
    // Each gather returns rows wz, xy. Keep center priority, then the
    // first row-major occurrence of the maximum, even at clamped edges.
    float3 rows[3] = {float3(a.wz, b.z), float3(a.xy, b.y), float3(c.xy, d.y)};
    centreDepth = a.y;
    nearest = centreDepth;
    depthTexel = base;
    [unroll] for (int y = 0; y < 3; ++y)
    {
        [unroll] for (int x = 0; x < 3; ++x)
        {
            if (rows[y][x] > nearest)
            {
                nearest = rows[y][x];
                depthTexel = base + vec2(float(x - 1), float(y - 1));
            }
        }
    }
}
#else
float fetchDepth(vec2 texel)
{
    int2 at = int2(clamp(texel, vec2_splat(0.0), u_taaSize.xy - 1.0));
    return s_depth.Load(int3(at, 0)).x;
}
#endif

void stageMain()
{
    vec2 uv = v_texcoord0;
    vec2 low = u_taaSize.xy;
    vec2 centre = (uv + u_taaJit.xy) * low - vec2_splat(0.5);
    vec2 base = floor(centre + vec2_splat(0.5));

    vec3 sum = vec3_splat(0.0);
    float wsum = 0.0;
    vec3 m1 = vec3_splat(0.0);
    vec3 m2 = vec3_splat(0.0);
    // Preserve center-sample priority for equal depths, but do not read
    // depth or accumulate history moments when history is unavailable.
    bool history = u_taa.y > 0.5;
    vec2 depthTexel = base;
#ifdef PERLIN_DEPTH_GATHER
    float centreDepth = 0.0;
    float nearest = 0.0;
    [branch] if (history)
        gatherDepth(base, centreDepth, nearest, depthTexel);
#else
    float centreDepth = history ? fetchDepth(base) : 0.0;
    float nearest = centreDepth;
#endif
    // The Gaussian is separable. Reuse the axis weights across the footprint.
    vec2 delta = base - centre;
    vec3 dx = vec3(-1.0, 0.0, 1.0) + delta.x;
    vec3 dy = vec3(-1.0, 0.0, 1.0) + delta.y;
    vec3 wx = exp(-1.6 * dx * dx);
    vec3 wy = exp(-1.6 * dy * dy);
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            vec2 texel = base + vec2(float(x), float(y));
            vec3 c = fetchCur(texel);
            float w = wx[x + 1] * wy[y + 1];
            sum += c * w;
            wsum += w;
            if (history)
            {
                m1 += c;
                m2 += c * c;
#ifndef PERLIN_DEPTH_GATHER
                if (x != 0 || y != 0)
                {
                    float depth = fetchDepth(texel);
                    if (depth > nearest) { nearest = depth; depthTexel = texel; }
                }
#endif
            }
        }
    }
    vec3 resolved = sum / max(wsum, 1.0e-4);

    if (!history || nearest <= 0.0000001) {
        gl_FragColor = vec4(resolved, 1.0);
        return;
    }

    float ySign = u_taa.z;
    // Reconstruct from the actual foreground depth sample, undoing projection jitter.
    vec2 depthUv = (clamp(depthTexel, vec2_splat(0.0), low - vec2_splat(1.0)) + vec2_splat(0.5)) / low - u_taaJit.xy;
    vec3 ndc = vec3(depthUv.x * 2.0 - 1.0, (depthUv.y * 2.0 - 1.0) * ySign, u_taa.w > 0.5 ? nearest * 2.0 - 1.0 : nearest);
    vec4 world = mul(u_taaInvVp, vec4(ndc, 1.0));
    if (abs(world.w) < 0.0000001) { gl_FragColor = vec4(resolved, 1.0); return; }
    world /= world.w;
    vec4 prev = mul(u_taaPrevVp, world);
    if (prev.w <= 0.0000001) { gl_FragColor = vec4(resolved, 1.0); return; }
    vec2 pn = prev.xy / prev.w;
    vec2 puv = uv + vec2(pn.x * 0.5 + 0.5, 0.5 + ySign * pn.y * 0.5) - depthUv;

    bool ok = prev.w > 0.0 && puv.x > 0.0 && puv.x < 1.0 && puv.y > 0.0 && puv.y < 1.0;
    if (!ok)
    {
        gl_FragColor = vec4(resolved, 1.0);
        return;
    }
    vec3 mean = m1 / 9.0;
    vec3 sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3_splat(0.0)));
    vec3 hist = texture2DLod(s_hist, puv, 0.0).rgb;
    vec3 lo = mean - 1.3 * sigma - vec3_splat(0.004);
    vec3 hi = mean + 1.3 * sigma + vec3_splat(0.004);
    vec3 clamped = clamp(hist, lo, hi);
    float rejected = clamp(length(hist - clamped) * 6.0, 0.0, 0.7);
    // Stronger rejection on rapidly changing pixels limits moving-entity trails.
    float motion = length((puv - uv) * u_taaSize.zw);
    // Dilation can choose the motion of a foreground block for a
    // newly uncovered background pixel. Trust the current sample there.
    float silhouette = smoothstep(0.08, 0.36, (nearest - centreDepth) / nearest);
    float changed = smoothstep(0.08, 0.35, length(resolved - clamped));
    float reactive = silhouette * max(changed, smoothstep(0.5, 5.0, motion));
    float alpha = clamp(u_taa.x + rejected + min(motion * 0.015, 0.35) + 0.80 * reactive, 0.0, 1.0);
    gl_FragColor = vec4(mix(clamped, resolved, alpha), 1.0);
}
}

[shader("vertex")]
VsOut vsMain(VsIn input)
{
    vs_stage::a_position = input.a_position;
    vs_stage::stageMain();
    VsOut output;
    output.clipPosition = vs_stage::gl_Position;
    output.v_texcoord0 = vs_stage::v_texcoord0;
    return output;
}

[shader("fragment")]
float4 fsMain(FsIn input) : SV_Target
{
    fs_stage::gl_FragCoord = input.fragCoord;
    fs_stage::v_texcoord0 = input.v_texcoord0;
    fs_stage::stageMain();
    return fs_stage::gl_FragColor;
}
