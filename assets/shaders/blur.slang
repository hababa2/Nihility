#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]] Texture2D<float4> giMaterialMap;
[[vk::binding(1, 0)]] Texture2D<float4> inShR;
[[vk::binding(2, 0)]] Texture2D<float4> inShG;
[[vk::binding(3, 0)]] Texture2D<float4> inShB;
[[vk::binding(4, 0)]] RWTexture2D<float4> outShR;
[[vk::binding(5, 0)]] RWTexture2D<float4> outShG;
[[vk::binding(6, 0)]] RWTexture2D<float4> outShB;

struct PushConstants
{
	int2 direction;
};
[[vk::push_constant]] PushConstants pc;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId : SV_DispatchThreadID)
{
	float2 size;
	outShR.GetDimensions(size.x, size.y);
	int2 coord = int2(threadId.xy);

	if (coord.x >= (int)size.x || coord.y >= (int)size.y) { return; }

	float4 centerMat = giMaterialMap.Load(int3(coord, 0));
	bool centerIsWall = (centerMat.a >= 0.99 && centerMat.r < 0.5);
	bool centerIsEntity = (centerMat.a >= 0.99 && centerMat.r >= 0.5);

	// Keep solid wall pixels clean zero; composite.slang samples open-air surface SH via Inside-SDF
	if (centerIsWall)
	{
		outShR[coord] = float4(0.0, 0.0, 0.0, 0.0);
		outShG[coord] = float4(0.0, 0.0, 0.0, 0.0);
		outShB[coord] = float4(0.0, 0.0, 0.0, 0.0);
		return;
	}

	const float weights[7] = { 0.03663, 0.11128, 0.21675, 0.27068, 0.21675, 0.11128, 0.03663 };
	int2 maxCoord = int2(int(size.x) - 1, int(size.y) - 1);

	float3 sumR = float3(0.0);
	float3 sumG = float3(0.0);
	float3 sumB = float3(0.0);
	float totalWeight = 0.0;

	for (int k = -3; k <= 3; ++k)
	{
		int2 sampleCoord = clamp(coord + pc.direction * k, int2(0, 0), maxCoord);
		float4 sampleMat = giMaterialMap.Load(int3(sampleCoord, 0));
		bool sampleIsWall = (sampleMat.a >= 0.99 && sampleMat.r < 0.5);
		bool sampleIsEntity = (sampleMat.a >= 0.99 && sampleMat.r >= 0.5);

		// Never blur across solid walls, and keep entity pixels separate from open-air shadow pixels
		if (sampleIsWall || (sampleIsEntity != centerIsEntity)) { continue; }

		float w = weights[k + 3];
		sumR += inShR.Load(int3(sampleCoord, 0)).rgb * w;
		sumG += inShG.Load(int3(sampleCoord, 0)).rgb * w;
		sumB += inShB.Load(int3(sampleCoord, 0)).rgb * w;
		totalWeight += w;
	}

	float invW = (totalWeight > 1e-5) ? (1.0 / totalWeight) : 0.0;
	outShR[coord] = float4(sumR * invW, 1.0);
	outShG[coord] = float4(sumG * invW, 1.0);
	outShB[coord] = float4(sumB * invW, 1.0);
}
