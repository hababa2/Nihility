#include "PostProcess.h"

[shader("fragment")]
float4 fsMain(PPVSOutput input) : SV_Target
{
	return SampleScene(input.uv);
}

