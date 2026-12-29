#include "PostProcess.h"

// @param intensity    "Blend"          float  1.00  0.0   1.0   0.05
// @param params0.x    "Waterline Y"    float  0.72  0.0   1.0   0.01
// @param params0.y    "Wave Amplitude" float  0.007 0.0   0.05  0.001
// @param params0.z    "Wave Frequency" float  24.0  1.0   80.0  1.0
// @param params0.w    "Wave Speed"     float  2.20  0.0   10.0  0.1
// @param params1.xyz  "Water Tint"     color3 0.07  0.26  0.34
// @param params1.w    "Reflection"     float  0.48  0.0   1.0   0.05

float CausticPattern(float2 p, float t)
{
	float2 a = p * 1.15f + float2(t * 0.35f, -t * 0.22f);
	float2 b = p * 1.65f + float2(-t * 0.28f, t * 0.31f);
	float w1 = sin(a.x * 3.1f + sin(a.y * 2.7f + t * 0.9f));
	float w2 = sin(b.y * 3.4f + cos(b.x * 2.9f - t * 0.8f));
	float c = pow(saturate(1.0f - abs(w1 + w2) * 0.45f), 4.0f);
	return c;
}

[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 baseCol = SampleScene(input.uv);
	float effectMix = saturate(pc.intensity);
	if (effectMix <= 0.0001f)
	{
		return baseCol;
	}

	float waterY = (pc.params0.x > 0.001f) ? pc.params0.x : 0.72f;
	float amp = (pc.params0.y > 0.0001f) ? pc.params0.y : 0.007f;
	float freq = (pc.params0.z > 0.001f) ? pc.params0.z : 24.0f;
	float speed = (pc.params0.w > 0.001f) ? pc.params0.w : 2.2f;

	float3 waterTint = (pc.params1.x + pc.params1.y + pc.params1.z > 0.001f)
		? pc.params1.xyz
		: float3(0.07f, 0.26f, 0.34f);
	float reflStrength = (pc.params1.w > 0.001f) ? saturate(pc.params1.w) : 0.48f;

	float t = pc.time * speed;
	float aspect = pc.resolution.x * pc.invResolution.y;

	// Subtle animated waterline undulation
	float surfaceRipple =
		sin(input.uv.x * freq * 1.3f + t * 1.4f) * 0.0022f +
		cos(input.uv.x * freq * 2.7f - t * 1.9f) * 0.0012f;
	float dynamicWaterY = waterY + surfaceRipple;

	if (input.uv.y < dynamicWaterY)
	{
		return baseCol;
	}

	float depthUV = input.uv.y - dynamicWaterY;
	float depthNorm = saturate(depthUV / max(0.05f, 1.0f - waterY));

	// Dual-octave refraction distortion
	float waveX =
		sin(input.uv.y * freq * 1.6f + t * 1.6f + sin(input.uv.x * freq * 0.6f - t)) * 0.65f +
		cos(input.uv.y * freq * 3.1f - t * 2.3f + input.uv.x * freq * 0.4f) * 0.35f;
	float waveY =
		cos(input.uv.x * freq * 1.4f - t * 1.3f + input.uv.y * freq * 0.5f) * 0.5f;

	float2 refractUV = saturate(input.uv + float2(waveX * amp, waveY * amp * 0.55f));
	float3 submerged = SampleScene(refractUV).rgb;

	// Planar screen-space reflection of the cave above the water
	float reflY = dynamicWaterY - depthUV;
	float3 reflected = waterTint;
	float reflMask = 0.0f;
	if (reflY >= 0.0f && reflY <= 1.0f)
	{
		float2 reflUV = saturate(float2(input.uv.x + waveX * amp * 1.35f, reflY + waveY * amp * 0.5f));
		reflected = SampleScene(reflUV).rgb;
		reflMask = reflStrength * (1.0f - depthNorm * 0.72f);
	}

	// Depth-based absorption toward cave water tint
	float3 tinted = lerp(submerged, submerged * (waterTint * 2.2f) + waterTint * 0.35f, 0.45f + depthNorm * 0.45f);
	float3 waterCol = lerp(tinted, reflected * (0.75f + waterTint * 0.6f), reflMask);

	// Animated underwater caustics (strongest near surface, fades in deep water)
	float2 causticPos = float2(input.uv.x * aspect * 3.2f, depthUV * 5.0f);
	float caustics = CausticPattern(causticPos, pc.time * 0.85f) * (1.0f - depthNorm * 0.65f);
	waterCol += (waterTint * 0.65f + float3(0.18f, 0.30f, 0.34f)) * caustics * 0.42f;

	// Crisp shimmering meniscus highlight right at the surface edge
	float meniscus = exp(-depthUV * 260.0f);
	float shimmer = 0.65f + 0.35f * sin(input.uv.x * freq * 4.0f + t * 3.2f);
	waterCol += float3(0.65f, 0.88f, 0.96f) * meniscus * shimmer * 0.55f;

	return float4(lerp(baseCol.rgb, waterCol, effectMix), baseCol.a);
}

