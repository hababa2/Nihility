#include "PostProcess.h"

// @param intensity  "Darkness"     float 0.65 0.0  1.0 0.05
// @param params0.x  "Outer Radius" float 0.78 0.1  1.5 0.02
// @param params0.y  "Softness"     float 0.45 0.01 1.0 0.02
[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 col = SampleScene(input.uv);
	float radius = (pc.params0.x > 0.001f) ? pc.params0.x : 0.78f;
	float softness = (pc.params0.y > 0.001f) ? pc.params0.y : 0.45f;

	float2 d = input.uv - float2(0.5f, 0.5f);
	float dist = length(d) * 1.41421356f;
	float vig = smoothstep(radius, max(0.001f, radius - softness), dist);
	float factor = lerp(1.0f, vig, saturate(pc.intensity));
	return float4(col.rgb * factor, col.a);
}

