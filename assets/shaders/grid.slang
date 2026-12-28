#include "includes/ShaderTypes.h"

[[vk::push_constant]] ConstantBuffer<GridPushConstants> pc;

struct VertexOutput
{
	float4 position : SV_Position;
};

[PipelineState("TriangleList", "None")]
[shader("vertex")]
VertexOutput vertexMain(uint vertexID : SV_VertexID)
{
	float2 positions[6] = {
		float2(-1, -1), float2(1, -1), float2(1, 1),
		float2(1, 1), float2(-1, 1), float2(-1, -1)
	};

	VertexOutput output;
	output.position = float4(positions[vertexID], 0.0, 1.0);
	return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target
{
    float2 pixelCoord = (input.position.xy - float2(0.5, 0.5)) - pc.offset;
    float2 worldPerPixel = pc.camZoom * pc.scale;
    float2 worldPos = (pixelCoord * worldPerPixel) + pc.camPos;

    float chunkSize = pc.tileSize * pc.chunkMult;
    float2 pixelsPerTile = pc.tileSize / max(worldPerPixel, float2(1e-5, 1e-5));
    float2 pixelsPerChunk = chunkSize / max(worldPerPixel, float2(1e-5, 1e-5));

    float2 tileDistPx = abs(frac(worldPos / pc.tileSize + 0.5) - 0.5) * pixelsPerTile;
    float2 chunkDistPx = abs(frac(worldPos / chunkSize + 0.5) - 0.5) * pixelsPerChunk;

    float minTileDistPx = min(tileDistPx.x, tileDistPx.y);
    float minChunkDistPx = min(chunkDistPx.x, chunkDistPx.y);

    float tileCov = 1.0 - smoothstep(0.0, 1.0, minTileDistPx);
    float chunkCov = 1.0 - smoothstep(0.0, 1.0, minChunkDistPx);

    float minTilePx = min(pixelsPerTile.x, pixelsPerTile.y);
    float minChunkPx = min(pixelsPerChunk.x, pixelsPerChunk.y);
    float tileFade = smoothstep(7.0, 22.0, minTilePx);
    float chunkFade = smoothstep(14.0, 48.0, minChunkPx);

    float chunkAlpha = chunkCov * chunkFade * 0.14;
    float tileAlpha = tileCov * tileFade * 0.022;

    if (chunkAlpha > tileAlpha && chunkAlpha > 0.001)
    {
        return float4(SRGBToLinear(float3(0.95, 0.78, 0.30)), chunkAlpha);
    }

    if (tileAlpha > 0.001)
    {
        return float4(1.0, 1.0, 1.0, tileAlpha);
    }

    discard;
    return float4(0.0, 0.0, 0.0, 0.0);
}