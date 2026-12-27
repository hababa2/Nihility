#include "PostProcess.h"

// Built-in Scene Transition Shader
// pc.intensity: progress in [0, 1] (0 = fully visible, 1 = fully covered)
// pc.params0:   rgb = transition color, w = transition type
//               1 = Fade
//               2 = Iris (circle wipe around focal UV)
//               3 = WipeLeft
//               4 = WipeRight
//               5 = WipeUp
//               6 = WipeDown
//               7 = Diamond grid wipe
//               8 = Pixelate + Fade
// pc.params1:   xy = focal UV (0..1), z = edge softness, w = scale / phase sign
[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	const float p = saturate(pc.intensity);
	const float3 trColor = pc.params0.rgb;
	const int type = (int)round(pc.params0.w);
	const float2 focal = pc.params1.xy;
	const float softness = max(pc.params1.z, 0.001);
	const float scale = max(abs(pc.params1.w), 1.0);
	const bool fadingIn = (pc.params1.w < 0.0);

	float2 sampleUV = input.uv;

	// Pixelate mosaic ramps up with progress before blending to transition color
	if (type == 8 && p > 0.001)
	{
		float blocks = lerp(240.0, max(4.0, scale), smoothstep(0.0, 0.85, p));
		float aspect = pc.resolution.x / max(pc.resolution.y, 1.0);
		float2 grid = float2(blocks * aspect, blocks);
		sampleUV = (floor(sampleUV * grid) + 0.5) / grid;
	}

	float4 scene = SampleScene(sampleUV);
	if (p <= 0.0001 || type <= 0)
	{
		return scene;
	}
	if (p >= 0.9999)
	{
		return float4(trColor, 1.0);
	}

	float mask = p;

	if (type == 1 || type == 8)
	{
		// Solid Fade / Pixelate-Fade
		mask = p;
	}
	else if (type == 2)
	{
		// Aspect-corrected Iris (circle wipe around focal UV)
		float aspect = pc.resolution.x / max(pc.resolution.y, 1.0);
		float2 d = (input.uv - focal) * float2(aspect, 1.0);
		float dist = length(d);

		// Max corner distance from focal point so radius 0..1 fully covers the screen
		float2 c0 = (float2(0.0, 0.0) - focal) * float2(aspect, 1.0);
		float2 c1 = (float2(1.0, 0.0) - focal) * float2(aspect, 1.0);
		float2 c2 = (float2(0.0, 1.0) - focal) * float2(aspect, 1.0);
		float2 c3 = (float2(1.0, 1.0) - focal) * float2(aspect, 1.0);
		float maxDist = max(max(length(c0), length(c1)), max(length(c2), length(c3)));

		float normDist = dist / max(maxDist, 0.001);
		float radius = (1.0 - p) * (1.0 + softness);
		mask = smoothstep(radius - softness, radius, normDist);
	}
	else if (type == 3 || type == 4 || type == 5 || type == 6)
	{
		// Directional Wipe (sweeps across on FadeOut and continues through on FadeIn)
		float coord = input.uv.x;
		if (type == 4) { coord = 1.0 - input.uv.x; }
		else if (type == 5) { coord = 1.0 - input.uv.y; }
		else if (type == 6) { coord = input.uv.y; }

		if (fadingIn)
		{
			// Reveal along the same sweep direction
			float edge = (1.0 - p) * (1.0 + softness) - softness;
			mask = smoothstep(edge, edge + softness, coord);
		}
		else
		{
			float edge = p * (1.0 + softness);
			mask = 1.0 - smoothstep(edge - softness, edge, coord);
		}
	}
	else if (type == 7)
	{
		// Stylized diagonal diamond-grid wipe
		float aspect = pc.resolution.x / max(pc.resolution.y, 1.0);
		float2 cells = float2(scale * aspect, scale);
		float2 cellUV = frac(input.uv * cells) - 0.5;
		float diamond = abs(cellUV.x) + abs(cellUV.y); // 0 at center, 1 at corners
		float sweep = (input.uv.x + input.uv.y) * 0.5;
		if (fadingIn) { sweep = 1.0 - sweep; }

		float localP = clamp(p * 1.65 - sweep * 0.65, 0.0, 1.0);
		float threshold = localP * (1.0 + softness);
		mask = 1.0 - smoothstep(threshold - softness, threshold, diamond);
	}

	return float4(lerp(scene.rgb, trColor, saturate(mask)), scene.a);
}

