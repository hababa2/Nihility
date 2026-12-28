#include "includes/ShaderTypes.h"

struct PushConstants
{
	float4x4 viewProj;
};
[[vk::push_constant]] ConstantBuffer<PushConstants> pc;

struct VertexInput
{
	float3 position;
	uint typeData;
};

struct VertexOutput
{
	float4 position : SV_Position;
	nointerpolation uint collisionType : BLENDINDICES;
};

[PipelineState("TriangleList", "None")]
[shader("vertex")]
VertexOutput vsMain(VertexInput input)
{
	VertexOutput output;
	output.position = mul(pc.viewProj, float4(input.position, 1.0));
	output.collisionType = input.typeData >> 4;
	return output;
}

// Output encoding into linear R8G8B8A8_UNORM giMaterialTarget:
//   A = 0.0        -> Open air
//   A = 1.0        -> Opaque solid occluder
//   0 < A < 1      -> Translucent optical medium (RGB = spectral absorption, A = density)
[shader("fragment")]
float4 fsMain(VertexOutput input) : SV_Target
{
	// CollisionType::Solid == 1, Slippery == 5, Half/Slope tiles == 8..15
	if (input.collisionType == 1u || input.collisionType == 5u || (input.collisionType >= 8u && input.collisionType <= 15u))
	{
		return float4(0.0, 0.0, 0.0, 1.0);
	}

	// CollisionType::Fluid == 4 (Water: absorbs red fastest, green moderately, blue least)
	if (input.collisionType == 4u)
	{
		return float4(0.88, 0.34, 0.14, 0.35);
	}

	discard;
	return float4(0.0, 0.0, 0.0, 0.0);
}