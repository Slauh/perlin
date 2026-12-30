// A layer of the interface with a rounded clip, a blend mode or the blurred picture below it.
#include "compat.slang"

UNIFORMS_BEGIN
    mat4 u_viewProj;
UNIFORMS_END

SAMPLER2D(s_uiTex, 24, 25);
SAMPLER2D(s_uiGlint, 26, 27); // the picture below the layer

#define KIND_REPLACE 1.0
#define KIND_DIFFERENCE 2.0
#define KIND_BLUR 3.0

struct VsIn
{
    [[vk::location(0)]] vec3 a_position : TEXCOORD0;
    [[vk::location(2)]] vec4 a_color0 : TEXCOORD2;
    [[vk::location(4)]] vec2 a_texcoord0 : TEXCOORD4;
    [[vk::location(8)]] vec4 i_data0 : TEXCOORD8;
    [[vk::location(9)]] vec4 i_data1 : TEXCOORD9;
    [[vk::location(10)]] vec4 i_data2 : TEXCOORD10;
    [[vk::location(11)]] vec4 i_data3 : TEXCOORD11;
    [[vk::location(12)]] vec4 i_data4 : TEXCOORD12;
    [[vk::location(13)]] vec4 i_data5 : TEXCOORD13;
    [[vk::location(14)]] vec4 i_data6 : TEXCOORD14;
    [[vk::location(15)]] vec4 i_data7 : TEXCOORD15;
};
struct VsOut
{
    float4 clipPosition : SV_Position;
    [[vk::location(0)]] vec4 v_color0 : TEXCOORD0;
    [[vk::location(1)]] vec2 v_texcoord0 : TEXCOORD1;
    [[vk::location(2)]] vec2 v_at : TEXCOORD2;
    [[vk::location(3)]] nointerpolation vec4 v_params : TEXCOORD3;
    [[vk::location(4)]] nointerpolation vec4 v_clip : TEXCOORD4;
    [[vk::location(5)]] nointerpolation vec4 v_effect : TEXCOORD5;
};
struct FsIn
{
    float4 fragCoord : SV_Position;
    [[vk::location(0)]] vec4 v_color0 : TEXCOORD0;
    [[vk::location(1)]] vec2 v_texcoord0 : TEXCOORD1;
    [[vk::location(2)]] vec2 v_at : TEXCOORD2;
    [[vk::location(3)]] nointerpolation vec4 v_params : TEXCOORD3;
    [[vk::location(4)]] nointerpolation vec4 v_clip : TEXCOORD4;
    [[vk::location(5)]] nointerpolation vec4 v_effect : TEXCOORD5;
};

float roundedCover(vec2 at, vec4 clip, float radius)
{
    vec2 size = (clip.zw - clip.xy) * 0.5;
    float corner = min(radius, min(size.x, size.y));
    vec2 off = abs(at - clip.xy - size) - size + vec2_splat(corner);
    float far = length(max(off, vec2_splat(0.0))) + min(max(off.x, off.y), 0.0) - corner;
    return clamp(0.5 - far, 0.0, 1.0);
}

vec3 blurred(vec2 at, vec2 texel, float radius)
{
    // A spiral of taps. The texture is already small enough for the radius.
    vec3 sum = vec3_splat(0.0);
    float weights = 0.0;
    [loop] for (int i = 0; i < 40; i++)
    {
        float far = sqrt((float(i) + 0.5) / 40.0);
        float turn = float(i) * 2.3999632;
        float weight = exp(-2.5 * far * far);
        sum += texture2DLod(s_uiGlint, (at + vec2(cos(turn), sin(turn)) * (far * radius)) * texel, 0.0).rgb * weight;
        weights += weight;
    }
    return sum / weights;
}

[shader("vertex")]
VsOut vsMain(VsIn input)
{
    mat4 model = mat4(input.i_data0, input.i_data1, input.i_data2, input.i_data3);
    vec3 at = mul(model, vec4(input.a_position, 1.0)).xyz;
    VsOut output;
    output.clipPosition = mul(u_viewProj, vec4(at, 1.0));
    output.v_color0 = input.a_color0;
    output.v_texcoord0 = input.a_texcoord0;
    output.v_at = at.xy;
    output.v_params = input.i_data4;
    output.v_clip = input.i_data5;
    output.v_effect = input.i_data6;
    return output;
}

[shader("fragment")]
float4 fsMain(FsIn input) : SV_Target
{
    // params: colour is premultiplied, opacity, size of a pixel. effect: corner radius, blur radius, saturation, kind.
    float kind = input.v_effect.w;
    vec2 texel = input.v_params.zw;
    float fade = input.v_params.y * roundedCover(input.v_at, input.v_clip, input.v_effect.x);
    [branch] if (kind > KIND_BLUR - 0.5)
    {
        vec3 below = blurred(input.v_at, texel, input.v_effect.y);
        below = mix(vec3_splat(dot(below, vec3(0.2126, 0.7152, 0.0722))), below, input.v_effect.z);
        below = mix(clamp(below, vec3_splat(0.0), vec3_splat(1.0)), input.v_color0.rgb, input.v_color0.a);
        return vec4(below * fade, fade);
    }
    vec4 color = input.v_color0 * texture2D(s_uiTex, input.v_texcoord0);
    if (input.v_params.x < 0.5)
        color.rgb *= color.a;
    [branch] if (kind > KIND_DIFFERENCE - 0.5)
    {
        vec3 below = texture2DLod(s_uiGlint, input.v_at * texel, 0.0).rgb;
        color.rgb = abs(below * color.a - color.rgb);
    }
    else if (kind > KIND_REPLACE - 0.5)
        color = vec4(color.rgb / max(color.a, 0.00001), 1.0);
    return color * fade;
}
