#include "PostProcess.h"

// @param intensity    "Fog Strength"  float  0.75 0.0  1.0  0.05
// @param params0.x    "Density"       float  0.32 0.0  1.0  0.02
// @param params0.y    "Floor Bias"    float  0.55 0.0  1.0  0.05
// @param params0.z    "Drift Speed"   float  0.35 0.0  3.0  0.05
// @param params0.w    "Spore Motes"   float  0.40 0.0  2.0  0.05
// @param params1.xyz  "Fog Tint"      color3 0.09 0.15 0.22
// @param params1.w    "Light Scatter" float  0.65 0.0  2.0  0.05

float Hash21(float2 p)
{
	p = frac(p * float2(123.34f, 456.21f));
	p += dot(p, p + 45.32f);
	return frac(p.x * p.y);
}

float ValueNoise(float2 p)
{
	float2 i = floor(p);
	float2 f = frac(p);
	f = f * f * (3.0f - 2.0f * f);

	float a = Hash21(i);
	float b = Hash21(i + float2(1.0f, 0.0f));
	float c = Hash21(i + float2(0.0f, 1.0f));
	float d = Hash21(i + float2(1.0f, 1.0f));
	return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float FbmFog(float2 p)
{
	float sum = 0.0f;
	float amp = 0.52f;
	for (int i = 0; i < 4; ++i)
	{
		sum += ValueNoise(p) * amp;
		p = p * 2.03f + float2(17.1f, 31.7f);
		amp *= 0.5f;
	}
	return sum;
}

float DustLayer(float2 uv, float scale, float t, float seed)
{
	float2 p = uv * scale + float2(sin(t * 0.3f + seed) * 0.4f, t * 0.25f);
	float2 cell = floor(p);
	float2 f = frac(p);
	float rnd = Hash21(cell + seed);
	if (rnd < 0.78f) { return 0.0f; }

	float2 motePos = float2(
		0.5f + 0.32f * sin(t * (0.7f + rnd) + rnd * 12.0f),
		0.5f + 0.32f * cos(t * (0.5f + rnd) + rnd * 19.0f)
	);
	float d = length(f - motePos);
	float pulse = 0.55f + 0.45f * sin(t * 2.2f + rnd * 25.0f);
	return smoothstep(0.11f, 0.015f, d) * pulse;
}

[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	float4 baseCol = SampleScene(input.uv);
	float strength = saturate(pc.intensity);
	if (strength <= 0.0001f)
	{
		return baseCol;
	}

	float density = (pc.params0.x > 0.001f) ? pc.params0.x : 0.32f;
	float heightBias = saturate(pc.params0.y);
	float speed = (pc.params0.z > 0.001f) ? pc.params0.z : 0.35f;
	float moteStrength = max(0.0f, pc.params0.w);

	float3 fogTint = (pc.params1.x + pc.params1.y + pc.params1.z > 0.001f)
		? pc.params1.xyz
		: float3(0.09f, 0.15f, 0.22f);
	float lightScatter = max(0.0f, pc.params1.w);

	float aspect = pc.resolution.x * pc.invResolution.y;
	float2 p = float2(input.uv.x * aspect, input.uv.y);
	float t = pc.time * speed;

	float n1 = FbmFog(p * 2.4f + float2(t * 0.28f, -t * 0.09f));
	float n2 = FbmFog(p * 4.8f + float2(-t * 0.18f, t * 0.14f) + float2(n1 * 0.6f, 0.0f));
	float mist = saturate((n1 * 0.6f + n2 * 0.4f) * 1.15f - 0.18f);

	// Optional bottom-hugging cave depth falloff
	float vertWeight = lerp(1.0f, smoothstep(0.05f, 1.0f, input.uv.y), heightBias);
	float fogFactor = saturate(mist * vertWeight * density * strength);

	// Soft local scene illumination (5-tap wide average) so fog near torches glows warmly
	float2 scOff = pc.invResolution * 24.0f;
	float3 localLight = baseCol.rgb * 0.36f
		+ SampleScene(saturate(input.uv + float2( scOff.x,  scOff.y))).rgb * 0.16f
		+ SampleScene(saturate(input.uv + float2(-scOff.x,  scOff.y))).rgb * 0.16f
		+ SampleScene(saturate(input.uv + float2( scOff.x, -scOff.y))).rgb * 0.16f
		+ SampleScene(saturate(input.uv + float2(-scOff.x, -scOff.y))).rgb * 0.16f;

	float3 litFog = fogTint + localLight * lightScatter;
	float3 result = lerp(baseCol.rgb, litFog, fogFactor);

	// Floating subterranean dust / bioluminescent spores
	if (moteStrength > 0.001f)
	{
		float m1 = DustLayer(p, 14.0f, pc.time * 0.65f, 3.1f);
		float m2 = DustLayer(p, 24.0f, pc.time * 0.45f, 11.7f) * 0.65f;
		float motes = (m1 + m2) * moteStrength * strength;
		float3 moteCol = float3(0.45f, 0.62f, 0.72f) * 0.30f + localLight * 1.10f;
		result += moteCol * motes;
	}

	return float4(result, baseCol.a);
}
