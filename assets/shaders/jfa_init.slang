#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]] Texture2D<float4> giMaterialMap;
[[vk::binding(1, 0)]] RWTexture2D<float4> seedOutput;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId : SV_DispatchThreadID)
{
	float2 size;
	giMaterialMap.GetDimensions(size.x, size.y);

	if (threadId.x >= (uint)size.x || threadId.y >= (uint)size.y) { return; }

	int2 coord = int2(threadId.xy);
	float4 mat = giMaterialMap.Load(int3(coord, 0));

	bool isSolidWall = (mat.a >= 0.99 && mat.r < 0.5);

	float2 selfSeed = float2(coord) + 0.5;
	float2 invalidSeed = float2(-1.0, -1.0);

	// RG = Outside JFA seed: nearest non-air pixel (walls, entities, and translucent water/glass boundaries)
	float2 outsideSeed = (mat.a > 0.01) ? selfSeed : invalidSeed;

	// BA = Inside JFA seed: nearest non-wall pixel (so solid walls measure distance to open air/water, unaffected by standing entities)
	float2 insideSeed = (!isSolidWall) ? selfSeed : invalidSeed;

	seedOutput[coord] = float4(outsideSeed, insideSeed);
}