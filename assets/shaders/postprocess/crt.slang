#include "PostProcess.h"

// @param intensity  "Blend"             float 0.75  0.0  1.0   0.05
// @param params0.x  "Scanline Count"    float 240.0 40.0 720.0 10.0
// @param params0.y  "Barrel Curvature"  float 0.06  0.0  0.4   0.01
// @param params0.z  "Scanline Darkness" float 0.25  0.0  1.0   0.02
[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float scanCount = (pc.params0.x > 1.0f) ? pc.params0.x : 240.0f;
	float curve = pc.params0.y;
	float scanDark = (pc.params0.z > 0.001f) ? pc.params0.z : 0.25f;

	float2 centered = input.uv * 2.0f - 1.0f;
	float2 warped = centered + centered * dot(centered, centered) * curve * pc.intensity;
	float2 uv = warped * 0.5f + 0.5f;

	if (any(uv < float2(0.0f, 0.0f)) || any(uv > float2(1.0f, 1.0f)))
	{
		return float4(0.0f, 0.0f, 0.0f, 1.0f);
	}

	float4 baseCol = SampleScene(uv);
	float scan = sin(uv.y * scanCount * 3.14159265f * 2.0f) * 0.5f + 0.5f;
	float scanFactor = lerp(1.0f, 1.0f - scanDark * (1.0f - scan), saturate(pc.intensity));
	return float4(baseCol.rgb * scanFactor, baseCol.a);
}

