#include "PostProcess.h"

// @param intensity    "Blend"      float  1.00 0.0 1.0 0.05
// @param params0.x    "Exposure"   float  1.00 0.1 3.0 0.05
// @param params0.y    "Contrast"   float  1.00 0.2 2.5 0.05
// @param params0.z    "Saturation" float  1.00 0.0 2.5 0.05
// @param params0.w    "Gamma"      float  1.00 0.2 2.5 0.05
// @param params1.xyz  "Color Tint" color3 1.0  1.0 1.0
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

