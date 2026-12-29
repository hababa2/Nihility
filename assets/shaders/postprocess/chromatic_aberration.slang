#include "PostProcess.h"

// @param intensity  "Strength"    float 0.80 0.0 2.0  0.05
// @param params0.x  "Offset (px)" float 3.00 0.0 24.0 0.25
[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 baseCol = SampleScene(input.uv);
	float strengthPx = (pc.params0.x > 0.001f) ? pc.params0.x : 3.0f;

	float2 dir = input.uv - float2(0.5f, 0.5f);
	float2 offset = dir * (strengthPx * pc.invResolution) * pc.intensity;

	float r = SampleScene(saturate(input.uv + offset)).r;
	float g = baseCol.g;
	float b = SampleScene(saturate(input.uv - offset)).b;
	return float4(r, g, b, baseCol.a);
}

