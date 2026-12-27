#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

struct VertexInput
{
	float2 position;
	float2 uv;
	float4 color;
	float boldness;
	uint texIndex;
};

struct VertexOutput
{
	float4 position : SV_Position;
	float2 fragUV;
	float4 fragColor;
	float fragBoldness;
	nointerpolation uint fragTexIndex;
};

[PipelineState("TriangleList", "None")]
[shader("vertex")]
VertexOutput vertexMain(VertexInput input)
{
	VertexOutput output;

	output.position = float4(input.position, 0.0, 1.0);
	output.fragUV = input.uv;
	output.fragColor = float4(SRGBToLinear(input.color.rgb), input.color.a);
	output.fragBoldness = input.boldness;
	output.fragTexIndex = input.texIndex;

	return output;
}

float Median(float r, float g, float b)
{
	return max(min(r, g), min(max(r, g), b));
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
	float4 mtsdf = globalTextures[NonUniformResourceIndex(input.fragTexIndex)].Sample(input.fragUV);
	float sd = Median(mtsdf.r, mtsdf.g, mtsdf.b);

	float2 texSize;
	globalTextures[NonUniformResourceIndex(input.fragTexIndex)].GetDimensions(texSize.x, texSize.y);

	const float pxRange = 4.0;
	float2 unitRange = float2(pxRange) / texSize;
	float2 screenTexSize = float2(1.0) / max(fwidth(input.fragUV), float2(1e-6));
	float screenPxRange = max(0.5 * dot(unitRange, screenTexSize), 1.0);

	float screenPxDistance = screenPxRange * (sd - input.fragBoldness);
	float alpha = clamp(screenPxDistance + 0.5, 0.0, 1.0) * input.fragColor.a;

	if (alpha <= 0.001) { discard; }

	return float4(input.fragColor.rgb, alpha);
}