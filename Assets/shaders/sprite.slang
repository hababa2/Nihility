#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

[[vk::binding(0, 1)]] StructuredBuffer<SpriteData> spriteBuffer;

struct PushConstants
{
	float4x4 viewProj;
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
	float2 basisX;
	float2 basisY;
	nointerpolation uint fragTexIndex;
	nointerpolation uint fragNormalTexIndex;
};

struct FragmentOutput
{
	float4 albedo : SV_Target0;
	float4 normal : SV_Target1;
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

	SpriteData data = spriteBuffer[input.instanceID];

	float4 worldPos = mul(data.model, float4(quadVertices[input.vertexID], 0.0, 1.0));
	output.position = mul(pc.viewProj, worldPos);
	output.fragUV = lerp(data.uvRect.xy, data.uvRect.zw, quadUVs[input.vertexID]);
	output.fragColor = float4(SRGBToLinear(data.color.rgb), data.color.a);
	output.fragTexIndex = data.textureIndex;
	output.fragNormalTexIndex = data.normalTextureIndex;

	float2 col0 = float2(data.model[0][0], data.model[1][0]);
	float2 col1 = float2(data.model[0][1], data.model[1][1]);
	float flipSignX = (data.uvRect.z < data.uvRect.x) ? -1.0 : 1.0;
	float flipSignY = (data.uvRect.w < data.uvRect.y) ? -1.0 : 1.0;
	output.basisX = ((length(col0) > 1e-5) ? normalize(col0) : float2(1.0, 0.0)) * flipSignX;
	output.basisY = ((length(col1) > 1e-5) ? normalize(col1) : float2(0.0, 1.0)) * flipSignY;

	return output;
}

[shader("fragment")]
FragmentOutput fragmentMain(VertexOutput input)
{
	float4 texColor = globalTextures[NonUniformResourceIndex(input.fragTexIndex)].Sample(input.fragUV);
	float4 finalAlbedo = texColor * input.fragColor;
	if (finalAlbedo.a <= 0.001) { discard; }

	float3 encodedNormal = float3(0.5, 0.5, 1.0);
	if (input.fragNormalTexIndex != 0xFFFFFFFFu)
	{
		float3 nSample = globalTextures[NonUniformResourceIndex(input.fragNormalTexIndex)].Sample(input.fragUV).rgb * 2.0 - 1.0;
		// Rotate tangent XY (OpenGL +Y up) into world space (+Y down) then re-encode in OpenGL convention
		float2 nWorld = input.basisX * nSample.x + input.basisY * (-nSample.y);
		float3 nRot = normalize(float3(nWorld.x, -nWorld.y, max(nSample.z, 0.001)));
		encodedNormal = nRot * 0.5 + 0.5;
	}

	FragmentOutput outGBuffer;
	outGBuffer.albedo = finalAlbedo;
	outGBuffer.normal = float4(encodedNormal, finalAlbedo.a);
	return outGBuffer;
}