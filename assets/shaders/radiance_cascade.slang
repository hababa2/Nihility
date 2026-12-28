#include "includes/ShaderTypes.h"

struct LightGPU
{
	float2 position;
	float radius;
	float intensity;
	float4 color;      // rgb + a = type (0 = Point, 1 = Spot, 2 = Directional)
	float2 direction;  // normalized world direction
	float cosInner;    // cos(angularRadius)
	float cosOuter;    // cos(outerAngularRadius)
};

[[vk::binding(0, 0)]] Texture2D<float4> jfaMap;
[[vk::binding(1, 0)]] Sampler2D<float4> emissiveMap;
[[vk::binding(2, 0)]] Texture2D<float4> giMaterialMap;
[[vk::binding(3, 0)]] RWTexture2D<float4> rcAtlas;
[[vk::binding(4, 0)]] RWTexture2D<float4> giShR;
[[vk::binding(5, 0)]] RWTexture2D<float4> giShG;
[[vk::binding(6, 0)]] RWTexture2D<float4> giShB;
[[vk::binding(7, 0)]] StructuredBuffer<LightGPU> lights;

struct PushConstants
{
	uint cascadeIndex;
	uint maxCascades;
	float baseRayLength;
	float unitsPerTexel;
	uint lightCount;
	uint pad0;
	uint pad1;
	uint pad2;
};
[[vk::push_constant]] PushConstants pc;

float3 EvalDirectionalSky(float2 rayDir)
{
	float3 sky = float3(0.0);
	for (uint i = 0; i < pc.lightCount; ++i)
	{
		LightGPU light = lights[i];
		if ((uint)(light.color.a + 0.5) != 2u) { continue; }

		// Ray marches toward the light source (-light.direction)
		float align = dot(rayDir, -light.direction);
		float disk = smoothstep(light.cosOuter, light.cosInner, align);
		sky += light.color.rgb * light.intensity * disk;
	}
	return sky;
}

static const int BASE_RAYS = 16;
static const int BASE_RAYS_SHIFT = 4; // log2(16)
static const float TWO_PI = 6.28318530;

int GetOffsetY(int c, int H)
{
	return (H * 2 * ((1 << c) - 1)) >> c;
}

float3 BilinearReadProbePairAvg(int c, float2 spatialPos, int childBaseAngle, int W, int H)
{
	int A_c = BASE_RAYS << c;
	int offsetY = GetOffsetY(c, H);
	int maxX = (W >> c) - 1;
	int maxY = (H >> c) - 1;

	float2 p = spatialPos - 0.5;
	int2 p0 = int2(floor(p));
	int2 p1 = p0 + 1;
	float2 f = frac(p);

	int x0 = clamp(p0.x, 0, maxX);
	int x1 = clamp(p1.x, 0, maxX);
	int y0 = clamp(p0.y, 0, maxY) + offsetY;
	int y1 = clamp(p1.y, 0, maxY) + offsetY;

	int base0 = x0 * A_c + childBaseAngle;
	int base1 = x1 * A_c + childBaseAngle;

	// Adjacent texels (child1, child2) share cache lines and bilinear weights!
	float3 v00 = rcAtlas[int2(base0, y0)].rgb + rcAtlas[int2(base0 + 1, y0)].rgb;
	float3 v10 = rcAtlas[int2(base1, y0)].rgb + rcAtlas[int2(base1 + 1, y0)].rgb;
	float3 v01 = rcAtlas[int2(base0, y1)].rgb + rcAtlas[int2(base0 + 1, y1)].rgb;
	float3 v11 = rcAtlas[int2(base1, y1)].rgb + rcAtlas[int2(base1 + 1, y1)].rgb;

	float3 v0 = lerp(v00, v10, f.x);
	float3 v1 = lerp(v01, v11, f.x);
	return lerp(v0, v1, f.y) * 0.5;
}

float3 TraceCascadeRay(
	int c,
	int a,
	int2 spatial,
	float2 pixelPos,
	float spacing,
	float rayAngleWidth,
	float tStart,
	float tEnd,
	float tMax,
	bool originIsEntity,
	float2 jfaSize,
	float2 invJfaSize,
	int2 maxCoord,
	int W,
	int H)
{
	float angle = (float(a) + 0.5) * rayAngleWidth;
	float2 dir = float2(cos(angle), sin(angle));

	float t = tStart;
	float3 rayColor = float3(0.0);
	float3 transmittance = float3(1.0);
	bool exitingSelfEntity = originIsEntity;

	float lightMinStep = max(1.0, spacing * 0.5);
	int maxSteps = (c == 0) ? 12 : 64;

	for (int steps = 0; t < tMax && steps < maxSteps; ++steps)
	{
		float2 pos = pixelPos + dir * t;
		if (pos.x < 0.0 || pos.y < 0.0 || pos.x >= jfaSize.x || pos.y >= jfaSize.y) { break; }

		int2 ipos = int2(pos);
		float4 mat = giMaterialMap.Load(int3(ipos, 0));

		if (mat.a >= 0.99)
		{
			if (exitingSelfEntity && mat.r >= 0.5)
			{
				// Ray started inside this entity: exit cleanly with gentle absorption
				float stepSize = lightMinStep;
				float worldStep = stepSize * pc.unitsPerTexel;

				if (t < tEnd)
				{
					float4 emisSample = emissiveMap.SampleLevel(pos * invJfaSize, 0.0);
					if (emisSample.a <= 1.0)
					{
						float emitStep = min(stepSize, tEnd - t);
						float2 midPos = pixelPos + dir * (t + emitStep * 0.5);
						float3 midEmission = emissiveMap.SampleLevel(midPos * invJfaSize, 0.0).rgb;
						rayColor += midEmission * emitStep * transmittance;
					}
				}

				transmittance *= exp(-0.006 * worldStep);
				t += stepSize;
				continue;
			}

			transmittance = float3(0.0);
			break;
		}

		// Once ray leaves self entity into open air/medium, all entities occlude normally
		exitingSelfEntity = false;

		float4 emisSample = emissiveMap.SampleLevel(pos * invJfaSize, 0.0);
		float lightSDF = emisSample.a;

		float stepSize = lightMinStep;

		if (mat.a > 0.01)
		{
			// Inside a translucent optical medium (water / stained glass)
			stepSize = max(min(lightSDF, lightMinStep), 0.75);

			if (t < tEnd && lightSDF <= 1.0)
			{
				float emitStep = min(stepSize, tEnd - t);
				float2 midPos = pixelPos + dir * (t + emitStep * 0.5);
				float3 midEmission = emissiveMap.SampleLevel(midPos * invJfaSize, 0.0).rgb;
				rayColor += midEmission * emitStep * transmittance;
			}

			float worldStep = stepSize * pc.unitsPerTexel;
			transmittance *= exp(-mat.rgb * mat.a * worldStep * 0.025);
			if (max(transmittance.r, max(transmittance.g, transmittance.b)) < 0.002)
			{
				transmittance = float3(0.0);
				break;
			}
		}
		else
		{
			// Open air: leap via outside JFA SDF
			float2 nearestBoundary = jfaMap.Load(int3(ipos, 0)).rg;
			float boundarySDF = (nearestBoundary.x >= 0.0) ? distance(pos, nearestBoundary) : 4096.0;

			float coneRadius = (spacing * 0.5) + (t * rayAngleWidth * 0.5);

			if (boundarySDF <= 0.75)
			{
				int2 seedCoord = clamp(int2(nearestBoundary), int2(0, 0), maxCoord);
				if (giMaterialMap.Load(int3(seedCoord, 0)).a >= 0.99)
				{
					transmittance = float3(0.0);
					break;
				}
				stepSize = 1.0;
			}
			else
			{
				// Only fetch scattered seed material when actually grazing a solid boundary within the cone
				if (nearestBoundary.x >= 0.0 && t > 3.0 && boundarySDF < coneRadius)
				{
					int2 seedCoord = clamp(int2(nearestBoundary), int2(0, 0), maxCoord);
					if (giMaterialMap.Load(int3(seedCoord, 0)).a >= 0.99)
					{
						float stepVis = saturate((boundarySDF - 0.75) / coneRadius);
						stepVis = stepVis * stepVis * (3.0 - 2.0 * stepVis);
						transmittance = min(transmittance, float3(stepVis));
					}
				}

				float wallStep = (boundarySDF < coneRadius) ? (boundarySDF * 0.5) : (boundarySDF - 0.5);
				float safeMinStep = min(lightMinStep, max(wallStep, 1.0));
				stepSize = max(min(wallStep, lightSDF), safeMinStep);
			}

			if (t < tEnd && lightSDF <= 1.0)
			{
				float emitStep = min(stepSize, tEnd - t);
				float2 midPos = pixelPos + dir * (t + emitStep * 0.5);
				float3 midEmission = emissiveMap.SampleLevel(midPos * invJfaSize, 0.0).rgb;
				rayColor += midEmission * emitStep * transmittance;
			}
		}

		t += stepSize;
	}

	if (max(transmittance.r, max(transmittance.g, transmittance.b)) > 0.001)
	{
		if (c < (int)pc.maxCascades - 1)
		{
			float2 upperSpatial = (float2(spatial) + 0.5) * 0.5;
			rayColor += BilinearReadProbePairAvg(c + 1, upperSpatial, a * 2, W, H) * transmittance;
		}
		else if (pc.lightCount > 0u)
		{
			rayColor += EvalDirectionalSky(dir) * transmittance;
		}
	}

	return rayColor;
}

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId : SV_DispatchThreadID)
{
	float2 giSize;
	giShR.GetDimensions(giSize.x, giSize.y);

	float2 jfaSize;
	jfaMap.GetDimensions(jfaSize.x, jfaSize.y);

	int W = int(giSize.x);
	int H = int(giSize.y);
	int c = (int)pc.cascadeIndex;
	int WC = W >> c;
	int HC = H >> c;
	int rayCount = BASE_RAYS << c;

	float2 invJfaSize = 1.0 / jfaSize;
	int2 maxCoord = int2(int(jfaSize.x) - 1, int(jfaSize.y) - 1);
	float spacing = float(1 << c);
	float rayAngleWidth = TWO_PI / float(rayCount);

	float tStart = (c == 0) ? 0.75 : (pc.baseRayLength * float(1 << (2 * (c - 1))));
	float tEnd = pc.baseRayLength * float(1 << (2 * c));
	float tMax = (c < (int)pc.maxCascades - 1) ? (tEnd + spacing) : tEnd;

	// Cascades c > 0: 1 thread per (probe, ray) for 100% GPU occupancy & coalesced rcAtlas writes!
	if (c > 0)
	{
		if (threadId.x >= (uint)(WC * rayCount) || threadId.y >= (uint)HC) { return; }

		int shift = BASE_RAYS_SHIFT + c;
		int spatialX = int(threadId.x) >> shift;
		int a = int(threadId.x) & (rayCount - 1);
		int2 spatial = int2(spatialX, int(threadId.y));

		float2 pixelPos = (float2(spatial) + 0.5) * spacing;
		int2 originCoord = clamp(int2(pixelPos), int2(0, 0), maxCoord);
		float4 originMat = giMaterialMap.Load(int3(originCoord, 0));
		bool originIsEntity = (originMat.a >= 0.99 && originMat.r >= 0.5);

		float3 rayColor = TraceCascadeRay(
			c, a, spatial, pixelPos, spacing, rayAngleWidth,
			tStart, tEnd, tMax, originIsEntity,
			jfaSize, invJfaSize, maxCoord, W, H
		);

		rcAtlas[int2(int(threadId.x), GetOffsetY(c, H) + spatial.y)] = float4(rayColor, 1.0);
		return;
	}

	// Cascade 0: 1 thread per probe accumulates L1 SH directly in registers
	if (threadId.x >= (uint)WC || threadId.y >= (uint)HC) { return; }
	int2 spatial = int2(threadId.xy);
	float2 pixelPos = float2(spatial) + 0.5;

	int2 originCoord = clamp(int2(pixelPos), int2(0, 0), maxCoord);
	float4 originMat = giMaterialMap.Load(int3(originCoord, 0));
	bool originIsWall = (originMat.a >= 0.99 && originMat.r < 0.5);
	bool originIsEntity = (originMat.a >= 0.99 && originMat.r >= 0.5);

	if (originIsWall)
	{
		giShR[spatial] = float4(0.0, 0.0, 0.0, 0.0);
		giShG[spatial] = float4(0.0, 0.0, 0.0, 0.0);
		giShB[spatial] = float4(0.0, 0.0, 0.0, 0.0);
		return;
	}

	float3 shR = float3(0.0);
	float3 shG = float3(0.0);
	float3 shB = float3(0.0);

	for (int a = 0; a < BASE_RAYS; ++a)
	{
		float angle = (float(a) + 0.5) * rayAngleWidth;
		float2 dir = float2(cos(angle), sin(angle));

		float3 rayColor = TraceCascadeRay(
			0, a, spatial, pixelPos, 1.0, rayAngleWidth,
			tStart, tEnd, tMax, originIsEntity,
			jfaSize, invJfaSize, maxCoord, W, H
		);

		shR += float3(rayColor.r, rayColor.r * dir.x, rayColor.r * dir.y);
		shG += float3(rayColor.g, rayColor.g * dir.x, rayColor.g * dir.y);
		shB += float3(rayColor.b, rayColor.b * dir.x, rayColor.b * dir.y);
	}

	const float invRays = 1.0 / float(BASE_RAYS);
	giShR[spatial] = float4(shR * invRays, 1.0);
	giShG[spatial] = float4(shG * invRays, 1.0);
	giShB[spatial] = float4(shB * invRays, 1.0);
}