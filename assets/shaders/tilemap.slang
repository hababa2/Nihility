#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

struct PushConstants
{
	float4x4 viewProj;
};
[[vk::push_constant]] ConstantBuffer<PushConstants> pc;

struct VertexInput
{
	float3 position;
	float2 uv;
	float4 color;
	uint texIndex;
	uint normalTexIndex;
};

struct VertexOutput
{
	float4 position : SV_Position;
	float2 uv;
	float4 color;
	nointerpolation uint fragTexIndex;
	nointerpolation uint fragNormalTexIndex;
};

struct FragmentOutput
{
	float4 albedo : SV_Target0;
	float4 normal : SV_Target1;
};

[PipelineState("TriangleList", "None")]
[shader("vertex")]
VertexOutput vertexMain(VertexInput input)
{
	VertexOutput output;

	output.position = mul(pc.viewProj, float4(input.position, 1.0));
	output.uv = input.uv;
	output.color = input.color;
	output.fragTexIndex = input.texIndex;
	output.fragNormalTexIndex = input.normalTexIndex;

	return output;
}

[shader("fragment")]
FragmentOutput fragmentMain(VertexOutput input)
{
	float4 texColor = globalTextures[NonUniformResourceIndex(input.fragTexIndex)].Sample(input.uv) * input.color;
	if (texColor.a <= 0.001) { discard; }

	float3 encodedNormal = float3(0.5, 0.5, 1.0);
	if (input.fragNormalTexIndex != 0xFFFFFFFFu)
	{
		encodedNormal = globalTextures[NonUniformResourceIndex(input.fragNormalTexIndex)].Sample(input.uv).rgb;
	}

	FragmentOutput outGBuffer;
	outGBuffer.albedo = texColor;
	outGBuffer.normal = float4(encodedNormal, texColor.a);
	return outGBuffer;
}