#include "PostProcess.h"

// @param intensity   "Strength"      float 1.00  0.0   2.0   0.05
// @param params0.xy  "Center UV"     vec2  0.50  0.50  0.0   1.0  0.02
// @param params0.z   "Radius"        float 0.00  0.0   1.5   0.02
// @param params0.w   "Ring Width"    float 0.07  0.005 0.4   0.005
// @param params1.x   "Distortion"    float 0.035 0.0   0.15  0.002
// @param params1.y   "Chroma Split"  float 0.35  0.0   2.0   0.05
// @param params1.z   "Energy Rim"    float 0.40  0.0   2.0   0.05
// @param params1.w   "Preview Loop"  bool  1.0

[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 baseCol = SampleScene(input.uv);
	float strength = saturate(pc.intensity);
	if (strength <= 0.0001f)
	{
		return baseCol;
	}

	float2 center = (pc.params0.x > 0.0001f || pc.params0.y > 0.0001f) ? pc.params0.xy : float2(0.5f, 0.5f);
	float ringWidth = (pc.params0.w > 0.001f) ? pc.params0.w : 0.07f;
	float distortAmp = (pc.params1.x > 0.0001f) ? pc.params1.x : 0.035f;
	float chromaSplit = max(0.0f, pc.params1.y);
	float rimGlow = max(0.0f, pc.params1.z);

	float radius = pc.params0.z;
	float lifeFade = 1.0f;

	if (pc.params1.w > 0.5f)
	{
		// Auto-looping preview mode in Editor so designers can tune the shockwave live
		float cycle = frac(pc.time * 0.55f);
		radius = cycle * 0.95f;
		lifeFade = 1.0f - smoothstep(0.65f, 1.0f, cycle);
	}
	else if (radius <= 0.0001f)
	{
		return baseCol;
	}

	float aspect = pc.resolution.x * pc.invResolution.y;
	float2 delta = input.uv - center;
	float2 aspectDelta = float2(delta.x * aspect, delta.y);
	float dist = length(aspectDelta);

	float band = abs(dist - radius);
	if (band >= ringWidth)
	{
		return baseCol;
	}

	// Smooth bell curve across the ring with a crisp leading crest
	float normBand = band / ringWidth;
	float envelope = pow(1.0f - normBand, 2.0f) * lifeFade * strength;
	float signedWave = sin((dist - radius) / max(ringWidth, 1e-4f) * 3.14159265f);

	float2 dir = (dist > 1e-5f) ? (aspectDelta / dist) : float2(0.0f, 0.0f);
	float2 uvDir = float2(dir.x / max(aspect, 1e-4f), dir.y);
	float2 disp = uvDir * (signedWave * distortAmp * envelope);

	float3 col;
	if (chromaSplit > 0.001f)
	{
		float2 chromaOff = uvDir * (distortAmp * chromaSplit * envelope);
		col.r = SampleScene(saturate(input.uv + disp + chromaOff)).r;
		col.g = SampleScene(saturate(input.uv + disp)).g;
		col.b = SampleScene(saturate(input.uv + disp - chromaOff)).b;
	}
	else
	{
		col = SampleScene(saturate(input.uv + disp)).rgb;
	}

	if (rimGlow > 0.001f)
	{
		float crest = pow(1.0f - normBand, 4.0f) * lifeFade * strength;
		col += float3(0.55f, 0.85f, 1.0f) * (crest * rimGlow);
	}

	return float4(col, baseCol.a);
}

