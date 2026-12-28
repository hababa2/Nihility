#include "includes/ShaderTypes.h"

struct LightGPU
{
	float2 position;
	float radius;
	float intensity;
	float4 color;      // rgb + a = type (0 = Point, 1 = Spot, 2 = Directional)
	float2 direction;  // normalized world direction
	float cosInner;    // cos(innerAngle)
	float cosOuter;    // cos(outerAngle)
};

struct PushConstants
{
	float2 giWorldOrigin;
	float unitsPerTexel;
	uint lightCount;
};
[[vk::push_constant]] PushConstants pc;

[[vk::binding(0, 0)]] StructuredBuffer<LightGPU> lights;
[[vk::binding(1, 0)]] RWTexture2D<float4> emissiveOutput;

[shader("compute")]
[numthreads(16, 16, 1)]
void main(uint3 threadId : SV_DispatchThreadID)
{
	float2 size;
	emissiveOutput.GetDimensions(size.x, size.y);
	int2 coord = int2(threadId.xy);

	if (coord.x >= (int)size.x || coord.y >= (int)size.y) { return; }

	float2 worldPos = pc.giWorldOrigin + (float2(coord) + 0.5) * pc.unitsPerTexel;

	float3 accumulatedLight = float3(0.0);
	float minLightSDF = 4096.0;

	for (uint i = 0; i < pc.lightCount; ++i)
	{
		LightGPU light = lights[i];
		uint lightType = (uint)(light.color.a + 0.5);

		// Directional lights (type == 2) are evaluated in the Radiance Cascade sky pass
		if (lightType == 2u) { continue; }

		float minRadius = 24.0;
		float giRadius = max(light.radius, minRadius);

		float2 toPixel = worldPos - light.position;
		float dist = length(toPixel);

		float distToLightEdge = max(dist - giRadius, 0.0) / pc.unitsPerTexel;
		minLightSDF = min(minLightSDF, distToLightEdge);

		if (dist < giRadius)
		{
			float angularWeight = 1.0;
			if (lightType == 1u)
			{
				// Cone (Spot) light: sharp forward-hemisphere cone mask
				float2 dirToPixel = (dist > 1e-4) ? (toPixel / dist) : light.direction;
				float cosTheta = dot(dirToPixel, light.direction);
				angularWeight = smoothstep(light.cosOuter, light.cosInner, cosTheta);
				if (angularWeight <= 0.001) { continue; }
			}

			float radiusRatio = light.radius / giRadius;
			float giIntensity = (light.intensity * radiusRatio * radiusRatio) / (giRadius * 0.25);

			float t = 1.0 - (dist / giRadius);
			float smoothFalloff = t * t * t;

			accumulatedLight += light.color.rgb * giIntensity * smoothFalloff * angularWeight;
		}
	}

	emissiveOutput[coord] = float4(accumulatedLight, minLightSDF);
}