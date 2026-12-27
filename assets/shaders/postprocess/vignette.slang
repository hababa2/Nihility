#include "PostProcess.h"

// params0.x = outer radius (default 0.78)
// params0.y = softness (default 0.45)
// intensity = darkness strength (0..1)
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

