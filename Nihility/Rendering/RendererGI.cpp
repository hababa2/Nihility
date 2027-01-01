#include "Renderer.hpp"

#include "VulkanInclude.hpp"
#include "vma/vk_mem_alloc.h"
#include "Shader.hpp"
#include "Systems/Profiler.hpp"
#include "Components/Registry.hpp"
#include "Physics/Tilemap.hpp"

#include "shaders/includes/ShaderTypes.h"

#include <algorithm>

void Renderer::UpdateLightBuffer(U32 frameIndex)
{
	lightDataCache.Clear();

	// 1. Point lights (type = 0)
	ComponentView<PointLight> pointView = Registry::View<PointLight>();
	for (U32 i = 0; i < pointView.Size() && lightDataCache.Size() < MaxPointLights; ++i)
	{
		U32 id = pointView.GetEntity(i);
		auto [light] = pointView.Get(id);
		Transform2D transform = Registry::GetInterpolatedTransform(id);

		PointLightGPU gpuLight{};
		gpuLight.position = transform.position;
		gpuLight.radius = light.radius;
		gpuLight.intensity = light.intensity;
		gpuLight.color = Vector4(light.color, 0.0f);
		gpuLight.direction = { 1.0f, 0.0f };
		gpuLight.cosInner = -1.0f;
		gpuLight.cosOuter = -1.0f;

		lightDataCache.Push(gpuLight);
	}

	// 2. Spot / Cone lights (type = 1)
	ComponentView<SpotLight> spotView = Registry::View<SpotLight>();
	for (U32 i = 0; i < spotView.Size() && lightDataCache.Size() < MaxPointLights; ++i)
	{
		U32 id = spotView.GetEntity(i);
		auto [light] = spotView.Get(id);
		if (!light.enabled || light.intensity <= 0.001f) { continue; }
		Transform2D transform = Registry::GetInterpolatedTransform(id);

		constexpr F32 DegToRad = 3.14159265f / 180.0f;
		const F32 angleRad = transform.rotation + light.directionAngle * DegToRad;
		const F32 innerDeg = Math::Clamp(light.innerAngle, 1.0f, 89.0f);
		const F32 outerDeg = Math::Clamp(Math::Max(light.outerAngle, innerDeg + 1.0f), 2.0f, 90.0f);

		PointLightGPU gpuLight{};
		gpuLight.position = transform.position;
		gpuLight.radius = light.radius;
		gpuLight.intensity = light.intensity;
		gpuLight.color = Vector4(light.color, 1.0f);
		gpuLight.direction = { std::cos(angleRad), std::sin(angleRad) };
		gpuLight.cosInner = std::cos(innerDeg * DegToRad);
		gpuLight.cosOuter = std::cos(outerDeg * DegToRad);

		lightDataCache.Push(gpuLight);
	}

	// 3. Directional lights (type = 2)
	ComponentView<DirectionalLight> dirView = Registry::View<DirectionalLight>();
	for (U32 i = 0; i < dirView.Size() && lightDataCache.Size() < MaxPointLights; ++i)
	{
		U32 id = dirView.GetEntity(i);
		auto [light] = dirView.Get(id);
		if (!light.enabled || light.intensity <= 0.001f) { continue; }

		constexpr F32 DegToRad = 3.14159265f / 180.0f;
		const F32 angleRad = light.directionAngle * DegToRad;
		const F32 angRad = Math::Clamp(light.angularRadius, 0.5f, 45.0f) * DegToRad;
		const F32 outerRad = Math::Min(angRad * 1.6f, 65.0f * DegToRad);
		const F32 arcFraction = Math::Max(angRad / 3.14159265f, 0.03f);

		PointLightGPU gpuLight{};
		gpuLight.position = { 0.0f, 0.0f };
		gpuLight.radius = 0.0f;
		gpuLight.intensity = light.intensity * (0.28f / arcFraction);
		gpuLight.color = Vector4(light.color, 2.0f);
		gpuLight.direction = { std::cos(angleRad), std::sin(angleRad) };
		gpuLight.cosInner = std::cos(angRad);
		gpuLight.cosOuter = std::cos(outerRad);

		lightDataCache.Push(gpuLight);
	}

	if (!lightDataCache.Empty())
	{
		U64 bytesToWrite = lightDataCache.Size() * sizeof(PointLightGPU);
		Buffer& lightBuf = lightStorageBuffers[frameIndex];

		memcpy(lightBuf.mappedData, lightDataCache.Data(), bytesToWrite);

		vmaFlushAllocation(Renderer::vmaAllocator, lightBuf.allocation, 0, bytesToWrite);
	}
}

void Renderer::BindStaticGIDescriptors()
{
	// Determine which JFA ping-pong buffer holds the final SDF (deterministic from grid dims)
	const I32 maxDim = (I32)Math::Max(GIWorldGridWidth, GIWorldGridHeight);
	I32 stepSize = 1;
	while (stepSize * 2 < maxDim) { stepSize *= 2; }
	I32 isPing = 1;
	while (stepSize >= 1)
	{
		stepSize /= 2;
		isPing = (isPing == 1) ? 0 : 1;
	}
	finalSDF = !isPing ? &jfaBufferB : &jfaBufferA;

	for (U32 frameIndex = 0; frameIndex < MaxFramesInFlight; ++frameIndex)
	{
		if (lightInjectionShader.IsValid())
		{
			lightInjectionShader.UpdateStorageBuffer(0, 0, frameIndex, lightStorageBuffers[frameIndex].vkBuffer, lightStorageBuffers[frameIndex].size);
			lightInjectionShader.UpdateStorageImage(0, 1, frameIndex, emissiveTarget.imageView);
		}
		if (jfaInitShader.IsValid())
		{
			jfaInitShader.UpdateSampledImage(0, 0, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			jfaInitShader.UpdateStorageImage(0, 1, frameIndex, jfaBufferA.imageView);
		}
		if (jfaStepShader.IsValid())
		{
			jfaStepShader.UpdateStorageImage(0, 0, frameIndex, jfaBufferA.imageView);
			jfaStepShader.UpdateStorageImage(0, 1, frameIndex, jfaBufferB.imageView);
		}
		if (radianceCascadeShader.IsValid())
		{
			radianceCascadeShader.UpdateSampledImage(0, 0, frameIndex, finalSDF->imageView, finalSDF->vkSampler);
			radianceCascadeShader.UpdateSampledImage(0, 1, frameIndex, emissiveTarget.imageView, emissiveTarget.vkSampler);
			radianceCascadeShader.UpdateSampledImage(0, 2, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			radianceCascadeShader.UpdateStorageImage(0, 3, frameIndex, rcAtlas.imageView);
			radianceCascadeShader.UpdateStorageImage(0, 4, frameIndex, giShTargets[0].imageView);
			radianceCascadeShader.UpdateStorageImage(0, 5, frameIndex, giShTargets[1].imageView);
			radianceCascadeShader.UpdateStorageImage(0, 6, frameIndex, giShTargets[2].imageView);
			radianceCascadeShader.UpdateStorageBuffer(0, 7, frameIndex, lightStorageBuffers[frameIndex].vkBuffer, lightStorageBuffers[frameIndex].size);
		}
		if (hBlurShader.IsValid())
		{
			hBlurShader.UpdateSampledImage(0, 0, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			hBlurShader.UpdateSampledImage(0, 1, frameIndex, giShTargets[0].imageView, giShTargets[0].vkSampler);
			hBlurShader.UpdateSampledImage(0, 2, frameIndex, giShTargets[1].imageView, giShTargets[1].vkSampler);
			hBlurShader.UpdateSampledImage(0, 3, frameIndex, giShTargets[2].imageView, giShTargets[2].vkSampler);
			hBlurShader.UpdateStorageImage(0, 4, frameIndex, giShBlurTargets[0].imageView);
			hBlurShader.UpdateStorageImage(0, 5, frameIndex, giShBlurTargets[1].imageView);
			hBlurShader.UpdateStorageImage(0, 6, frameIndex, giShBlurTargets[2].imageView);
		}
		if (vBlurShader.IsValid())
		{
			vBlurShader.UpdateSampledImage(0, 0, frameIndex, giMaterialTarget.imageView, giMaterialTarget.vkSampler);
			vBlurShader.UpdateSampledImage(0, 1, frameIndex, giShBlurTargets[0].imageView, giShBlurTargets[0].vkSampler);
			vBlurShader.UpdateSampledImage(0, 2, frameIndex, giShBlurTargets[1].imageView, giShBlurTargets[1].vkSampler);
			vBlurShader.UpdateSampledImage(0, 3, frameIndex, giShBlurTargets[2].imageView, giShBlurTargets[2].vkSampler);
			vBlurShader.UpdateStorageImage(0, 4, frameIndex, giShTargets[0].imageView);
			vBlurShader.UpdateStorageImage(0, 5, frameIndex, giShTargets[1].imageView);
			vBlurShader.UpdateStorageImage(0, 6, frameIndex, giShTargets[2].imageView);
		}
	}
}

void Renderer::RunHRC(VkCommandBuffer_T* cmd)
{
	NH_PROFILE_CPU_SCOPE("Record GI", ProfilerColors::Amethyst);
	U32 frameIndex = (U32)(currentFrameNumber % MaxFramesInFlight);

	// Re-bind static GI descriptors only if any GI shader hot-reloaded
	static VkPipeline cachedPipelines[6]{};
	if (cachedPipelines[0] != lightInjectionShader.Pipeline() ||
		cachedPipelines[1] != jfaInitShader.Pipeline() ||
		cachedPipelines[2] != jfaStepShader.Pipeline() ||
		cachedPipelines[3] != radianceCascadeShader.Pipeline() ||
		cachedPipelines[4] != hBlurShader.Pipeline() ||
		cachedPipelines[5] != vBlurShader.Pipeline())
	{
		BindStaticGIDescriptors();
		cachedPipelines[0] = lightInjectionShader.Pipeline();
		cachedPipelines[1] = jfaInitShader.Pipeline();
		cachedPipelines[2] = jfaStepShader.Pipeline();
		cachedPipelines[3] = radianceCascadeShader.Pipeline();
		cachedPipelines[4] = hBlurShader.Pipeline();
		cachedPipelines[5] = vBlurShader.Pipeline();
	}

	UpdateLightBuffer(frameIndex);

	const Vector2 giWorldOrigin = GetGIWorldOrigin();
	const U32 gridDispatchX = (GIWorldGridWidth + 15) / 16;
	const U32 gridDispatchY = (GIWorldGridHeight + 15) / 16;

	{
		NH_PROFILE_GPU_SCOPE(cmd, "Light Injection", ProfilerColors::SunFlower);
		emissiveTarget.TransitionToStorage(cmd);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightInjectionShader.Pipeline());
		VkDescriptorSet lightInjectionSet = lightInjectionShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, lightInjectionShader.PipelineLayout(), 0, 1, &lightInjectionSet, 0, nullptr);

		struct LightPushConstants
		{
			Vector2 giWorldOrigin;
			F32 unitsPerTexel;
			U32 count;
		} lightPush = { giWorldOrigin, GIWorldUnitsPerTexel, (U32)lightDataCache.Size() };

		vkCmdPushConstants(cmd, lightInjectionShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(lightPush), &lightPush);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		ComputeMemoryBarrier(cmd);
	}

	I32 isPing = 1;
	{
		NH_PROFILE_GPU_SCOPE(cmd, "Jump Flood SDF", ProfilerColors::Carrot);
		jfaBufferA.TransitionToStorage(cmd);
		jfaBufferB.TransitionToStorage(cmd);

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaInitShader.Pipeline());
		VkDescriptorSet initSet = jfaInitShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaInitShader.PipelineLayout(), 0, 1, &initSet, 0, nullptr);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		ComputeMemoryBarrier(cmd);

		I32 maxDim = (I32)Math::Max(GIWorldGridWidth, GIWorldGridHeight);
		I32 stepSize = 1;
		while (stepSize * 2 < maxDim) { stepSize *= 2; }

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaStepShader.Pipeline());
		VkDescriptorSet stepSet = jfaStepShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, jfaStepShader.PipelineLayout(), 0, 1, &stepSet, 0, nullptr);

		while (stepSize >= 1)
		{
			struct { I32 size; I32 ping; } jfaPush{ stepSize, isPing };
			vkCmdPushConstants(cmd, jfaStepShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(jfaPush), &jfaPush);
			vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);
			ComputeMemoryBarrier(cmd);

			stepSize /= 2;
			isPing = isPing == 1 ? 0 : 1;
		}

		jfaBufferA.TransitionToSampled(cmd);
		jfaBufferB.TransitionToSampled(cmd);
		emissiveTarget.TransitionToSampled(cmd);
	}

	{
		NH_PROFILE_GPU_SCOPE(cmd, "Radiance Cascades", ProfilerColors::Alizarin);
		rcAtlas.TransitionToStorage(cmd);
		for (U32 i = 0; i < 3; ++i)
		{
			giShTargets[i].TransitionToStorage(cmd);
		}

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, radianceCascadeShader.Pipeline());

		finalSDF = !isPing ? &jfaBufferB : &jfaBufferA;

		VkDescriptorSet giSet = radianceCascadeShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, radianceCascadeShader.PipelineLayout(), 0, 1, &giSet, 0, nullptr);

		static constexpr const C* kCascadeNames[6] = {
			"RC Cascade 0", "RC Cascade 1", "RC Cascade 2",
			"RC Cascade 3", "RC Cascade 4", "RC Cascade 5"
		};
		static constexpr Color kCascadeColors[6] = {
			ProfilerColors::Alizarin, ProfilerColors::Carrot, ProfilerColors::SunFlower,
			ProfilerColors::Emerald, ProfilerColors::PeterRiver, ProfilerColors::Amethyst
		};

		for (I32 c = (I32)GIMaxCascades - 1; c >= 0; --c)
		{
			NH_PROFILE_GPU_SCOPE(cmd, kCascadeNames[c], kCascadeColors[c]);
			struct
			{
				U32 cascade;
				U32 maxCascades;
				F32 baseLength;
				F32 unitsPerTexel;
				U32 lightCount;
				U32 pad0;
				U32 pad1;
				U32 pad2;
			} rcPush = {
				(U32)c, GIMaxCascades, 2.5f, GIWorldUnitsPerTexel, (U32)lightDataCache.Size(), 0u, 0u, 0u
			};
			vkCmdPushConstants(cmd, radianceCascadeShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(rcPush), &rcPush);

			const U32 dispatchH = (GIWorldGridHeight >> c);
			// Cascades c > 0 dispatch 1 thread per (probe, ray) for full GPU occupancy & coalesced writes!
			const U32 dispatchW = (c > 0) ? (GIWorldGridWidth * BaseRayCount) : GIWorldGridWidth;

			vkCmdDispatch(cmd, (dispatchW + 15) / 16, (dispatchH + 15) / 16, 1);
			ComputeMemoryBarrier(cmd);
		}

		rcAtlas.TransitionToSampled(cmd);
	}

	{
		NH_PROFILE_GPU_SCOPE(cmd, "GI Spatial Blur", ProfilerColors::Wisteria);
		for (U32 i = 0; i < 3; ++i)
		{
			giShTargets[i].TransitionToSampled(cmd);
			giShBlurTargets[i].TransitionToStorage(cmd);
		}

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, hBlurShader.Pipeline());
		VkDescriptorSet hBlurSet = hBlurShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, hBlurShader.PipelineLayout(), 0, 1, &hBlurSet, 0, nullptr);

		struct BlurPush { Vector2Int direction; } hPush = { { 1, 0 } };
		vkCmdPushConstants(cmd, hBlurShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(hPush), &hPush);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		ComputeMemoryBarrier(cmd);

		for (U32 i = 0; i < 3; ++i)
		{
			giShBlurTargets[i].TransitionToSampled(cmd);
			giShTargets[i].TransitionToStorage(cmd);
		}

		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, vBlurShader.Pipeline());
		VkDescriptorSet vBlurSet = vBlurShader.GetDescriptorSet(0, frameIndex);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, vBlurShader.PipelineLayout(), 0, 1, &vBlurSet, 0, nullptr);

		BlurPush vPush = { { 0, 1 } };
		vkCmdPushConstants(cmd, vBlurShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(vPush), &vPush);
		vkCmdDispatch(cmd, gridDispatchX, gridDispatchY, 1);

		for (U32 i = 0; i < 3; ++i)
		{
			giShTargets[i].TransitionToSampled(cmd);
		}
	}
}

void Renderer::ComputeMemoryBarrier(VkCommandBuffer_T* cmd)
{
	VkMemoryBarrier2 memoryBarrier{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
	memoryBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	memoryBarrier.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
	memoryBarrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	memoryBarrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;

	VkDependencyInfo depInfo{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	depInfo.memoryBarrierCount = 1;
	depInfo.pMemoryBarriers = &memoryBarrier;

	vkCmdPipelineBarrier2(cmd, &depInfo);
}

void Renderer::SetEditorLightingPreview(bool enabled)
{
	editorLightingPreview = enabled;
}

bool Renderer::EditorLightingPreview()
{
	return editorLightingPreview;
}

Vector2 Renderer::GetGIWorldOrigin()
{
	Vector2 screenMin{ 0.0f, 0.0f };
	Vector2 screenSize{ (F32)TargetRenderWidth, (F32)TargetRenderHeight };
	GetScreenWorldBounds(screenMin, screenSize);

	Vector2 center = screenMin + screenSize * 0.5f;
	constexpr F32 snapWorld = (F32)(1u << (GIMaxCascades - 1)) * GIWorldUnitsPerTexel;
	Vector2 rawOrigin = center - Vector2(GIWorldExtentX * 0.5f, GIWorldExtentY * 0.5f);
	return Math::FloorF(rawOrigin / snapWorld) * snapWorld;
}

Matrix4 Renderer::GetGIWorldMatrix()
{
	Vector2 origin = GetGIWorldOrigin();
	return Matrix4::Orthographic(origin.x, origin.x + GIWorldExtentX, origin.y, origin.y + GIWorldExtentY, -1.0f, 1.0f);
}

