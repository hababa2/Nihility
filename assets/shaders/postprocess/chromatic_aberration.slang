#include "PostProcess.h"

// params0.x = pixel offset strength (default 3.0)
// intensity = blend amount (0..1)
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

