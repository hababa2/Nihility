#pragma once

#include "RenderingDefines.hpp"
#include "Shader.hpp"
#include "RenderTarget.hpp"

#include "Core/Containers.hpp"
#include "Core/Function.hpp"

#include <memory>

struct VkCommandBuffer_T;

struct NH_API PostProcessPushConstants
{
	U32 inputTextureId = 0;
	U32 albedoTextureId = 0;
	U32 normalTextureId = 0;
	U32 giTextureId = 0;
	Vector2 resolution{ 1920.0f, 1080.0f };
	Vector2 invResolution{ 1.0f / 1920.0f, 1.0f / 1080.0f };
	F32 time = 0.0f;
	F32 deltaTime = 0.0f;
	F32 intensity = 1.0f;
	F32 pad0 = 0.0f;
	Vector4 params0{ 0.0f, 0.0f, 0.0f, 0.0f };
	Vector4 params1{ 0.0f, 0.0f, 0.0f, 0.0f };
};

enum class ShaderParamType : U8
{
	Float  = 0,
	Vec2   = 1,
	Color3 = 2,
	Bool   = 3
};

enum class ShaderParamSlot : U8
{
	Intensity = 0,
	Params0   = 1,
	Params1   = 2
};

struct NH_API ShaderParamDesc
{
	String label;
	ShaderParamSlot slot = ShaderParamSlot::Params0;
	U8 componentStart = 0; // 0=x, 1=y, 2=z, 3=w
	U8 componentCount = 1; // 1=float/bool, 2=vec2, 3=color3
	ShaderParamType type = ShaderParamType::Float;
	Vector4 defaultValue{ 0.0f, 0.0f, 0.0f, 0.0f };
	F32 minValue = 0.0f;
	F32 maxValue = 0.0f;
	F32 step = 0.05f;
	bool hasRange = false;
};

struct NH_API PostProcessPass
{
	U32 id = U32_MAX;
	String name;
	String shaderPath;
	bool enabled = true;
	F32 intensity = 1.0f;
	Vector4 params0{ 0.0f, 0.0f, 0.0f, 0.0f };
	Vector4 params1{ 0.0f, 0.0f, 0.0f, 0.0f };
	Vector<ShaderParamDesc> reflectedParams;
	std::unique_ptr<Shader> shader;
};

struct NH_API RenderGraphContext
{
	VkCommandBuffer_T* commandBuffer = nullptr;
	U32 frameIndex = 0;
	U32 inputTextureId = 0;
	U32 albedoTextureId = 0;
	U32 normalTextureId = 0;
	U32 giTextureId = 0;
	const RenderTarget* inputTarget = nullptr;
	const RenderTarget* outputTarget = nullptr;
	Vector2 resolution{ 1920.0f, 1080.0f };
	F32 time = 0.0f;
	F32 deltaTime = 0.0f;

	const RenderTarget* GetTarget(StringView name) const;
};

struct NH_API CustomRenderPass
{
	U32 id = U32_MAX;
	String name;
	Vector<String> inputs;
	String output;
	bool enabled = true;
	bool isProjectScoped = false;
	Function<void(const RenderGraphContext&)> execute;
};

struct NH_API TransitionRenderParams
{
	bool active = false;
	U32 type = 1; // Matches TransitionType enum
	F32 progress = 0.0f; // 0 = visible, 1 = fully covered
	F32 softness = 0.04f;
	Vector3 color{ 0.0f, 0.0f, 0.0f };
	Vector2 focalUV{ 0.5f, 0.5f };
	F32 scale = 12.0f;
	bool fadingIn = false;
	String customShaderPath;
};

class NH_API RenderGraph
{
public:
	static bool Initialize();
	static void Shutdown();

	static bool HasActivePasses();
	static void SetEnabled(bool enabled);
	static bool IsEnabled();

	// Declarative Post-Process Stack
	static U32 AddPostProcess(
		StringView name,
		StringView shaderVirtualPath,
		F32 intensity = 1.0f,
		const Vector4& params0 = { 0.0f, 0.0f, 0.0f, 0.0f },
		const Vector4& params1 = { 0.0f, 0.0f, 0.0f, 0.0f },
		bool enabled = true
	);
	static bool RemovePostProcess(U32 passId);
	static bool MovePostProcess(U32 passId, I32 direction);
	static PostProcessPass* GetPostProcess(U32 passId);
	static PostProcessPass* FindPostProcessByName(StringView name);
	static Vector<PostProcessPass>& PostProcessPasses();
	static void ClearPostProcesses();

	static void SetPostProcessEnabled(U32 passId, bool enabled);
	static void SetPostProcessIntensity(U32 passId, F32 intensity);
	static void SetPostProcessParams(U32 passId, const Vector4& params0, const Vector4& params1 = { 0.0f, 0.0f, 0.0f, 0.0f });

	// Shader @param reflection
	static Vector<ShaderParamDesc> ParseShaderParams(StringView shaderVirtualPath);
	static void RefreshAllShaderReflection();
	static void ResetPostProcessToDefaults(U32 passId);

	// Convenience helper for power/ability shockwave ripples (drives an active Ripple pass or adds one)
	static void TriggerRipple(
		const Vector2& screenUV,
		F32 duration = 0.55f,
		F32 maxRadius = 0.85f,
		F32 strength = 0.035f,
		F32 ringWidth = 0.07f,
		F32 chromaSplit = 0.35f,
		F32 rimGlow = 0.45f
	);

	// Custom DAG Render Graph Passes
	static U32 AddCustomPass(
		StringView name,
		Vector<String> inputs,
		StringView output,
		Function<void(const RenderGraphContext&)> execute,
		bool isProjectScoped = true
	);
	static bool RemoveCustomPass(U32 passId);
	static void SetCustomPassEnabled(U32 passId, bool enabled);
	static void ClearCustomPasses(bool projectScopedOnly = false);

	static void RegisterNamedTarget(StringView name, const RenderTarget* target);
	static const RenderTarget* GetNamedTarget(StringView name);
	static void ClearNamedTargets();

	// Built-in / custom final-stage Scene Transition Overlay
	static void SetTransitionOverlay(const TransitionRenderParams& params);
	static void ClearTransitionOverlay();
	static bool HasActiveTransitionOverlay();

	// Project Config Persistence & Custom Shader Scaffolding
	static bool SaveProjectConfig(StringView virtualPath = "project://config/postprocess.cfg");
	static bool LoadProjectConfig(StringView virtualPath = "project://config/postprocess.cfg");
	static bool CreateCustomShaderTemplate(StringView shaderFileName, String& outVirtualPath);

	// Execution (called by Renderer)
	static const RenderTarget* Execute(
		VkCommandBuffer_T* cmd,
		const RenderTarget& pingA,
		const RenderTarget& pingB,
		U32 albedoTexId,
		U32 normalTexId,
		U32 giTexId,
		U32 frameIndex
	);
	static void BlitToActiveTarget(VkCommandBuffer_T* cmd, const RenderTarget& sourceTarget);

private:
	static Shader passthroughShader;
	static Shader transitionShader;
	static std::unique_ptr<Shader> customTransitionShader;
	static String customTransitionShaderPath;
	static TransitionRenderParams transitionOverlay;
	static Vector<PostProcessPass> postPasses;
	static Vector<CustomRenderPass> customPasses;
	static Hashmap<String, const RenderTarget*> namedTargets;
	static U32 nextPassId;
	static bool graphEnabled;

	STATIC_CLASS(RenderGraph);
};

