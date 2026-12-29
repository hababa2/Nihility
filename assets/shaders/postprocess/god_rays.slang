#include "PostProcess.h"

// @param intensity    "Ray Strength"    float  0.60 0.0  3.0  0.05
// @param params0.xy   "Light Origin UV" vec2   0.50 0.08 0.0  1.0  0.02
// @param params0.z    "Ray Length"      float  0.85 0.1  2.0  0.05
// @param params0.w    "Decay"           float  0.94 0.70 0.99 0.01
// @param params1.xyz  "Ray Tint"        color3 1.0  0.92 0.76
// @param params1.w    "Threshold"       float  0.42 0.0  1.0  0.02

float InterleavedGradientNoise(float2 pixelPos)
{
	float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
	return frac(magic.z * frac(dot(pixelPos, magic.xy)));
}

[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 baseCol = SampleScene(input.uv);
	float strength = max(0.0f, pc.intensity);
	if (strength <= 0.0001f)
	{
		return baseCol;
	}

	float2 origin = (pc.params0.x > 0.0001f || pc.params0.y > 0.0001f) ? pc.params0.xy : float2(0.5f, 0.08f);
	float density = (pc.params0.z > 0.001f) ? pc.params0.z : 0.85f;
	float decay = (pc.params0.w > 0.001f) ? clamp(pc.params0.w, 0.70f, 0.99f) : 0.94f;
	float3 tint = (pc.params1.x + pc.params1.y + pc.params1.z > 0.001f)
		? pc.params1.xyz
		: float3(1.0f, 0.92f, 0.76f);
	float threshold = (pc.params1.w > 0.001f) ? pc.params1.w : 0.42f;

	static const int kSamples = 24;
	float2 deltaUV = (input.uv - origin) * (density / float(kSamples));

	// Jitter start offset with interleaved gradient noise to eliminate radial banding
	float jitter = InterleavedGradientNoise(input.position.xy);
	float2 sampleUV = input.uv - deltaUV * jitter;

	float illuminationDecay = 1.0f;
	float3 accum = float3(0.0f, 0.0f, 0.0f);

	for (int i = 0; i < kSamples; ++i)
	{
		sampleUV -= deltaUV;
		if (sampleUV.x < 0.0f || sampleUV.x > 1.0f || sampleUV.y < 0.0f || sampleUV.y > 1.0f)
		{
			break;
		}
		float3 s = SampleScene(sampleUV).rgb;
		float luma = dot(s, float3(0.2126f, 0.7152f, 0.0722f));
		float bright = saturate((luma - threshold) / max(0.05f, 1.0f - threshold));
		accum += s * bright * illuminationDecay;
		illuminationDecay *= decay;
	}

	float3 rays = (accum / float(kSamples)) * tint * (strength * 1.85f);
	return float4(baseCol.rgb + rays, baseCol.a);
}
