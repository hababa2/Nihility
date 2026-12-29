#include "PostProcess.h"

// @param intensity    "Bloom Strength" float  0.75 0.0  3.0  0.05
// @param params0.x    "Threshold"      float  0.62 0.0  1.5  0.02
// @param params0.y    "Soft Knee"      float  0.30 0.01 1.0  0.02
// @param params0.z    "Spread (px)"    float  14.0 1.0  64.0 0.5
// @param params0.w    "Saturation"     float  1.20 0.0  3.0  0.05
// @param params1.xyz  "Bloom Tint"     color3 1.0  1.0  1.0

float3 ExtractBright(float3 color, float threshold, float knee)
{
	float br = max(color.r, max(color.g, color.b));
	float rq = clamp(br - threshold + knee, 0.0f, 2.0f * knee);
	rq = (rq * rq) / max(4.0f * knee, 1e-4f);
	float weight = max(rq, br - threshold) / max(br, 1e-4f);
	return color * saturate(weight);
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

	float threshold = (pc.params0.x > 0.001f) ? pc.params0.x : 0.62f;
	float knee = (pc.params0.y > 0.001f) ? pc.params0.y : 0.30f;
	float radiusPx = (pc.params0.z > 0.001f) ? pc.params0.z : 14.0f;
	float satBoost = (pc.params0.w > 0.001f) ? pc.params0.w : 1.20f;
	float3 tint = (pc.params1.x + pc.params1.y + pc.params1.z > 0.001f)
		? pc.params1.xyz
		: float3(1.0f, 1.0f, 1.0f);

	float2 texel = pc.invResolution;

	static const float2 kInnerOffsets[8] = {
		float2( 1.000f,  0.000f),
		float2( 0.707f,  0.707f),
		float2( 0.000f,  1.000f),
		float2(-0.707f,  0.707f),
		float2(-1.000f,  0.000f),
		float2(-0.707f, -0.707f),
		float2( 0.000f, -1.000f),
		float2( 0.707f, -0.707f)
	};

	static const float2 kOuterOffsets[8] = {
		float2( 0.924f,  0.383f),
		float2( 0.383f,  0.924f),
		float2(-0.383f,  0.924f),
		float2(-0.924f,  0.383f),
		float2(-0.924f, -0.383f),
		float2(-0.383f, -0.924f),
		float2( 0.383f, -0.924f),
		float2( 0.924f, -0.383f)
	};

	float3 accum = ExtractBright(baseCol.rgb, threshold, knee) * 0.22f;
	float totalW = 0.22f;

	float2 innerStep = texel * (radiusPx * 0.38f);
	float2 midStep   = texel * (radiusPx * 0.75f);
	float2 outerStep = texel * (radiusPx * 1.25f);

	for (int i = 0; i < 8; ++i)
	{
		float3 cIn  = SampleScene(saturate(input.uv + kInnerOffsets[i] * innerStep)).rgb;
		float3 cMid = SampleScene(saturate(input.uv + kOuterOffsets[i] * midStep)).rgb;
		float3 cOut = SampleScene(saturate(input.uv + kInnerOffsets[i] * outerStep)).rgb;

		accum += ExtractBright(cIn,  threshold, knee) * 0.060f;
		accum += ExtractBright(cMid, threshold, knee) * 0.032f;
		accum += ExtractBright(cOut, threshold, knee) * 0.016f;
		totalW += 0.108f;
	}

	float3 bloom = (accum / totalW) * tint;
	float luma = dot(bloom, float3(0.2126f, 0.7152f, 0.0722f));
	bloom = max(0.0f, lerp(float3(luma, luma, luma), bloom, satBoost));

	return float4(baseCol.rgb + bloom * strength, baseCol.a);
}
