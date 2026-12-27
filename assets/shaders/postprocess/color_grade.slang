#include "PostProcess.h"

// params0.x = exposure (default 1.0)
// params0.y = contrast (default 1.0)
// params0.z = saturation (default 1.0)
// params0.w = gamma (default 1.0)
// params1.rgb = color tint (default 1, 1, 1)
[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 baseCol = SampleScene(input.uv);
	float exposure = (pc.params0.x > 0.001f) ? pc.params0.x : 1.0f;
	float contrast = (pc.params0.y > 0.001f) ? pc.params0.y : 1.0f;
	float saturation = (pc.params0.z >= 0.0f) ? pc.params0.z : 1.0f;
	float gammaVal = (pc.params0.w > 0.001f) ? pc.params0.w : 1.0f;
	float3 tint = (dot(pc.params1.rgb, pc.params1.rgb) > 0.001f) ? pc.params1.rgb : float3(1.0f, 1.0f, 1.0f);

	float3 col = baseCol.rgb * exposure * tint;
	col = (col - 0.5f) * contrast + 0.5f;
	float luma = dot(col, float3(0.2126f, 0.7152f, 0.0722f));
	col = lerp(float3(luma, luma, luma), col, saturation);
	col = pow(max(col, float3(0.0f, 0.0f, 0.0f)), float3(gammaVal, gammaVal, gammaVal));

	return float4(lerp(baseCol.rgb, saturate(col), saturate(pc.intensity)), baseCol.a);
}

