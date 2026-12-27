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

[shader("vertex")]
VertexOutput vertexMain(VertexInput input)
{
    VertexOutput output;

    output.position = float4(input.position, 0.0, 1.0);
    output.fragUV = input.uv;
    output.fragTexUV = input.texUV;
    output.fragColor = float4(SRGBToLinear(input.color.rgb), input.color.a);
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
    if (input.fragTexIndex == 0xFFFFFFFF)
    {
        baseColor = input.fragColor;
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