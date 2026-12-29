#include "RenderGraph.hpp"

#include "VulkanInclude.hpp"
#include "Renderer.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Profiler.hpp"
#include "Resources/AssetRegistry.hpp"

#include <cstdio>
#include <cstdlib>

Shader RenderGraph::passthroughShader{};
Shader RenderGraph::transitionShader{};
std::unique_ptr<Shader> RenderGraph::customTransitionShader{};
String RenderGraph::customTransitionShaderPath{};
TransitionRenderParams RenderGraph::transitionOverlay{};
Vector<PostProcessPass> RenderGraph::postPasses{};
Vector<CustomRenderPass> RenderGraph::customPasses{};
Hashmap<String, const RenderTarget*> RenderGraph::namedTargets{};
U32 RenderGraph::nextPassId = 1;
bool RenderGraph::graphEnabled = true;

namespace
{
	struct ActiveRippleState
	{
		bool active = false;
		U32 passId = U32_MAX;
		F32 elapsed = 0.0f;
		F32 duration = 0.55f;
		F32 maxRadius = 0.85f;
		Vector2 centerUV{ 0.5f, 0.5f };
		F32 strength = 0.035f;
		F32 ringWidth = 0.07f;
		F32 chromaSplit = 0.35f;
		F32 rimGlow = 0.45f;
	};
	ActiveRippleState activeRipple{};

	String TrimCopy(StringView sv)
	{
		U64 s = 0;
		while (s < sv.Size() && (sv[s] == ' ' || sv[s] == '\t' || sv[s] == '\r' || sv[s] == '\n')) { ++s; }
		U64 e = sv.Size();
		while (e > s && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) { --e; }
		return String(sv.SubString(s, e - s));
	}

	Vector4 ParseVec4(StringView sv)
	{
		Vector4 out{ 0.0f, 0.0f, 0.0f, 0.0f };
		String s(sv);
		const char* ptr = s.CStr();
		for (U32 i = 0; i < 4 && ptr && *ptr; ++i)
		{
			char* endPtr = nullptr;
			out[i] = std::strtof(ptr, &endPtr);
			if (endPtr == ptr) { break; }
			ptr = endPtr;
			while (*ptr == ' ' || *ptr == ',' || *ptr == '\t') { ++ptr; }
		}
		return out;
	}

	String FormatVec4(const Vector4& v)
	{
		char buf[128]{};
		std::snprintf(buf, sizeof(buf), "%.4f, %.4f, %.4f, %.4f", v.x, v.y, v.z, v.w);
		return String(buf);
	}

	Vector<U32> BuildCustomPassOrder(const Vector<CustomRenderPass>& passes)
	{
		const U32 n = static_cast<U32>(passes.Size());
		Vector<U32> order;
		order.Reserve(n);
		if (n == 0) { return order; }

		// Build simple producer -> consumer edges on named outputs/inputs
		Vector<Vector<U32>> adj(n);
		Vector<U32> inDeg(n, 0);

		for (U32 i = 0; i < n; ++i)
		{
			if (passes[i].output.Empty() || passes[i].output == "SceneColor") { continue; }
			for (U32 j = 0; j < n; ++j)
			{
				if (i == j) { continue; }
				for (const String& inp : passes[j].inputs)
				{
					if (inp == passes[i].output)
					{
						adj[i].Push(j);
						++inDeg[j];
						break;
					}
				}
			}
		}

		Vector<U8> visited(n, 0);
		for (U32 step = 0; step < n; ++step)
		{
			U32 pick = U32_MAX;
			for (U32 i = 0; i < n; ++i)
			{
				if (!visited[i] && inDeg[i] == 0)
				{
					pick = i;
					break;
				}
			}
			if (pick == U32_MAX)
			{
				// Fallback to registration order if a cycle exists
				for (U32 i = 0; i < n; ++i)
				{
					if (!visited[i]) { pick = i; break; }
				}
			}
			visited[pick] = 1;
			order.Push(pick);
			for (U32 next : adj[pick])
			{
				if (inDeg[next] > 0) { --inDeg[next]; }
			}
		}

		return order;
	}
}

const RenderTarget* RenderGraphContext::GetTarget(StringView name) const
{
	return RenderGraph::GetNamedTarget(name);
}

bool RenderGraph::Initialize()
{
	Logger::Trace("Initializing RenderGraph / Post-Process System...");
	if (!passthroughShader.Create("engine://shaders/postprocess/passthrough.slang", {}, false))
	{
		Logger::Warn("RenderGraph::Initialize: failed to load passthrough post-process shader.");
		return false;
	}
	if (!transitionShader.Create("engine://shaders/postprocess/scene_transition.slang", {}, false))
	{
		Logger::Warn("RenderGraph::Initialize: failed to load built-in scene_transition shader.");
	}
	return true;
}

void RenderGraph::Shutdown()
{
	Logger::Trace("Shutting Down RenderGraph / Post-Process System...");
	ClearTransitionOverlay();
	customTransitionShader.reset();
	customTransitionShaderPath.Clear();
	ClearPostProcesses();
	ClearCustomPasses(false);
	ClearNamedTargets();
	transitionShader.Destroy();
	passthroughShader.Destroy();
}

void RenderGraph::SetEnabled(bool enabled) { graphEnabled = enabled; }
bool RenderGraph::IsEnabled() { return graphEnabled; }

bool RenderGraph::HasActivePasses()
{
	if (HasActiveTransitionOverlay()) { return true; }
	if (!graphEnabled) { return false; }

	for (const PostProcessPass& pass : postPasses)
	{
		if (pass.enabled && pass.shader && pass.shader->IsValid())
		{
			return true;
		}
	}
	for (const CustomRenderPass& pass : customPasses)
	{
		if (pass.enabled && pass.execute)
		{
			return true;
		}
	}
	return false;
}

U32 RenderGraph::AddPostProcess(
	StringView name,
	StringView shaderVirtualPath,
	F32 intensity,
	const Vector4& params0,
	const Vector4& params1,
	bool enabled)
{
	std::unique_ptr<Shader> sh = std::make_unique<Shader>();
	if (!sh->Create(shaderVirtualPath, {}, false))
	{
		Logger::Error("RenderGraph::AddPostProcess: failed to create shader '", shaderVirtualPath, "'");
		return U32_MAX;
	}

	PostProcessPass pass{};
	pass.id = nextPassId++;
	pass.name = name.Empty() ? Path(shaderVirtualPath).Stem().Str() : String(name);
	pass.shaderPath = String(shaderVirtualPath);
	pass.enabled = enabled;
	pass.intensity = intensity;
	pass.params0 = params0;
	pass.params1 = params1;
	pass.reflectedParams = ParseShaderParams(shaderVirtualPath);
	pass.shader = Move(sh);

	U32 id = pass.id;
	postPasses.Push(Move(pass));
	return id;
}

bool RenderGraph::RemovePostProcess(U32 passId)
{
	for (U64 i = 0; i < postPasses.Size(); ++i)
	{
		if (postPasses[i].id == passId)
		{
			Renderer::Stop();
			if (postPasses[i].shader) { postPasses[i].shader->Destroy(); }
			postPasses.Remove(i);
			return true;
		}
	}
	return false;
}

bool RenderGraph::MovePostProcess(U32 passId, I32 direction)
{
	if (direction == 0 || postPasses.Size() < 2) { return false; }
	for (U64 i = 0; i < postPasses.Size(); ++i)
	{
		if (postPasses[i].id == passId)
		{
			I64 target = static_cast<I64>(i) + (direction < 0 ? -1 : 1);
			if (target < 0 || target >= static_cast<I64>(postPasses.Size())) { return false; }
			PostProcessPass tmp = Move(postPasses[i]);
			postPasses[i] = Move(postPasses[static_cast<U64>(target)]);
			postPasses[static_cast<U64>(target)] = Move(tmp);
			return true;
		}
	}
	return false;
}

PostProcessPass* RenderGraph::GetPostProcess(U32 passId)
{
	for (PostProcessPass& pass : postPasses)
	{
		if (pass.id == passId) { return &pass; }
	}
	return nullptr;
}

PostProcessPass* RenderGraph::FindPostProcessByName(StringView name)
{
	for (PostProcessPass& pass : postPasses)
	{
		if (pass.name.View() == name) { return &pass; }
	}
	return nullptr;
}

void RenderGraph::TriggerRipple(
	const Vector2& screenUV,
	F32 duration,
	F32 maxRadius,
	F32 strength,
	F32 ringWidth,
	F32 chromaSplit,
	F32 rimGlow)
{
	U32 passId = U32_MAX;
	for (PostProcessPass& pass : postPasses)
	{
		if (pass.shaderPath.View() == "engine://shaders/postprocess/ripple.slang" || pass.name.View() == "Ripple")
		{
			passId = pass.id;
			pass.enabled = true;
			break;
		}
	}

	if (passId == U32_MAX)
	{
		passId = AddPostProcess(
			"Ripple",
			"engine://shaders/postprocess/ripple.slang",
			1.0f,
			{ screenUV.x, screenUV.y, 0.001f, ringWidth },
			{ strength, chromaSplit, rimGlow, 0.0f },
			true
		);
		if (passId == U32_MAX) { return; }
	}

	activeRipple.active = true;
	activeRipple.passId = passId;
	activeRipple.elapsed = 0.0f;
	activeRipple.duration = Math::Max(0.05f, duration);
	activeRipple.maxRadius = Math::Max(0.05f, maxRadius);
	activeRipple.centerUV = { Math::Clamp(screenUV.x, 0.0f, 1.0f), Math::Clamp(screenUV.y, 0.0f, 1.0f) };
	activeRipple.strength = strength;
	activeRipple.ringWidth = Math::Max(0.005f, ringWidth);
	activeRipple.chromaSplit = Math::Max(0.0f, chromaSplit);
	activeRipple.rimGlow = Math::Max(0.0f, rimGlow);

	if (PostProcessPass* p = GetPostProcess(passId))
	{
		p->enabled = true;
		p->intensity = 1.0f;
		p->params0 = { activeRipple.centerUV.x, activeRipple.centerUV.y, 0.001f, activeRipple.ringWidth };
		p->params1 = { activeRipple.strength, activeRipple.chromaSplit, activeRipple.rimGlow, 0.0f };
	}
}

Vector<ShaderParamDesc> RenderGraph::ParseShaderParams(StringView shaderVirtualPath)
{
	Vector<ShaderParamDesc> out;
	if (shaderVirtualPath.Empty()) { return out; }

	FileData data = FileIO::ReadFileSync(shaderVirtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return out;
	}

	String text(data.buffer, data.dataSize);
	FileIO::FreeData(data);
	U64 pos = 0;
	while (pos < text.Size())
	{
		U64 nl = text.Find('\n', pos);
		if (nl == U64_MAX) { nl = text.Size(); }
		String line = TrimCopy(text.View().SubString(pos, nl - pos));
		pos = nl + 1;

		if (!line.StartsWith("//")) { continue; }
		String body = TrimCopy(line.View().SubString(2));
		if (!body.StartsWith("@param")) { continue; }
		body = TrimCopy(body.View().SubString(6));
		if (body.Empty()) { continue; }

		// Parse binding token (e.g. intensity, params0.x, params0.xy, params1.xyz)
		U64 sp = 0;
		while (sp < body.Size() && body[sp] != ' ' && body[sp] != '\t') { ++sp; }
		String binding(body.View().SubString(0, sp));
		String rest = TrimCopy(body.View().SubString(sp));

		ShaderParamDesc desc{};
		if (binding == "intensity")
		{
			desc.slot = ShaderParamSlot::Intensity;
			desc.componentStart = 0;
			desc.componentCount = 1;
		}
		else if (binding.StartsWith("params0.") || binding.StartsWith("params1."))
		{
			desc.slot = binding.StartsWith("params0.") ? ShaderParamSlot::Params0 : ShaderParamSlot::Params1;
			StringView swizzle = binding.View().SubString(8);
			if (swizzle.Empty()) { continue; }
			auto CharToComp = [](char ch) -> I32 {
				switch (ch)
				{
				case 'x': case 'r': return 0;
				case 'y': case 'g': return 1;
				case 'z': case 'b': return 2;
				case 'w': case 'a': return 3;
				default: return -1;
				}
			};
			const I32 firstComp = CharToComp(swizzle[0]);
			if (firstComp < 0) { continue; }
			desc.componentStart = static_cast<U8>(firstComp);
			desc.componentCount = static_cast<U8>(Math::Clamp<U64>(swizzle.Size(), 1, 4 - static_cast<U64>(firstComp)));
		}
		else
		{
			continue;
		}

		// Parse quoted label "..."
		if (rest.Empty() || rest[0] != '"') { continue; }
		U64 endQuote = rest.Find('"', 1);
		if (endQuote == U64_MAX) { continue; }
		desc.label = String(rest.View().SubString(1, endQuote - 1));
		rest = TrimCopy(rest.View().SubString(endQuote + 1));

		// Parse type token: float, vec2, color3, bool
		U64 tsp = 0;
		while (tsp < rest.Size() && rest[tsp] != ' ' && rest[tsp] != '\t') { ++tsp; }
		String typeTok(rest.View().SubString(0, tsp));
		String numStr = TrimCopy(rest.View().SubString(tsp));

		if (typeTok == "float")       { desc.type = ShaderParamType::Float;  desc.componentCount = 1; }
		else if (typeTok == "vec2")   { desc.type = ShaderParamType::Vec2;   desc.componentCount = 2; }
		else if (typeTok == "color3") { desc.type = ShaderParamType::Color3; desc.componentCount = 3; }
		else if (typeTok == "bool")   { desc.type = ShaderParamType::Bool;   desc.componentCount = 1; }
		else { continue; }

		if (desc.slot != ShaderParamSlot::Intensity && (desc.componentStart + desc.componentCount) > 4)
		{
			continue;
		}

		// Parse remaining whitespace-separated floats
		Vector<F32> nums;
		const char* ptr = numStr.CStr();
		while (ptr && *ptr)
		{
			while (*ptr == ' ' || *ptr == '\t' || *ptr == ',') { ++ptr; }
			if (!*ptr) { break; }
			char* endPtr = nullptr;
			const F32 v = std::strtof(ptr, &endPtr);
			if (endPtr == ptr) { break; }
			nums.Push(v);
			ptr = endPtr;
		}

		U64 cursor = 0;
		for (U8 c = 0; c < desc.componentCount && cursor < nums.Size(); ++c, ++cursor)
		{
			desc.defaultValue[c] = nums[cursor];
		}

		if (desc.type == ShaderParamType::Color3)
		{
			desc.minValue = 0.0f;
			desc.maxValue = 1.0f;
			desc.step = 0.02f;
			desc.hasRange = true;
		}
		else if (desc.type == ShaderParamType::Bool)
		{
			desc.minValue = 0.0f;
			desc.maxValue = 1.0f;
			desc.step = 1.0f;
			desc.hasRange = true;
		}
		else
		{
			if (cursor + 1 < nums.Size())
			{
				desc.minValue = nums[cursor];
				desc.maxValue = nums[cursor + 1];
				desc.hasRange = (desc.maxValue > desc.minValue);
				cursor += 2;
			}
			if (cursor < nums.Size() && nums[cursor] > 0.0f)
			{
				desc.step = nums[cursor];
			}
		}

		out.Push(Move(desc));
	}

	return out;
}

void RenderGraph::RefreshAllShaderReflection()
{
	for (PostProcessPass& pass : postPasses)
	{
		pass.reflectedParams = ParseShaderParams(pass.shaderPath.View());
	}
}

void RenderGraph::ResetPostProcessToDefaults(U32 passId)
{
	PostProcessPass* pass = GetPostProcess(passId);
	if (!pass) { return; }
	for (const ShaderParamDesc& p : pass->reflectedParams)
	{
		if (p.slot == ShaderParamSlot::Intensity)
		{
			pass->intensity = p.defaultValue.x;
		}
		else
		{
			Vector4& dst = (p.slot == ShaderParamSlot::Params0) ? pass->params0 : pass->params1;
			for (U8 c = 0; c < p.componentCount; ++c)
			{
				dst[p.componentStart + c] = p.defaultValue[c];
			}
		}
	}
}

Vector<PostProcessPass>& RenderGraph::PostProcessPasses()
{
	return postPasses;
}

void RenderGraph::ClearPostProcesses()
{
	if (!postPasses.Empty())
	{
		Renderer::Stop();
		for (PostProcessPass& pass : postPasses)
		{
			if (pass.shader) { pass.shader->Destroy(); }
		}
		postPasses.Clear();
	}
}

void RenderGraph::SetPostProcessEnabled(U32 passId, bool enabled)
{
	if (PostProcessPass* p = GetPostProcess(passId)) { p->enabled = enabled; }
}

void RenderGraph::SetPostProcessIntensity(U32 passId, F32 intensity)
{
	if (PostProcessPass* p = GetPostProcess(passId)) { p->intensity = intensity; }
}

void RenderGraph::SetPostProcessParams(U32 passId, const Vector4& params0, const Vector4& params1)
{
	if (PostProcessPass* p = GetPostProcess(passId))
	{
		p->params0 = params0;
		p->params1 = params1;
	}
}

U32 RenderGraph::AddCustomPass(
	StringView name,
	Vector<String> inputs,
	StringView output,
	Function<void(const RenderGraphContext&)> execute,
	bool isProjectScoped)
{
	CustomRenderPass pass{};
	pass.id = nextPassId++;
	pass.name = String(name);
	pass.inputs = Move(inputs);
	pass.output = String(output);
	pass.enabled = true;
	pass.isProjectScoped = isProjectScoped;
	pass.execute = Move(execute);

	U32 id = pass.id;
	customPasses.Push(Move(pass));
	return id;
}

bool RenderGraph::RemoveCustomPass(U32 passId)
{
	for (U64 i = 0; i < customPasses.Size(); ++i)
	{
		if (customPasses[i].id == passId)
		{
			customPasses.Remove(i);
			return true;
		}
	}
	return false;
}

void RenderGraph::SetCustomPassEnabled(U32 passId, bool enabled)
{
	for (CustomRenderPass& pass : customPasses)
	{
		if (pass.id == passId) { pass.enabled = enabled; return; }
	}
}

void RenderGraph::ClearCustomPasses(bool projectScopedOnly)
{
	if (!projectScopedOnly)
	{
		customPasses.Clear();
		return;
	}
	for (I64 i = static_cast<I64>(customPasses.Size()) - 1; i >= 0; --i)
	{
		if (customPasses[static_cast<U64>(i)].isProjectScoped)
		{
			customPasses.Remove(static_cast<U64>(i));
		}
	}
}

void RenderGraph::RegisterNamedTarget(StringView name, const RenderTarget* target)
{
	namedTargets[String(name)] = target;
}

const RenderTarget* RenderGraph::GetNamedTarget(StringView name)
{
	if (const RenderTarget** ptr = namedTargets.Get(String(name)))
	{
		return *ptr;
	}
	return nullptr;
}

void RenderGraph::ClearNamedTargets()
{
	namedTargets.Clear();
}

void RenderGraph::SetTransitionOverlay(const TransitionRenderParams& params)
{
	transitionOverlay = params;
	if (params.active && !params.customShaderPath.Empty() && params.customShaderPath != customTransitionShaderPath)
	{
		std::unique_ptr<Shader> sh = std::make_unique<Shader>();
		if (sh->Create(params.customShaderPath, {}, false))
		{
			customTransitionShader = Move(sh);
			customTransitionShaderPath = params.customShaderPath;
		}
		else
		{
			Logger::Warn("RenderGraph::SetTransitionOverlay: failed to compile custom transition shader '", params.customShaderPath, "', falling back to built-in.");
			customTransitionShader.reset();
			customTransitionShaderPath.Clear();
		}
	}
}

void RenderGraph::ClearTransitionOverlay()
{
	transitionOverlay = {};
}

bool RenderGraph::HasActiveTransitionOverlay()
{
	if (!transitionOverlay.active || transitionOverlay.type == 0) { return false; }
	if (customTransitionShader && customTransitionShader->IsValid()) { return true; }
	return transitionShader.IsValid();
}

bool RenderGraph::SaveProjectConfig(StringView virtualPath)
{
	Path resolved = FileIO::ResolvePath(virtualPath);
	if (resolved.Empty()) { return false; }
	if (resolved.HasParentPath()) { FileSystem::CreateDirectories(resolved.ParentPath()); }

	String out;
	out += "# Nihility Post-Process Stack\n";
	out += String(FORMAT, "enabled = ", graphEnabled ? 1 : 0, "\n\n");

	for (const PostProcessPass& pass : postPasses)
	{
		out += "[Pass]\n";
		out += "name = " + pass.name + "\n";
		out += "shader = " + pass.shaderPath + "\n";
		out += String(FORMAT, "enabled = ", pass.enabled ? 1 : 0, "\n");
		out += String(FORMAT, "intensity = ", pass.intensity, "\n");
		out += "params0 = " + FormatVec4(pass.params0) + "\n";
		out += "params1 = " + FormatVec4(pass.params1) + "\n\n";
	}

	return FileIO::WriteFileSync(virtualPath, out.Data(), out.Size());
}

bool RenderGraph::LoadProjectConfig(StringView virtualPath)
{
	ClearPostProcesses();

	Path resolved = FileIO::ResolvePath(virtualPath);
	if (resolved.Empty() || !FileSystem::IsFile(resolved)) { return false; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		return false;
	}

	String text(data.buffer, data.dataSize);
	FileIO::FreeData(data);

	bool inPass = false;
	String curName;
	String curShader;
	bool curEnabled = true;
	F32 curIntensity = 1.0f;
	Vector4 curP0{ 0.0f };
	Vector4 curP1{ 0.0f };

	auto FlushPass = [&]()
	{
		if (inPass && !curShader.Empty())
		{
			AddPostProcess(curName, curShader, curIntensity, curP0, curP1, curEnabled);
		}
		curName.Clear();
		curShader.Clear();
		curEnabled = true;
		curIntensity = 1.0f;
		curP0 = { 0.0f, 0.0f, 0.0f, 0.0f };
		curP1 = { 0.0f, 0.0f, 0.0f, 0.0f };
	};

	U64 pos = 0;
	while (pos < text.Length())
	{
		U64 nl = text.Find('\n', pos);
		if (nl == U64_MAX) { nl = text.Length(); }
		String line = TrimCopy(StringView(text.Data() + pos, nl - pos));
		pos = nl + 1;

		if (line.Empty() || line[0] == '#') { continue; }
		if (line == "[Pass]")
		{
			FlushPass();
			inPass = true;
			continue;
		}

		U64 eq = line.Find('=');
		if (eq == U64_MAX) { continue; }
		String key = TrimCopy(StringView(line.Data(), eq));
		String val = TrimCopy(StringView(line.Data() + eq + 1, line.Length() - eq - 1));

		if (!inPass)
		{
			if (key == "enabled") { graphEnabled = (std::atoi(val.CStr()) != 0); }
		}
		else
		{
			switch (Hash(key))
			{
			case "name"_Hash:      { curName = val; } break;
			case "shader"_Hash:    { curShader = val; } break;
			case "enabled"_Hash:   { curEnabled = (std::atoi(val.CStr()) != 0); } break;
			case "intensity"_Hash: { curIntensity = static_cast<F32>(std::atof(val.CStr())); } break;
			case "params0"_Hash:   { curP0 = ParseVec4(val.View()); } break;
			case "params1"_Hash:   { curP1 = ParseVec4(val.View()); } break;
			default: break;
			}
		}
	}
	FlushPass();

	return true;
}

bool RenderGraph::CreateCustomShaderTemplate(StringView shaderFileName, String& outVirtualPath)
{
	String cleanName(shaderFileName);
	if (cleanName.Empty()) { cleanName = "custom_post"; }
	if (!cleanName.EndsWith(".slang")) { cleanName += ".slang"; }

	outVirtualPath = "assets://shaders/" + cleanName;
	Path resolved = FileIO::ResolvePath(outVirtualPath);
	if (resolved.Empty()) { return false; }

	if (resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	if (!FileSystem::IsFile(resolved))
	{
		const char* tmpl =
			"#include \"PostProcess.h\"\n\n"
			"// Custom Post-Process Shader (auto hot-reloads on save!)\n"
			"// Declare @param annotations to generate named controls in the Editor:\n"
			"// @param intensity   \"Strength\"  float  1.0  0.0  1.0  0.05\n"
			"// @param params0.xyz \"Tint\"      color3 1.0  1.0  1.0\n"
			"// @param params0.w   \"Contrast\"  float  1.0  0.2  2.5  0.05\n"
			"[shader(\"fragment\")]\n"
			"float4 fsMain(PPVSOutput input) : SV_Target\n"
			"{\n"
			"\tfloat4 col = SampleScene(input.uv);\n"
			"\tfloat3 tint = (dot(pc.params0.xyz, pc.params0.xyz) > 0.001f) ? pc.params0.xyz : float3(1.0f, 1.0f, 1.0f);\n"
			"\tfloat contrast = (pc.params0.w > 0.001f) ? pc.params0.w : 1.0f;\n"
			"\tfloat3 effect = saturate((col.rgb * tint - 0.5f) * contrast + 0.5f);\n"
			"\treturn float4(lerp(col.rgb, effect, saturate(pc.intensity)), col.a);\n"
			"}\n";

		if (!FileIO::WriteFileSync(outVirtualPath, tmpl, std::strlen(tmpl)))
		{
			return false;
		}
		AssetRegistry::RegisterFile(outVirtualPath);
	}

	return true;
}

const RenderTarget* RenderGraph::Execute(
	VkCommandBuffer_T* cmd,
	const RenderTarget& pingA,
	const RenderTarget& pingB,
	U32 albedoTexId,
	U32 normalTexId,
	U32 giTexId,
	U32 frameIndex)
{
	const RenderTarget* src = &pingA;
	const RenderTarget* dst = &pingB;

	const F32 w = static_cast<F32>(pingA.Width());
	const F32 h = static_cast<F32>(pingA.Height());
	const Vector2 res{ w, h };
	const Vector2 invRes{ (w > 0.0f) ? (1.0f / w) : 0.0f, (h > 0.0f) ? (1.0f / h) : 0.0f };
	const F32 nowTime = static_cast<F32>(Time::AbsoluteTime());
	const F32 dt = static_cast<F32>(Time::DeltaTime());

	// Execute custom DAG passes first
	if (graphEnabled && !customPasses.Empty())
	{
		Vector<U32> order = BuildCustomPassOrder(customPasses);
		for (U32 idx : order)
		{
			const CustomRenderPass& pass = customPasses[idx];
			if (!pass.enabled || !pass.execute) { continue; }

			RegisterNamedTarget("SceneColor", src);

			RenderGraphContext ctx{};
			ctx.commandBuffer = cmd;
			ctx.frameIndex = frameIndex;
			ctx.inputTextureId = src->Id();
			ctx.albedoTextureId = albedoTexId;
			ctx.normalTextureId = normalTexId;
			ctx.giTextureId = giTexId;
			ctx.inputTarget = src;
			ctx.outputTarget = dst;
			ctx.resolution = res;
			ctx.time = nowTime;
			ctx.deltaTime = dt;

			{
				NH_PROFILE_GPU_SCOPE_AUTO(cmd, Profiler::InternName(pass.name.View()));
				pass.execute(ctx);
			}

			if (pass.output.Empty() || pass.output == "SceneColor")
			{
				const RenderTarget* tmp = src;
				src = dst;
				dst = tmp;
			}
		}
	}

	// Advance any active scripted shockwave ripple
	if (activeRipple.active)
	{
		if (PostProcessPass* rp = GetPostProcess(activeRipple.passId))
		{
			activeRipple.elapsed += dt;
			const F32 t = Math::Clamp(activeRipple.elapsed / activeRipple.duration, 0.0f, 1.0f);
			if (t >= 1.0f)
			{
				rp->params0.z = 0.0f;
				rp->intensity = 0.0f;
				activeRipple.active = false;
			}
			else
			{
				const F32 fadeT = Math::Clamp((t - 0.65f) / 0.35f, 0.0f, 1.0f);
				const F32 fade = 1.0f - (fadeT * fadeT * (3.0f - 2.0f * fadeT));
				rp->intensity = fade;
				rp->params0 = { activeRipple.centerUV.x, activeRipple.centerUV.y, Math::Max(0.001f, t * activeRipple.maxRadius), activeRipple.ringWidth };
				rp->params1 = { activeRipple.strength, activeRipple.chromaSplit, activeRipple.rimGlow, 0.0f };
			}
		}
		else
		{
			activeRipple.active = false;
		}
	}

	// Execute declarative post-process stack
	VkDescriptorSet bindlessSet = Renderer::GlobalBindlessSet();

	if (graphEnabled)
	{
		for (const PostProcessPass& pass : postPasses)
		{
			if (!pass.enabled || !pass.shader || !pass.shader->IsValid()) { continue; }

			{
				NH_PROFILE_GPU_SCOPE_AUTO(cmd, Profiler::InternName(pass.name.View()));
				dst->StartRender(cmd, { 0.0f, 0.0f, 0.0f, 1.0f });

				vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass.shader->Pipeline());
				vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pass.shader->PipelineLayout(), 0, 1, &bindlessSet, 0, nullptr);

				PostProcessPushConstants push{};
				push.inputTextureId = src->Id();
				push.albedoTextureId = albedoTexId;
				push.normalTextureId = normalTexId;
				push.giTextureId = giTexId;
				push.resolution = res;
				push.invResolution = invRes;
				push.time = nowTime;
				push.deltaTime = dt;
				push.intensity = pass.intensity;
				push.params0 = pass.params0;
				push.params1 = pass.params1;

				vkCmdPushConstants(cmd, pass.shader->PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);
				vkCmdDraw(cmd, 3, 1, 0, 0);

				dst->EndRender(cmd);
			}

			const RenderTarget* tmp = src;
			src = dst;
			dst = tmp;
		}
	}

	// Execute Scene Transition Overlay as the final pass
	if (HasActiveTransitionOverlay())
	{
		const Shader* activeTrShader = (!transitionOverlay.customShaderPath.Empty() && customTransitionShader && customTransitionShader->IsValid())
			? customTransitionShader.get()
			: &transitionShader;

		if (activeTrShader && activeTrShader->IsValid())
		{
			NH_PROFILE_GPU_SCOPE(cmd, "Scene Transition", ProfilerColors::Amethyst);
			dst->StartRender(cmd, { 0.0f, 0.0f, 0.0f, 1.0f });

			vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, activeTrShader->Pipeline());
			vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, activeTrShader->PipelineLayout(), 0, 1, &bindlessSet, 0, nullptr);

			const F32 signedScale = Math::Max(1.0f, transitionOverlay.scale) * (transitionOverlay.fadingIn ? -1.0f : 1.0f);

			PostProcessPushConstants push{};
			push.inputTextureId = src->Id();
			push.albedoTextureId = albedoTexId;
			push.normalTextureId = normalTexId;
			push.giTextureId = giTexId;
			push.resolution = res;
			push.invResolution = invRes;
			push.time = nowTime;
			push.deltaTime = dt;
			push.intensity = Math::Clamp(transitionOverlay.progress, 0.0f, 1.0f);
			push.params0 = { transitionOverlay.color.x, transitionOverlay.color.y, transitionOverlay.color.z, static_cast<F32>(transitionOverlay.type) };
			push.params1 = { transitionOverlay.focalUV.x, transitionOverlay.focalUV.y, transitionOverlay.softness, signedScale };

			vkCmdPushConstants(cmd, activeTrShader->PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);
			vkCmdDraw(cmd, 3, 1, 0, 0);

			dst->EndRender(cmd);

			const RenderTarget* tmp = src;
			src = dst;
			dst = tmp;
		}
	}

	return src;
}

void RenderGraph::BlitToActiveTarget(VkCommandBuffer_T* cmd, const RenderTarget& sourceTarget)
{
	if (!passthroughShader.IsValid()) { return; }

	VkDescriptorSet bindlessSet = Renderer::GlobalBindlessSet();
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, passthroughShader.Pipeline());
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, passthroughShader.PipelineLayout(), 0, 1, &bindlessSet, 0, nullptr);

	const F32 w = static_cast<F32>(sourceTarget.Width());
	const F32 h = static_cast<F32>(sourceTarget.Height());

	PostProcessPushConstants push{};
	push.inputTextureId = sourceTarget.Id();
	push.resolution = { w, h };
	push.invResolution = { (w > 0.0f) ? (1.0f / w) : 0.0f, (h > 0.0f) ? (1.0f / h) : 0.0f };
	push.intensity = 1.0f;

	vkCmdPushConstants(cmd, passthroughShader.PipelineLayout(), VK_SHADER_STAGE_ALL, 0, sizeof(push), &push);
	vkCmdDraw(cmd, 3, 1, 0, 0);
}

