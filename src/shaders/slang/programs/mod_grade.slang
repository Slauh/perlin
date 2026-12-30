// The colour grade of plugins over a copy of the picture, and their ground fog, blended into the world.
#include "compat.slang"

UNIFORMS_BEGIN
    vec4 u_post;          // y: texture coordinates start at the bottom
    vec4 u_viewRect;      // zw: size in pixels
    vec4 u_gradeBasic;    // hue in radians, saturation, brightness, contrast
    vec4 u_gradeMore;     // gamma, temperature, grain, colour fringes
    vec4 u_gradeShape;    // vignette, its softness, sharpness, size of a pixel
    vec4 u_gradeTint;     // rgb, w: seconds
    vec4 u_gradeVignette; // rgb, w: 1 to grade
    vec4 u_groundFog;     // top above the eye, density, near plane, far plane
    vec4 u_groundColor;   // rgb, w: 1 for ground fog
    vec4 u_rayMiddle;
    vec4 u_rayRight;
    vec4 u_rayUp;
UNIFORMS_END

SAMPLER2D(s_cur, 28, 29);
SAMPLER2D(s_depth, 34, 35);

struct VsIn
{
    [[vk::location(0)]] vec3 a_position : TEXCOORD0;
};
struct VsOut
{
    float4 clipPosition : SV_Position;
    [[vk::location(0)]] vec4 v_at : TEXCOORD0;
};
struct FsIn
{
    float4 fragCoord : SV_Position;
    [[vk::location(0)]] vec4 v_at : TEXCOORD0;
};

float grey(vec3 color)
{
    return dot(color, vec3(0.2126, 0.7152, 0.0722));
}

vec4 groundFog(vec2 uv, vec2 screen)
{
    // The depth is reversed: 1 at the near plane and 0 at the far plane.
    float depth = texture2DLod(s_depth, uv, 0.0).x;
    float nearest = u_groundFog.z, farthest = u_groundFog.w;
    float forward = nearest * farthest / (depth * (farthest - nearest) + nearest);
    vec3 way = (u_rayMiddle.xyz + u_rayRight.xyz * screen.x + u_rayUp.xyz * screen.y) * forward;
    // The part of the way from the eye that runs below the top of the fog.
    float below = clamp((u_groundFog.x - min(0.0, way.y)) / max(abs(way.y), 1.0e-3), 0.0, 1.0);
    return vec4(u_groundColor.rgb, 1.0 - exp(-length(way) * below * u_groundFog.y));
}

vec3 grade(vec3 color, vec2 uv, vec2 pixel)
{
    float s = sin(u_gradeBasic.x), c = cos(u_gradeBasic.x);
    // Turn around the grey axis.
    vec3 axis = vec3_splat(0.57735027);
    color = color * c + cross(axis, color) * s + axis * dot(axis, color) * (1.0 - c);
    color *= u_gradeTint.rgb * u_gradeBasic.z;
    color *= vec3(1.0 + 0.3 * u_gradeMore.y, 1.0, 1.0 - 0.3 * u_gradeMore.y);
    color = mix(vec3_splat(grey(color)), color, u_gradeBasic.y);
    color = (color - vec3_splat(0.5)) * u_gradeBasic.w + vec3_splat(0.5);
    color = pow(max(color, vec3_splat(0.0)), vec3_splat(1.0 / u_gradeMore.x));
    float noise = fract(sin(dot(pixel + vec2_splat(fract(u_gradeTint.w) * 61.0), vec2(12.9898, 78.233))) * 43758.547);
    color += vec3_splat((noise - 0.5) * 0.35 * u_gradeMore.z);
    float radius = length((uv - vec2_splat(0.5)) * 1.41421356);
    float edge = 1.0 - max(u_gradeShape.y, 0.001);
    color = mix(color, u_gradeVignette.rgb, u_gradeShape.x * smoothstep(edge, 1.0, radius));
    return clamp(color, vec3_splat(0.0), vec3_splat(1.0));
}

[shader("vertex")]
VsOut vsMain(VsIn input)
{
    VsOut output;
    output.clipPosition = float4(input.a_position.xy, 0.0, 1.0);
    vec2 uv = input.a_position.xy * 0.5 + 0.5;
    uv.y = u_post.y > 0.5 ? uv.y : 1.0 - uv.y;
    output.v_at = vec4(uv, input.a_position.xy);
    return output;
}

[shader("fragment")]
float4 fsMain(FsIn input) : SV_Target
{
    vec2 uv = input.v_at.xy;
    vec2 texel = 1.0 / u_viewRect.zw;
    if (u_groundColor.w > 0.5)
        return groundFog(uv, input.v_at.zw);
    if (u_gradeShape.w > 1.0)
        uv = (floor(uv / (texel * u_gradeShape.w)) + 0.5) * texel * u_gradeShape.w;
    vec3 color = texture2DLod(s_cur, uv, 0.0).rgb;
    if (u_gradeMore.w > 0.0)
    {
        vec2 off = (uv - vec2_splat(0.5)) * 0.02 * u_gradeMore.w;
        color.r = texture2DLod(s_cur, uv + off, 0.0).r;
        color.b = texture2DLod(s_cur, uv - off, 0.0).b;
    }
    if (u_gradeShape.z > 0.0)
    {
        vec3 around = texture2DLod(s_cur, uv + vec2(texel.x, 0.0), 0.0).rgb;
        around += texture2DLod(s_cur, uv - vec2(texel.x, 0.0), 0.0).rgb;
        around += texture2DLod(s_cur, uv + vec2(0.0, texel.y), 0.0).rgb;
        around += texture2DLod(s_cur, uv - vec2(0.0, texel.y), 0.0).rgb;
        color += (color - around * 0.25) * u_gradeShape.z;
    }
    return vec4(grade(color, input.v_at.xy, input.fragCoord.xy), 1.0);
}
