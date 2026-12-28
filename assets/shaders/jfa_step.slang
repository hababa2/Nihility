#include "includes/ShaderTypes.h"

struct PushConstants
{
	int stepSize;
	int isPing;
};

[[vk::push_constant]] PushConstants pc;

[[vk::binding(0, 0)]] RWTexture2D<float4> texA;
[[vk::binding(1, 0)]] RWTexture2D<float4> texB;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId : SV_DispatchThreadID)
{
	float2 size;
	texA.GetDimensions(size.x, size.y);
	int2 coord = int2(threadId.xy);

	if (coord.x >= (int)size.x || coord.y >= (int)size.y) { return; }

	float4 bestSeeds = (pc.isPing == 1) ? texA.Load(coord) : texB.Load(coord);

	float2 pixelCenter = float2(coord) + 0.5;

	float2 bestOut = bestSeeds.rg;
	float bestOutDist = (bestOut.x >= 0.0) ? distance(pixelCenter, bestOut) : 1e9;

	float2 bestIn = bestSeeds.ba;
	float bestInDist = (bestIn.x >= 0.0) ? distance(pixelCenter, bestIn) : 1e9;

	const int2 offsets[8] = {
		int2(-1, -1), int2(0, -1), int2(1, -1),
		int2(-1,  0),              int2(1,  0),
		int2(-1,  1), int2(0,  1), int2(1,  1)
	};

	int2 maxCoord = int2(int(size.x) - 1, int(size.y) - 1);

	for (int i = 0; i < 8; ++i)
	{
		int2 neighborCoord = clamp(coord + (offsets[i] * pc.stepSize), int2(0, 0), maxCoord);
		float4 neighborSeeds = (pc.isPing == 1) ? texA.Load(neighborCoord) : texB.Load(neighborCoord);

		if (neighborSeeds.x >= 0.0)
		{
			float d = distance(pixelCenter, neighborSeeds.rg);
			if (d < bestOutDist)
			{
				bestOutDist = d;
				bestOut = neighborSeeds.rg;
			}
		}

		if (neighborSeeds.z >= 0.0)
		{
			float d = distance(pixelCenter, neighborSeeds.ba);
			if (d < bestInDist)
			{
				bestInDist = d;
				bestIn = neighborSeeds.ba;
			}
		}
	}

	float4 result = float4(bestOut, bestIn);
	if (pc.isPing == 1) { texB[coord] = result; }
	else { texA[coord] = result; }
}