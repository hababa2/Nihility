#include "includes/ShaderTypes.h"

struct PushConstants
{
	float4x4 viewProj;
	float tileSize;
	float camZoom;
};
[[vk::push_constant]] ConstantBuffer<PushConstants> pc;

struct VertexInput
{
	float3 position;
	uint typeData;
};

struct VertexOutput
{
	float4 position : SV_Position;
	float2 worldPos;
	float3 color;
	nointerpolation uint edgeMask;
	nointerpolation uint colType;
};

float3 GetCollisionColor(uint type)
{
	switch (type)
	{
	case 1:  return float3(0.15, 0.90, 0.32); // Solid (Green)
	case 2:  return float3(0.95, 0.85, 0.18); // One-Way (Yellow)
	case 3:  return float3(0.24, 0.56, 1.00); // Climbable (Blue)
	case 4:  return float3(0.16, 0.86, 0.95); // Fluid (Cyan)
	case 5:  return float3(0.86, 0.92, 1.00); // Slippery (Ice White)
	case 6:  return float3(0.96, 0.24, 0.24); // Hazard (Red)
	case 7:  return float3(0.88, 0.30, 0.92); // Trigger (Magenta)
	case 8:
	case 9:
	case 10:
	case 11: return float3(0.22, 0.94, 0.62); // Half Tiles (Mint)
	case 12:
	case 13:
	case 14:
	case 15: return float3(0.62, 0.96, 0.24); // Sloped Tiles (Lime)
	default: return float3(1.0, 1.0, 1.0);
	}
}

[PipelineState("TriangleList", "None")]
[shader("vertex")]
VertexOutput vertexMain(VertexInput input)
{
	uint edgeFlags = input.typeData & 15u;
	uint colType = input.typeData >> 4u;

	VertexOutput output;
	output.position = mul(pc.viewProj, float4(input.position, 1.0));
	output.worldPos = input.position.xy;
	output.color = GetCollisionColor(colType);
	output.edgeMask = edgeFlags;
	output.colType = colType;

	return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
	float s = max(pc.tileSize, 1.0);
	float2 tileLocal = input.worldPos - floor(input.worldPos / s) * s;

	// Screen-space constant ~1.5px outline regardless of camera zoom
	float pxWorld = max(fwidth(input.worldPos.x), fwidth(input.worldPos.y));
	float thickness = clamp(pxWorld * 1.5, 0.15, s * 0.22);

	bool drawBorder = false;

	// Outer tile edges (respect neighbor edgeMask for merged regions)
	if ((input.edgeMask & 1u) != 0u && tileLocal.y <= thickness)         { drawBorder = true; }
	if ((input.edgeMask & 2u) != 0u && tileLocal.x >= s - thickness)     { drawBorder = true; }
	if ((input.edgeMask & 4u) != 0u && tileLocal.y >= s - thickness)     { drawBorder = true; }
	if ((input.edgeMask & 8u) != 0u && tileLocal.x <= thickness)         { drawBorder = true; }

	// Inner edges for Half Tiles (8..11) and Diagonal Hypotenuses for Slopes (12..15)
	if (input.colType == 8u || input.colType == 9u)
	{
		if (abs(tileLocal.y - s * 0.5) <= thickness) { drawBorder = true; }
	}
	else if (input.colType == 10u || input.colType == 11u)
	{
		if (abs(tileLocal.x - s * 0.5) <= thickness) { drawBorder = true; }
	}
	else if (input.colType == 12u || input.colType == 14u)
	{
		// '/' diagonal: x + y == s
		float diagDist = abs(tileLocal.x + tileLocal.y - s) * 0.70710678;
		if (diagDist <= thickness) { drawBorder = true; }
	}
	else if (input.colType == 13u || input.colType == 15u)
	{
		// '\' diagonal: x == y
		float diagDist = abs(tileLocal.x - tileLocal.y) * 0.70710678;
		if (diagDist <= thickness) { drawBorder = true; }
	}

	if (drawBorder)
	{
		return float4(input.color, 0.92);
	}

	return float4(input.color, 0.20);
}