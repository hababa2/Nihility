#include "includes/ShaderTypes.h"

[[vk::binding(0, 0)]] Texture2D<float4> srcTexture;
[[vk::binding(1, 0)]] RWStructuredBuffer<float4> dstPixels;

struct PushConstants
{
	uint width;
	uint height;
};
[[vk::push_constant]] PushConstants pc;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId : SV_DispatchThreadID)
{
	if (threadId.x >= pc.width || threadId.y >= pc.height) { return; }

	uint idx = threadId.y * pc.width + threadId.x;
	dstPixels[idx] = srcTexture.Load(int3(int(threadId.x), int(threadId.y), 0));
}

