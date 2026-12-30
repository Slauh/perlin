// One post effect of a plugin over a copy of the picture. The plugin GPU hub draws it, so the renderer
// has no program of this name. The numbers are those of mods::scene::Effect.
#include "compat.slang"

UNIFORMS_BEGIN
    vec4 u_effect;    // kind, intensity, seconds
    vec4 u_params[2]; // of the effect, see mods::scene::kEffects
UNIFORMS_END

SAMPLER2D(s_cur, 28, 29);

struct VsOut
{
    float4 clipPosition : SV_Position;
};

[shader("vertex")]
VsOut vsMain(uint vertex : SV_VertexID)
{
    VsOut output;
    output.clipPosition = float4(vertex == 1 ? 3.0 : -1.0, vertex == 2 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

float grey(vec3 color)
{
    return dot(color, vec3(0.2126, 0.7152, 0.0722));
}

vec3 picture(vec2 pixel, vec2 size)
{
    return texture2DLod(s_cur, pixel / size, 0.0).rgb;
}

vec3 blurred(vec2 pixel, vec2 size, float radius)
{
    // Points on a spiral, spread evenly over the disc.
    vec3 sum = picture(pixel, size);
    [loop] for (int i = 1; i < 32; i++)
    {
        float angle = float(i) * 2.39996323;
        sum += picture(pixel + vec2(cos(angle), sin(angle)) * sqrt(float(i) / 31.0) * radius, size);
    }
    return sum / 32.0;
}

[shader("fragment")]
float4 fsMain(float4 fragCoord : SV_Position) : SV_Target
{
    uint width, height;
    s_cur.GetDimensions(width, height);
    vec2 size = vec2(float(width), float(height));
    vec2 pixel = fragCoord.xy;
    vec4 a = u_params[0], b = u_params[1];
    vec3 original = picture(pixel, size);
    vec3 color = original;
    int kind = int(u_effect.x + 0.5);
    if (kind == 0)
        color = vec3_splat(grey(color));
    else if (kind == 1)
        color = vec3(dot(color, vec3(0.393, 0.769, 0.189)), dot(color, vec3(0.349, 0.686, 0.168)),
                     dot(color, vec3(0.272, 0.534, 0.131)));
    else if (kind == 2)
        color = vec3_splat(1.0) - color;
    else if (kind == 3)
    {
        color = (color - vec3_splat(0.5)) * a.y + vec3_splat(0.5 + a.x);
        color = mix(vec3_splat(grey(color)), color, a.z);
        color = pow(max(color, vec3_splat(0.0)), vec3_splat(1.0 / a.w));
    }
    else if (kind == 4)
        color *= a.rgb;
    else if (kind == 5)
    {
        // Turn around the grey axis.
        float s = sin(radians(a.x)), c = cos(radians(a.x));
        vec3 axis = vec3_splat(0.57735027);
        color = color * c + cross(axis, color) * s + axis * dot(axis, color) * (1.0 - c);
    }
    else if (kind == 6)
    {
        float edge = smoothstep(a.x, a.x + a.y, length((pixel / size - vec2_splat(0.5)) * 1.41421356));
        color = mix(color, vec3(a.z, a.w, b.x), edge);
    }
    else if (kind == 7)
        color = blurred(pixel, size, a.x);
    else if (kind == 8)
    {
        vec3 around = picture(pixel + vec2(1.0, 0.0), size) + picture(pixel - vec2(1.0, 0.0), size) +
                      picture(pixel + vec2(0.0, 1.0), size) + picture(pixel - vec2(0.0, 1.0), size);
        color += (color - around * 0.25) * a.x;
    }
    else if (kind == 9)
        color = picture((floor(pixel / a.x) + vec2_splat(0.5)) * a.x, size);
    else if (kind == 10)
    {
        vec2 off = (pixel / size - vec2_splat(0.5)) * 2.0 * a.x;
        color = vec3(picture(pixel + off, size).r, color.g, picture(pixel - off, size).b);
    }
    else if (kind == 11)
    {
        vec3 cell = fract(vec3(floor(pixel).xyx + vec3_splat(fract(u_effect.z) * 977.0)) * 0.1031);
        cell += vec3_splat(dot(cell, cell.yzx + vec3_splat(33.33)));
        float noise = fract((cell.x + cell.y) * cell.z);
        color += vec3_splat((noise - 0.5) * a.x);
    }
    else if (kind == 12)
        color = floor(color * (a.x - 1.0) + vec3_splat(0.5)) / (a.x - 1.0);
    else if (kind == 13)
        color *= fract(pixel.y / a.y) < 0.5 ? 1.0 : 1.0 - a.x;
    else if (kind == 14)
        color = picture(pixel + vec2(sin(pixel.y / a.y * 6.2831853 + u_effect.z * a.z) * a.x, 0.0), size);
    return vec4(clamp(mix(original, color, u_effect.y), vec3_splat(0.0), vec3_splat(1.0)), 1.0);
}
