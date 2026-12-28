#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

[[vk::binding(0, 1)]] StructuredBuffer<SpriteData> spriteBuffer;

struct PushConstants
{
	float4x4 viewProj;
	uint spriteOffset;
};
[[vk::push_constant]] ConstantBuffer<PushConstants> pc;

struct VertexInput
{
	uint vertexID : SV_VertexID;
	uint instanceID : SV_InstanceID;
};

struct VertexOutput
{
	float4 position : SV_Position;
	float2 fragUV;
	float4 fragColor;
	nointerpolation uint fragTexIndex;
};

static const float2 quadVertices[4] = {
	float2(-0.5, -0.5), float2(0.5, -0.5),
	float2(-0.5, 0.5), float2(0.5, 0.5)
};

static const float2 quadUVs[4] = {
	float2(0.0, 0.0), float2(1.0, 0.0),
	float2(0.0, 1.0), float2(1.0, 1.0)
};

[PipelineState("TriangleStrip", "None")]
[shader("vertex")]
VertexOutput vertexMain(VertexInput input)
{
	VertexOutput output;

	SpriteData data = spriteBuffer[input.instanceID + pc.spriteOffset];

	float4 worldPos = mul(data.model, float4(quadVertices[input.vertexID], 0.0, 1.0));
	output.position = mul(pc.viewProj, worldPos);
	output.fragUV = lerp(data.uvRect.xy, data.uvRect.zw, quadUVs[input.vertexID]);
	output.fragColor = float4(SRGBToLinear(data.color.rgb), data.color.a);
	output.fragTexIndex = data.textureIndex;

	return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
	float4 texColor = globalTextures[NonUniformResourceIndex(input.fragTexIndex)].Sample(input.fragUV);
	float4 finalColor = texColor * input.fragColor;
	if (finalColor.a <= 0.001) { discard; }
	return finalColor;
}

