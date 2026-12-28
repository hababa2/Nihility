#include "includes/ShaderTypes.h"

struct PushConstants
{
	uint albedoId;
	uint normalId;
	uint giShRId;
	uint giShGId;
	uint giShBId;
	uint jfaId;
	uint materialId;
	uint lightCount;
	float2 screenWorldMin;
	float2 screenWorldSize;
	float2 giWorldOrigin;
	float2 giWorldExtent;
	float wallPenetrationWorld;
	float pad0;
};
[[vk::push_constant]] PushConstants pc;

[[vk::binding(0, 0)]]
[GlobalTextures]
Sampler2D globalTextures[];

struct VSOutput
{
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};

float3 ACESFilm(float3 x)
{
	float a = 2.51f;
	float b = 0.03f;
	float c = 2.43f;
	float d = 0.59f;
	float e = 0.14f;
	return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0f, 1.0f);
}

float EvalL1SH(float3 sh, float3 N)
{
	// sh.x = L0 mean irradiance, sh.y = L1x, sh.z = L1y (world space: +X right, +Y down)
	// Flat surface N = (0, 0, 1) evaluates to exact sh.x (L0)
	float baseZ = lerp(0.45, 1.0, saturate(N.z));
	return max(0.0, sh.x * baseZ + (sh.y * N.x + sh.z * N.y) * 1.15);
}

float ComputeWallCornerAtten(int2 coord, float2 giSize, float unitsPerTexel, float penWorld, out float2 outSeed, out bool outIsWall)
{
	float2 uv = (float2(coord) + 0.5) / giSize;
	float4 mat = globalTextures[pc.materialId].SampleLevel(uv, 0.0);

	// Only solid tile walls (A >= 0.99 && R < 0.5) use Inside-SDF wall penetration;
	// entities (R >= 0.5) trace their own smooth directional GI directly in radiance_cascade.slang!
	outIsWall = (mat.a >= 0.99 && mat.r < 0.5);
	outSeed = float2(-1.0, -1.0);

	if (!outIsWall)
	{
		return 1.0;
	}

	float2 insideSeed = globalTextures[pc.jfaId].SampleLevel(uv, 0.0).ba;
	outSeed = insideSeed;

	if (insideSeed.x < 0.0)
	{
		return 0.0;
	}

	float distWorld = distance(float2(coord) + 0.5, insideSeed) * unitsPerTexel;
	float t = saturate(1.0 - distWorld / max(penWorld, 1.0));
	return pow(t, 1.25);
}

[shader("vertex")]
VSOutput vsMain(uint vertexId : SV_VertexID)
{
	VSOutput output;
	output.uv = float2((vertexId << 1) & 2, vertexId & 2);
	output.position = float4(output.uv * 2.0f - 1.0f, 0.0f, 1.0f);
	return output;
}

[shader("fragment")]
float4 fsMain(VSOutput input) : SV_Target
{
	float4 albedo = globalTextures[pc.albedoId].Sample(input.uv);

	if (pc.lightCount == 0u)
	{
		return albedo;
	}

	// Decode tangent-space normal (OpenGL +Y up) -> world space (+Y down)
	float3 nEnc = globalTextures[pc.normalId].Sample(input.uv).rgb;
	float3 N = normalize(nEnc * 2.0 - 1.0);
	N.y = -N.y;

	float2 worldPos = pc.screenWorldMin + input.uv * pc.screenWorldSize;
	float2 giUV = (worldPos - pc.giWorldOrigin) / pc.giWorldExtent;

	float3 giColor = float3(0.0);

	if (all(giUV >= float2(0.0, 0.0)) && all(giUV <= float2(1.0, 1.0)))
	{
		float2 giSize;
		globalTextures[pc.giShRId].GetDimensions(giSize.x, giSize.y);
		float unitsPerTexel = pc.giWorldExtent.x / giSize.x;

		float2 giTexelPos = giUV * giSize;

		// Smooth 2x2 bilinear inside-SDF wall attenuation (entities pass through with atten = 1.0)
		float2 base = giTexelPos - 0.5;
		int2 p0 = int2(floor(base));
		float2 f = frac(base);
		int2 maxC = int2(int(giSize.x) - 1, int(giSize.y) - 1);

		int2 c00 = clamp(p0,               int2(0, 0), maxC);
		int2 c10 = clamp(p0 + int2(1, 0),  int2(0, 0), maxC);
		int2 c01 = clamp(p0 + int2(0, 1),  int2(0, 0), maxC);
		int2 c11 = clamp(p0 + int2(1, 1),  int2(0, 0), maxC);

		float2 s00, s10, s01, s11;
		bool wall00, wall10, wall01, wall11;
		float a00 = ComputeWallCornerAtten(c00, giSize, unitsPerTexel, pc.wallPenetrationWorld, s00, wall00);
		float a10 = ComputeWallCornerAtten(c10, giSize, unitsPerTexel, pc.wallPenetrationWorld, s10, wall10);
		float a01 = ComputeWallCornerAtten(c01, giSize, unitsPerTexel, pc.wallPenetrationWorld, s01, wall01);
		float a11 = ComputeWallCornerAtten(c11, giSize, unitsPerTexel, pc.wallPenetrationWorld, s11, wall11);

		float atten = lerp(lerp(a00, a10, f.x), lerp(a01, a11, f.x), f.y);

		// Open-air and entity pixels sample directly; interior wall pixels pull from nearest open surface
		float2 sampleUV = giUV;
		if (wall00 && wall10 && wall01 && wall11)
		{
			float2 bestSeed = float2(-1.0, -1.0);
			float bestDist = 1e9;

			if (s00.x >= 0.0) { float d = distance(giTexelPos, s00); if (d < bestDist) { bestDist = d; bestSeed = s00; } }
			if (s10.x >= 0.0) { float d = distance(giTexelPos, s10); if (d < bestDist) { bestDist = d; bestSeed = s10; } }
			if (s01.x >= 0.0) { float d = distance(giTexelPos, s01); if (d < bestDist) { bestDist = d; bestSeed = s01; } }
			if (s11.x >= 0.0) { float d = distance(giTexelPos, s11); if (d < bestDist) { bestDist = d; bestSeed = s11; } }

			if (bestSeed.x >= 0.0)
			{
				float2 toSurface = bestSeed - giTexelPos;
				float len = length(toSurface);
				float2 dirOut = (len > 1e-4) ? (toSurface / len) : float2(0.0, 0.0);
				sampleUV = clamp((bestSeed + dirOut * 0.75) / giSize, float2(0.0, 0.0), float2(1.0, 1.0));
			}
			else
			{
				atten = 0.0;
			}
		}

		if (atten > 0.001)
		{
			float4 shR4 = globalTextures[pc.giShRId].Sample(sampleUV);
			float4 shG4 = globalTextures[pc.giShGId].Sample(sampleUV);
			float4 shB4 = globalTextures[pc.giShBId].Sample(sampleUV);

			// Un-premultiply solid-wall zero texels (alpha = 0) from hardware bilinear filtering
			float invValid = (shR4.a > 0.01) ? (1.0 / shR4.a) : 0.0;
			float3 shR = shR4.rgb * invValid;
			float3 shG = shG4.rgb * invValid;
			float3 shB = shB4.rgb * invValid;

			giColor = float3(
				EvalL1SH(shR, N),
				EvalL1SH(shG, N),
				EvalL1SH(shB, N)
			) * atten;
		}
	}

	float3 ambient = float3(0.005, 0.005, 0.008);
	float3 finalColor = albedo.rgb * (giColor + ambient);
	finalColor = ACESFilm(finalColor);
	finalColor += (hash(input.uv) - 0.5) / 255.0;

	return float4(finalColor, albedo.a);
}
