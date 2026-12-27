#ifndef SHADER_TYPES
#define SHADER_TYPES

#ifdef __cplusplus
#include "Core/Containers.hpp"

typedef Matrix4 float4x4;
typedef Vector4 float4;
typedef Vector3 float3;
typedef Vector2 float2;
typedef unsigned int uint;
typedef String string;

#else
[__AttributeUsage(_AttributeTargets.Var)]
struct GlobalTexturesAttribute {};

[__AttributeUsage(_AttributeTargets.Function)]
struct PipelineState
{
	string topology;
	string cullMode;
};

float hash(float2 p) {
    return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453);
}

float3 SRGBToLinear(float3 srgb) {
    float3 c = max(srgb, float3(0.0));
    float3 low = c / 12.92;
    float3 high = pow((c + 0.055) / 1.055, float3(2.4));
    return lerp(low, high, step(float3(0.04045), c));
}
#endif

struct SpriteData
{
	float4x4 model;
	float4 color;
	float4 shadowMaterial;
	float4 uvRect;
	uint textureIndex;
	uint normalTextureIndex;
	uint zIndex;
	uint castShadow;
};

struct GridPushConstants
{
	float2 camPos;
	float2 camZoom;
	float2 offset;
	float scale;
	float tileSize;
	float chunkMult;
	float padding;
};

#endif