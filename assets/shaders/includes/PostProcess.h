#ifndef NIHILITY_POST_PROCESS_H
#define NIHILITY_POST_PROCESS_H

#include "ShaderTypes.h"

struct PostProcessParams
{
	uint inputTextureId;
	uint albedoTextureId;
	uint normalTextureId;
	uint giTextureId;
	float2 resolution;
	float2 invResolution;
	float time;
	float deltaTime;
	float intensity;
	float pad0;
	float4 params0;
	float4 params1;
};
[[vk::push_constant]] PostProcessParams pc;

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

struct PPVSOutput
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

float4 SampleScene(float2 uv)
{
	return globalTextures[pc.inputTextureId].Sample(uv);
}

float4 SampleAlbedo(float2 uv)
{
	return globalTextures[pc.albedoTextureId].Sample(uv);
}

float4 SampleNormal(float2 uv)
{
	return globalTextures[pc.normalTextureId].Sample(uv);
}

[shader("vertex")]
PPVSOutput vsMain(uint vertexId : SV_VertexID)
{
	PPVSOutput output;
	output.uv = float2((vertexId << 1) & 2, vertexId & 2);
	output.position = float4(output.uv * 2.0f - 1.0f, 0.0f, 1.0f);
	return output;
}

#endif

