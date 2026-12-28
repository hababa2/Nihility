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
	float2 localUV;
	float4 shadowMaterial;
	float spriteAlpha;
	nointerpolation uint fragTexIndex;
	nointerpolation uint castMode;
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

	if (data.castShadow == 0u)
	{
		output.position = float4(-2.0, -2.0, 0.0, 1.0);
		output.fragUV = float2(0.0, 0.0);
		output.localUV = float2(0.0, 0.0);
		output.shadowMaterial = float4(0.0, 0.0, 0.0, 0.0);
		output.spriteAlpha = 0.0;
		output.fragTexIndex = 0u;
		output.castMode = 0u;
		return output;
	}

	float4 worldPos = mul(data.model, float4(quadVertices[input.vertexID], 0.0, 1.0));
	output.position = mul(pc.viewProj, worldPos);
	output.fragUV = lerp(data.uvRect.xy, data.uvRect.zw, quadUVs[input.vertexID]);
	output.localUV = quadUVs[input.vertexID];
	output.shadowMaterial = data.shadowMaterial;
	output.spriteAlpha = data.color.a;
	output.fragTexIndex = data.textureIndex;
	output.castMode = data.castShadow;

	return output;
}

// castMode:
//   1 = Sprite alpha-tested ShadowCaster
//   2 = Custom LightOccluder (Box)
//   3 = Custom LightOccluder (Circle / Ellipse)
[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
	if (input.shadowMaterial.a <= 0.001) { discard; }

	if (input.castMode == 1u)
	{
		float texAlpha = globalTextures[NonUniformResourceIndex(input.fragTexIndex)].Sample(input.fragUV).a;
		if (texAlpha * input.spriteAlpha <= 0.5) { discard; }
	}
	else if (input.castMode == 3u)
	{
		float2 p = input.localUV * 2.0 - 1.0;
		if (dot(p, p) > 1.0) { discard; }
	}

	// For opaque entity shadow casters (A >= 0.99), tag R = 1.0 so composite.slang
	// distinguishes entity bodies (gentle self-shading) from solid tile walls (half-tile penetration fade).
	if (input.shadowMaterial.a >= 0.99)
	{
		return float4(1.0, 0.0, 0.0, 1.0);
	}

	return input.shadowMaterial;
}
