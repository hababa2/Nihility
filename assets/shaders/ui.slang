#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

struct VertexInput
{
    float2 position;
    float2 uv;
    float2 texUV;
    float4 color;
    uint texIndex;
    float2 rectSize;
    float cornerRadius;
    float borderThickness;
    float4 borderColor;
};

struct VertexOutput
{
    float4 position : SV_Position;
    float2 fragUV;
    float2 fragTexUV;
    float4 fragColor;
    nointerpolation uint fragTexIndex;
    nointerpolation float2 fragRectSize;
    nointerpolation float fragCornerRadius;
    nointerpolation float fragBorderThickness;
    nointerpolation float4 fragBorderColor;
};

float RoundedBoxSDF(float2 p, float2 halfSize, float radius)
{
    float r = clamp(radius, 0.0, min(halfSize.x, halfSize.y));
    float2 q = abs(p) - halfSize + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float3 HsvToRgb(float h, float s, float v)
{
    float3 k = float3(1.0, 2.0 / 3.0, 1.0 / 3.0);
    float3 p = abs(frac(float3(h, h, h) + k) * 6.0 - 3.0);
    return v * lerp(float3(1.0, 1.0, 1.0), clamp(p - 1.0, 0.0, 1.0), s);
}

float3 CheckerboardLinear(float2 pixelPos, float cellSize)
{
    float2 cell = floor(pixelPos / max(cellSize, 1.0));
    float odd = fmod(cell.x + cell.y, 2.0);
    float c = lerp(0.76, 0.48, odd);
    return SRGBToLinear(float3(c, c, c));
}

[shader("vertex")]
VertexOutput vertexMain(VertexInput input)
{
    VertexOutput output;

    output.position = float4(input.position, 0.0, 1.0);
    output.fragUV = input.uv;
    output.fragTexUV = input.texUV;
    // SpecialColorSV (0xFFFFFFFE) carries raw hue in color.r without sRGB conversion
    if (input.texIndex == 0xFFFFFFFEu)
    {
        output.fragColor = input.color;
    }
    else
    {
        output.fragColor = float4(SRGBToLinear(input.color.rgb), input.color.a);
    }
    output.fragTexIndex = input.texIndex;
    output.fragRectSize = input.rectSize;
    output.fragCornerRadius = input.cornerRadius;
    output.fragBorderThickness = input.borderThickness;
    output.fragBorderColor = float4(SRGBToLinear(input.borderColor.rgb), input.borderColor.a);

    return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
    float4 baseColor;
    if (input.fragTexIndex == 0xFFFFFFFFu)
    {
        baseColor = input.fragColor;
    }
    else if (input.fragTexIndex == 0xFFFFFFFEu)
    {
        // 2D Saturation-Value square for Hue in fragColor.r
        float3 srgb = HsvToRgb(input.fragColor.r, clamp(input.fragUV.x, 0.0, 1.0), 1.0 - clamp(input.fragUV.y, 0.0, 1.0));
        baseColor = float4(SRGBToLinear(srgb), 1.0);
    }
    else if (input.fragTexIndex == 0xFFFFFFFDu)
    {
        // Horizontal Hue spectrum bar
        float3 srgb = HsvToRgb(clamp(input.fragUV.x, 0.0, 1.0), 1.0, 1.0);
        baseColor = float4(SRGBToLinear(srgb), 1.0);
    }
    else if (input.fragTexIndex == 0xFFFFFFFCu)
    {
        // Checkerboard + horizontal alpha gradient (0..1)
        float3 bg = CheckerboardLinear(input.fragUV * input.fragRectSize, 6.0);
        float a = clamp(input.fragUV.x, 0.0, 1.0);
        baseColor = float4(lerp(bg, input.fragColor.rgb, a), 1.0);
    }
    else if (input.fragTexIndex == 0xFFFFFFFBu)
    {
        // Checkerboard + solid color with alpha preview
        float3 bg = CheckerboardLinear(input.fragUV * input.fragRectSize, 6.0);
        float a = clamp(input.fragColor.a, 0.0, 1.0);
        baseColor = float4(lerp(bg, input.fragColor.rgb, a), 1.0);
    }
    else
    {
        baseColor = globalTextures[NonUniformResourceIndex(input.fragTexIndex)].Sample(input.fragTexUV) * input.fragColor;
    }

    if (input.fragCornerRadius <= 0.0 && input.fragBorderThickness <= 0.0)
    {
        return baseColor;
    }

    float2 halfSize = input.fragRectSize * 0.5;
    float2 p = (input.fragUV - 0.5) * input.fragRectSize;
    float dist = RoundedBoxSDF(p, halfSize, input.fragCornerRadius);
    float aa = max(fwidth(dist), 0.5);

    float outerAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, dist);

    if (input.fragBorderThickness > 0.0 && input.fragBorderColor.a > 0.0)
    {
        float borderMask = smoothstep(-input.fragBorderThickness - aa * 0.5, -input.fragBorderThickness + aa * 0.5, dist);
        float bAlpha = borderMask * input.fragBorderColor.a;
        baseColor.rgb = lerp(baseColor.rgb, input.fragBorderColor.rgb, bAlpha);
        baseColor.a = max(baseColor.a, bAlpha);
    }

    baseColor.a *= outerAlpha;
    if (baseColor.a <= 0.001) { discard; }

    return baseColor;
}