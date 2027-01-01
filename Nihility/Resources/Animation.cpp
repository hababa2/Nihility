#include "Animation.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/Time.hpp"
#include "Core/Events.hpp"
#include "Components/Registry.hpp"
#include "Physics/Physics.hpp"
#include "Platform/Audio.hpp"
#include "Rendering/Renderer.hpp"
#include "Rendering/Particles.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Prefab.hpp"
#include "Resources/Scene.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"


#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>

Hashmap<AssetId, std::shared_ptr<AnimationController>> AnimationManager::controllers{};

AnimationSystem::EventCallback AnimationSystem::eventCallback{};
Vector<AnimationSystem::ActiveParticle> AnimationSystem::activeParticles{};

static Vector4 ReadFieldAsVec4(const void* compPtr, const FieldDesc& field)
{
	const U8* ptr = static_cast<const U8*>(compPtr) + field.offset;
	switch (field.type)
	{
	case FieldType::Bool:   return { (*reinterpret_cast<const bool*>(ptr)) ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f };
	case FieldType::I32:    return { static_cast<F32>(*reinterpret_cast<const I32*>(ptr)), 0.0f, 0.0f, 0.0f };
	case FieldType::U32:    return { static_cast<F32>(*reinterpret_cast<const U32*>(ptr)), 0.0f, 0.0f, 0.0f };
	case FieldType::F32:    return { *reinterpret_cast<const F32*>(ptr), 0.0f, 0.0f, 0.0f };
	case FieldType::Vec2:
	{
		const Vector2& v = *reinterpret_cast<const Vector2*>(ptr);
		return { v.x, v.y, 0.0f, 0.0f };
	}
	case FieldType::Vec3:
	case FieldType::Color3:
	{
		const Vector3& v = *reinterpret_cast<const Vector3*>(ptr);
		return { v.x, v.y, v.z, 0.0f };
	}
	case FieldType::Vec4:
	case FieldType::Color4:
		return *reinterpret_cast<const Vector4*>(ptr);
	default:
		return Vector4(0.0f);
	}
}

static void WriteVec4ToField(void* compPtr, const FieldDesc& field, const Vector4& v, const String& strVal)
{
	U8* ptr = static_cast<U8*>(compPtr) + field.offset;
	if (GetFieldTypeTraits(field.type).isAsset)
	{
		if (!strVal.Empty()) { *reinterpret_cast<AssetId*>(ptr) = HashAssetKey(strVal.View()); }
		return;
	}
	switch (field.type)
	{
	case FieldType::Bool:
		*reinterpret_cast<bool*>(ptr) = (v.x >= 0.5f);
		break;
	case FieldType::I32:
		*reinterpret_cast<I32*>(ptr) = static_cast<I32>(std::round(v.x));
		break;
	case FieldType::U32:
		*reinterpret_cast<U32*>(ptr) = static_cast<U32>(Math::Max(0.0f, std::round(v.x)));
		break;
	case FieldType::F32:
		*reinterpret_cast<F32*>(ptr) = v.x;
		break;
	case FieldType::Vec2:
		*reinterpret_cast<Vector2*>(ptr) = { v.x, v.y };
		break;
	case FieldType::Vec3:
	case FieldType::Color3:
		*reinterpret_cast<Vector3*>(ptr) = { v.x, v.y, v.z };
		break;
	case FieldType::Vec4:
	case FieldType::Color4:
		*reinterpret_cast<Vector4*>(ptr) = v;
		break;
	case FieldType::String:
		if (!strVal.Empty()) { *reinterpret_cast<String*>(ptr) = strVal; }
		break;
	default:
		break;
	}
}

static F32 ComputeEntityNoiseSeed(U32 entityId, Vector2 pos)
{
	const I32 qx = static_cast<I32>(Math::Round(pos.x * 13.0f));
	const I32 qy = static_cast<I32>(Math::Round(pos.y * 17.0f));
	const U64 h = Hashing::Spatial3D(static_cast<I32>(entityId), qx, qy);
	return static_cast<F32>(h & 0x000FFFFFULL) * 0.0137f;
}

static Vector4 EvaluateTrackNoise(const AnimationPropertyTrack& track, FieldType fieldType, F32 elapsedTime, F32 entitySeed, U32 trackIndex)
{
	if (track.noiseAmplitude <= 1e-6f) { return Vector4(0.0f); }
	const F32 t = elapsedTime * Math::Max(0.01f, track.noiseFrequency) + entitySeed + static_cast<F32>(trackIndex) * 37.13f;
	const F32 amp = track.noiseAmplitude;

	switch (fieldType)
	{
	case FieldType::Vec2:
		return {
			AnimationPropertyTrack::SampleNoise1D(t) * amp,
			AnimationPropertyTrack::SampleNoise1D(t + 19.73f) * amp,
			0.0f, 0.0f
		};
	case FieldType::Vec3:
		return {
			AnimationPropertyTrack::SampleNoise1D(t) * amp,
			AnimationPropertyTrack::SampleNoise1D(t + 19.73f) * amp,
			AnimationPropertyTrack::SampleNoise1D(t + 53.41f) * amp,
			0.0f
		};
	case FieldType::Vec4:
		return {
			AnimationPropertyTrack::SampleNoise1D(t) * amp,
			AnimationPropertyTrack::SampleNoise1D(t + 19.73f) * amp,
			AnimationPropertyTrack::SampleNoise1D(t + 53.41f) * amp,
			AnimationPropertyTrack::SampleNoise1D(t + 91.17f) * amp
		};
	case FieldType::Color3:
	case FieldType::Color4:
	{
		const F32 n = AnimationPropertyTrack::SampleNoise1D(t) * amp;
		return { n, n, n, 0.0f };
	}
	default:
		return { AnimationPropertyTrack::SampleNoise1D(t) * amp, 0.0f, 0.0f, 0.0f };
	}
}

F32 AnimationPropertyTrack::SampleNoise1D(F32 x)
{
	return Math::Clamp(Noise::FBM(x, 2u, 2.13f, 0.40f), -1.0f, 1.0f);
}

void AnimationPropertyTrack::SortKeyframes()
{
	if (keyframes.Size() <= 1) { return; }
	std::sort(keyframes.begin(), keyframes.end(), [](const AnimationPropertyKeyframe& a, const AnimationPropertyKeyframe& b) {
		return a.time < b.time;
	});
}

Vector4 AnimationPropertyTrack::Evaluate(F32 normalizedTime, bool loop, String* outString) const
{
	if (keyframes.Empty())
	{
		if (outString) { outString->Clear(); }
		return Vector4(0.0f);
	}
	if (keyframes.Size() == 1)
	{
		if (outString) { *outString = keyframes[0].stringValue; }
		return keyframes[0].value;
	}

	const F32 t = Math::Clamp(normalizedTime, 0.0f, 1.0f);

	auto Interp = [&](const AnimationPropertyKeyframe& a, const AnimationPropertyKeyframe& b, F32 alpha) -> Vector4
	{
		if (outString) { *outString = a.stringValue; }
		if (curveMode == AnimCurveMode::Step) { return a.value; }
		F32 u = Math::Clamp(alpha, 0.0f, 1.0f);
		if (curveMode == AnimCurveMode::Smooth) { u = u * u * (3.0f - 2.0f * u); }
		return Math::Mix(a.value, b.value, u);
	};

	const AnimationPropertyKeyframe& first = keyframes.Front();
	const AnimationPropertyKeyframe& last = keyframes.Back();

	if (t < first.time)
	{
		if (loop && last.time < 0.9999f)
		{
			const F32 span = (1.0f - last.time) + first.time;
			const F32 alpha = (span > 1e-5f) ? ((1.0f - last.time + t) / span) : 0.0f;
			return Interp(last, first, alpha);
		}
		if (outString) { *outString = first.stringValue; }
		return first.value;
	}

	if (t >= last.time)
	{
		if (loop && last.time < 0.9999f)
		{
			const F32 span = (1.0f - last.time) + first.time;
			const F32 alpha = (span > 1e-5f) ? ((t - last.time) / span) : 0.0f;
			return Interp(last, first, alpha);
		}
		if (outString) { *outString = last.stringValue; }
		return last.value;
	}

	for (U64 i = 0; i + 1 < keyframes.Size(); ++i)
	{
		const AnimationPropertyKeyframe& k0 = keyframes[i];
		const AnimationPropertyKeyframe& k1 = keyframes[i + 1];
		if (t >= k0.time && t <= k1.time)
		{
			const F32 span = k1.time - k0.time;
			const F32 alpha = (span > 1e-5f) ? ((t - k0.time) / span) : 0.0f;
			return Interp(k0, k1, alpha);
		}
	}

	if (outString) { *outString = last.stringValue; }
	return last.value;
}

void AnimationClip::RecomputeGridFromTexture()
{
	if (textureId == InvalidAssetId && !textureKey.Empty())
	{
		textureId = HashAssetKey(textureKey.View());
	}
	if (textureId == InvalidAssetId)
	{
		columns = Math::Max(1u, columns);
		rows = Math::Max(1u, rows);
		return;
	}

	std::shared_ptr<Texture> tex = Resources::Load<Texture>(textureId);
	if (!tex || tex->Width() == 0 || tex->Height() == 0) { return; }

	const U32 fw = Math::Max(1u, frameWidth);
	const U32 fh = Math::Max(1u, frameHeight);
	const U32 availW = (tex->Width() > margin * 2u) ? (tex->Width() - margin * 2u) : tex->Width();
	const U32 availH = (tex->Height() > margin * 2u) ? (tex->Height() - margin * 2u) : tex->Height();

	columns = Math::Max(1u, (availW + spacing) / (fw + spacing));
	rows = Math::Max(1u, (availH + spacing) / (fh + spacing));
}

void AnimationClip::GetCellUV(U16 tileIndex, Vector2& outUvMin, Vector2& outUvMax) const
{
	const U32 cols = Math::Max(1u, columns);
	const U32 rws = Math::Max(1u, rows);
	const U32 col = tileIndex % cols;
	const U32 row = Math::Min(tileIndex / cols, rws - 1u);

	std::shared_ptr<Texture> tex = (textureId != InvalidAssetId) ? Resources::Get<Texture>(textureId) : nullptr;
	if (tex && tex->Width() > 0 && tex->Height() > 0)
	{
		const F32 tw = static_cast<F32>(tex->Width());
		const F32 th = static_cast<F32>(tex->Height());
		const F32 px0 = static_cast<F32>(margin + col * (frameWidth + spacing));
		const F32 py0 = static_cast<F32>(margin + row * (frameHeight + spacing));
		const F32 px1 = px0 + static_cast<F32>(frameWidth);
		const F32 py1 = py0 + static_cast<F32>(frameHeight);
		const F32 epsX = 0.05f / tw;
		const F32 epsY = 0.05f / th;
		outUvMin = { Math::Clamp(px0 / tw + epsX, 0.0f, 1.0f), Math::Clamp(py0 / th + epsY, 0.0f, 1.0f) };
		outUvMax = { Math::Clamp(px1 / tw - epsX, 0.0f, 1.0f), Math::Clamp(py1 / th - epsY, 0.0f, 1.0f) };
	}
	else
	{
		outUvMin = { static_cast<F32>(col) / static_cast<F32>(cols), static_cast<F32>(row) / static_cast<F32>(rws) };
		outUvMax = { static_cast<F32>(col + 1u) / static_cast<F32>(cols), static_cast<F32>(row + 1u) / static_cast<F32>(rws) };
	}
}

F32 AnimationClip::FrameDuration(U32 frameIdx) const
{
	const F32 base = 1.0f / Math::Max(0.1f, fps);
	if (frameIdx < frames.Size())
	{
		return base * Math::Max(0.05f, frames[frameIdx].durationScale);
	}
	return base;
}

F32 AnimationClip::FrameStartNormalized(U32 frameIdx) const
{
	if (frames.Empty() || frameIdx == 0) { return 0.0f; }
	const F32 total = TotalDuration();
	F32 acc = 0.0f;
	const U32 limit = Math::Min(frameIdx, static_cast<U32>(frames.Size()));
	for (U32 i = 0; i < limit; ++i)
	{
		acc += FrameDuration(i);
	}
	return Math::Clamp(acc / total, 0.0f, 1.0f);
}

F32 AnimationClip::TotalDuration() const
{
	if (frames.Empty()) { return 1.0f / Math::Max(0.1f, fps); }
	F32 total = 0.0f;
	for (U32 i = 0; i < static_cast<U32>(frames.Size()); ++i)
	{
		total += FrameDuration(i);
	}
	return Math::Max(0.001f, total);
}

AnimationClip* AnimationController::FindClip(StringView clipName)
{
	for (AnimationClip& c : clips) { if (c.name == clipName) { return &c; } }
	return nullptr;
}

const AnimationClip* AnimationController::FindClip(StringView clipName) const
{
	for (const AnimationClip& c : clips) { if (c.name == clipName) { return &c; } }
	return nullptr;
}

AnimState* AnimationController::FindState(StringView stateName)
{
	for (AnimState& s : states) { if (s.name == stateName) { return &s; } }
	return nullptr;
}

const AnimState* AnimationController::FindState(StringView stateName) const
{
	for (const AnimState& s : states) { if (s.name == stateName) { return &s; } }
	return nullptr;
}

AnimParameterDef* AnimationController::FindParameter(StringView paramName)
{
	for (AnimParameterDef& p : parameters) { if (p.name == paramName) { return &p; } }
	return nullptr;
}

const AnimParameterDef* AnimationController::FindParameter(StringView paramName) const
{
	for (const AnimParameterDef& p : parameters) { if (p.name == paramName) { return &p; } }
	return nullptr;
}

void AnimationController::ResolveAssetIds()
{
	for (AnimationClip& clip : clips)
	{
		if (!clip.textureKey.Empty())
		{
			clip.textureId = HashAssetKey(clip.textureKey.View());
			if (AssetRegistry::Exists(clip.textureId))
			{
				Resources::Load<Texture>(clip.textureId);
			}
		}
		if (!clip.normalTextureKey.Empty())
		{
			clip.normalTextureId = HashAssetKey(clip.normalTextureKey.View());
			if (AssetRegistry::Exists(clip.normalTextureId))
			{
				Resources::Load<Texture>(clip.normalTextureId);
			}
		}
		for (AnimationEventDef& ev : clip.events)
		{
			if (!ev.assetKey.Empty())
			{
				ev.assetId = HashAssetKey(ev.assetKey.View());
				if (ev.type == AnimationEventType::PlaySound && AssetRegistry::Exists(ev.assetId))
				{
					Resources::Load<AudioClip>(ev.assetId);
				}
			}
		}
	}
}

void SpriteAnimator::SetBool(StringView name, bool value)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Bool;
	p.boolVal = value;
}

void SpriteAnimator::SetFloat(StringView name, F32 value)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Float;
	p.floatVal = value;
}

void SpriteAnimator::SetInt(StringView name, I32 value)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Int;
	p.intVal = value;
}

void SpriteAnimator::SetTrigger(StringView name)
{
	AnimParamValue& p = params[String(name)];
	p.type = AnimParamType::Trigger;
	p.boolVal = true;
}

void SpriteAnimator::ResetTrigger(StringView name)
{
	if (AnimParamValue* p = params.Get(String(name)))
	{
		p->boolVal = false;
	}
}

bool SpriteAnimator::GetBool(StringView name, bool fallback) const
{
	if (const AnimParamValue* p = params.Get(String(name))) { return p->boolVal; }
	return fallback;
}

F32 SpriteAnimator::GetFloat(StringView name, F32 fallback) const
{
	if (const AnimParamValue* p = params.Get(String(name))) { return p->floatVal; }
	return fallback;
}

I32 SpriteAnimator::GetInt(StringView name, I32 fallback) const
{
	if (const AnimParamValue* p = params.Get(String(name))) { return p->intVal; }
	return fallback;
}

void SpriteAnimator::PlayState(StringView stateName, bool forceRestart)
{
	if (!forceRestart && currentState == stateName) { return; }
	currentState = String(stateName);
	currentFrameCursor = 0;
	frameTimer = 0.0f;
	elapsedStateTime = 0.0f;
	clipFinished = false;
	initialized = true;
}

void SpriteAnimator::ResetRuntime()
{
	currentState.Clear();
	currentFrameCursor = 0;
	frameTimer = 0.0f;
	elapsedStateTime = 0.0f;
	noiseSeed = 0.0f;
	clipFinished = false;
	initialized = false;
	facingRight = defaultFacingRight;
	boundControllerId = InvalidAssetId;
	params.Clear();
	propertyBaseValues.Clear();
}

void SpriteAnimator::Serialize(DataWriter& writer) const
{
	writer.Write(controllerId);
	writer.Write(initialState);
	writer.Write(playbackSpeed);
	writer.Write(playing);
	writer.Write(autoDriveFromPhysics);
	writer.Write(defaultFacingRight);
	writer.Write(randomizeStartTime);
}

void SpriteAnimator::Deserialize(DataReader& reader)
{
	reader.Read(controllerId);
	reader.Read(initialState);
	reader.Read(playbackSpeed);
	reader.Read(playing);
	reader.Read(autoDriveFromPhysics);
	defaultFacingRight = true;
	randomizeStartTime = false;
	if (reader.Position() + sizeof(bool) <= static_cast<U64>(reader.Size()))
	{
		reader.Read(defaultFacingRight);
	}
	if (reader.Position() + sizeof(bool) <= static_cast<U64>(reader.Size()))
	{
		reader.Read(randomizeStartTime);
	}
	ResetRuntime();
}

std::shared_ptr<AnimationController> AnimationManager::Get(AssetId controllerId)
{
	if (controllerId == InvalidAssetId) { return nullptr; }
	if (std::shared_ptr<AnimationController>* found = controllers.Get(controllerId)) { return *found; }
	return nullptr;
}

std::shared_ptr<AnimationController> AnimationManager::Load(AssetId controllerId)
{
	if (controllerId == InvalidAssetId) { return nullptr; }
	if (std::shared_ptr<AnimationController> cached = Get(controllerId)) { return cached; }

	String virtualPath = AssetRegistry::GetVirtualPath(controllerId);
	if (virtualPath.Empty())
	{
		Logger::Error("AnimationManager::Load: AssetId 0x{:08X} not found in AssetRegistry.", controllerId);
		return nullptr;
	}
	return Load(virtualPath);
}

std::shared_ptr<AnimationController> AnimationManager::Load(StringView virtualPath)
{
	if (virtualPath.Empty()) { return nullptr; }

	String key = AssetRegistry::CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);
	if (std::shared_ptr<AnimationController> cached = Get(id)) { return cached; }

	FileData data = FileIO::ReadFileSync(virtualPath);
	if (!data.buffer || data.dataSize == 0)
	{
		Logger::Error("AnimationManager::Load: failed to read '{}'", virtualPath);
		FileIO::FreeData(data);
		return nullptr;
	}

	std::shared_ptr<AnimationController> ctrl = std::make_shared<AnimationController>();
	bool ok = IsBinaryFormat(data.buffer, data.dataSize)
		? DeserializeFromBinary(data.buffer, data.dataSize, *ctrl)
		: DeserializeFromText(StringView(data.buffer, data.dataSize), *ctrl);
	FileIO::FreeData(data);

	if (!ok)
	{
		Logger::Error("AnimationManager::Load: failed to parse '{}'", virtualPath);
		return nullptr;
	}

	ctrl->id = id;
	ctrl->assetKey = key;
	if (ctrl->name.Empty()) { ctrl->name = String(Path(key).StemView()); }

	controllers[id] = ctrl;
	return ctrl;
}

bool AnimationManager::Save(const AnimationController& controller, StringView virtualPath)
{
	if (virtualPath.Empty()) { return false; }

	Path resolved = FileIO::ResolvePath(virtualPath);
	if (!resolved.Empty() && resolved.HasParentPath())
	{
		FileSystem::CreateDirectories(resolved.ParentPath());
	}

	String text = SerializeToText(controller);
	if (!FileIO::WriteFileSync(virtualPath, text.Data(), text.Size()))
	{
		Logger::Error("AnimationManager::Save: failed to write '{}'", virtualPath);
		return false;
	}

	AssetRegistry::RegisterFile(virtualPath);

	String key = AssetRegistry::CleanAssetKey(virtualPath);
	AssetId id = HashAssetKey(key);
	std::shared_ptr<AnimationController> stored = std::make_shared<AnimationController>(controller);
	stored->id = id;
	stored->assetKey = Move(key);
	stored->ResolveAssetIds();
	controllers[id] = stored;

	ComponentView<SpriteAnimator> view = Registry::View<SpriteAnimator>();
	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 entId = view.GetEntity(i);
		auto [anim] = view.Get(entId);
		if (anim.controllerId == id)
		{
			anim.ResetRuntime();
		}
	}

	return true;
}

bool AnimationManager::DeleteController(AssetId controllerId)
{
	if (controllerId == InvalidAssetId) { return false; }
	String virtualPath = AssetRegistry::GetVirtualPath(controllerId);
	if (!virtualPath.Empty())
	{
		Path resolved = FileIO::ResolvePath(virtualPath);
		if (!resolved.Empty() && FileSystem::Exists(resolved))
		{
			FileSystem::Remove(resolved);
		}
	}
	controllers.Remove(controllerId);
	AssetRegistry::UnregisterFile(controllerId);
	return true;
}

void AnimationManager::RegisterInMemory(std::shared_ptr<AnimationController> controller)
{
	if (!controller || controller->id == InvalidAssetId) { return; }
	controllers[controller->id] = Move(controller);
}

Vector<std::shared_ptr<AnimationController>> AnimationManager::GetAllLoaded()
{
	Vector<std::shared_ptr<AnimationController>> list;
	list.Reserve(controllers.Size());
	for (const auto& [id, ctrl] : controllers)
	{
		if (ctrl) { list.Push(ctrl); }
	}
	return list;
}

void AnimationManager::LoadAllProjectControllers()
{
	Vector<AssetEntry> entries = AssetRegistry::GetAssetsByType(AssetType::Animation);
	for (const AssetEntry& entry : entries)
	{
		Load(entry.virtualPath);
	}
}

void AnimationManager::Clear()
{
	controllers.Clear();
}

bool AnimationSystem::Initialize()
{
	Registry::ReflectComponent<SpriteAnimator>("SpriteAnimator", "Sprite Animator", "Animation")
		.Require<SpriteComponent>()
		.Field("controllerId", "Animator", &SpriteAnimator::controllerId, FieldType::AssetAnimation)
		.Field("initialState", "Initial State", &SpriteAnimator::initialState)
		.Field("playbackSpeed", "Speed", &SpriteAnimator::playbackSpeed, 0.0f, 5.0f, 0.1f)
		.Field("playing", "Playing", &SpriteAnimator::playing)
		.Field("autoDriveFromPhysics", "Auto Physics Params", &SpriteAnimator::autoDriveFromPhysics)
		.Field("defaultFacingRight", "Starts Facing Right", &SpriteAnimator::defaultFacingRight)
		.Field("randomizeStartTime", "Random Start Phase", &SpriteAnimator::randomizeStartTime);

	Registry::RegisterComponentUpdate("Animation", Update);
	return true;
}

void AnimationSystem::Shutdown()
{
	ClearEventCallback();
	ClearParticles();
}

void AnimationSystem::SetEventCallback(EventCallback callback)
{
	eventCallback = Move(callback);
}

void AnimationSystem::ClearEventCallback()
{
	eventCallback = {};
}

void AnimationSystem::ClearParticles()
{
	activeParticles.Clear();
	ParticleSystem::Clear();
}

void AnimationSystem::SpawnParticleBurst(const ParticleBurstDesc& desc, Vector2 worldPos, bool flipX)
{
	ParticleSystem::SpawnBurst(desc, worldPos, flipX);
}

void AnimationSystem::UpdateParticles(F32 dt)
{
	if (activeParticles.Empty()) { return; }

	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();
	for (U64 i = 0; i < activeParticles.Size(); )
	{
		ActiveParticle& p = activeParticles[i];
		p.age += dt;
		if (p.age >= p.lifetime)
		{
			activeParticles.RemoveSwap(i);
			continue;
		}

		p.velocity.y += p.gravity * dt;
		p.position += p.velocity * dt;

		const F32 t = Math::Clamp(p.age / p.lifetime, 0.0f, 1.0f);
		const F32 sz = Math::Mix(p.startSize, p.endSize, t);
		const Vector4 col = Math::Mix(p.startColor, p.endColor, t);

		if (sz > 0.05f && col.w > 0.01f)
		{
			Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(p.position, 0.0f));
			model = Matrix4::Scale(model, Vector3(sz, sz, 1.0f));

			SpriteData sd{};
			sd.model = model;
			sd.color = col;
			sd.shadowMaterial = { 0.0f, 0.0f, 0.0f, 0.0f };
			sd.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
			sd.textureIndex = whiteSlot;
			sd.normalTextureIndex = Renderer::InvalidBindlessIndex;
			sd.zIndex = p.zIndex;
			sd.castShadow = 0;
			Renderer::SubmitSprite(sd);
		}
		++i;
	}
}

void AnimationSystem::ExecuteEvent(
	U32 entityId,
	const AnimationEventDef& ev,
	StringView stateName,
	StringView clipName,
	Vector2 worldPos,
	bool flipX)
{
	switch (ev.type)
	{
	case AnimationEventType::PlaySound:
	{
		AssetId clipId = ev.assetId;
		if (clipId == InvalidAssetId && !ev.assetKey.Empty())
		{
			clipId = HashAssetKey(ev.assetKey.View());
		}
		if (clipId != InvalidAssetId)
		{
			if (std::shared_ptr<AudioClip> clip = Resources::Load<AudioClip>(clipId))
			{
				AudioClipConfig cfg{};
				cfg.channel = Audio::SFXChannel();
				cfg.volume = ev.volume;
				cfg.pitch = Math::Max(0.1f, ev.pitch);
				cfg.loop = false;
				cfg.is3D = ev.spatial;
				PlaybackHandle handle = Audio::Play(clip, cfg);
				if (ev.spatial && handle != U32_MAX)
				{
					Audio::SetClipPosition(handle, { worldPos.x, worldPos.y, 0.0f });
				}
			}
		}
	} break;

	case AnimationEventType::SpawnParticles:
	{
		SpawnParticleBurst(ev.particles, worldPos, flipX);
	} break;

	case AnimationEventType::SpawnPrefab:
	{
		AssetId pfId = ev.assetId;
		if (pfId == InvalidAssetId && !ev.assetKey.Empty())
		{
			pfId = HashAssetKey(ev.assetKey.View());
		}
		if (pfId != InvalidAssetId)
		{
			Vector2 off = ev.offset;
			if (flipX) { off.x = -off.x; }
			PrefabManager::Instantiate(pfId, worldPos + off, 0.0f, false);
		}
	} break;

	case AnimationEventType::Custom:
	default:
		break;
	}

	const bool hasAnimBusSubs = Events::HasSubscribers<AnimationEventInvocation>();
	if (eventCallback || hasAnimBusSubs)
	{
		AnimationEventInvocation inv{};
		inv.entityId = entityId;
		inv.stateName = String(stateName);
		inv.clipName = String(clipName);
		inv.frameIndex = ev.frameIndex;
		inv.type = ev.type;
		inv.eventName = ev.name;
		inv.stringParam = ev.stringParam;
		inv.floatParam = ev.floatParam;
		inv.worldPosition = worldPos;
		if (eventCallback) { eventCallback(inv); }
		if (hasAnimBusSubs) { Events::Emit(inv); }
	}
}

bool AnimationSystem::EvaluateCondition(const AnimCondition& cond, const Hashmap<String, AnimParamValue>& params)
{
	const AnimParamValue* val = params.Get(cond.paramName);
	if (!val) { return false; }

	switch (val->type)
	{
	case AnimParamType::Trigger:
		return val->boolVal;

	case AnimParamType::Bool:
		return (cond.op == AnimCompareOp::NotEquals) ? (val->boolVal != cond.boolValue) : (val->boolVal == cond.boolValue);

	case AnimParamType::Int:
		switch (cond.op)
		{
		case AnimCompareOp::Equals:         return val->intVal == cond.intValue;
		case AnimCompareOp::NotEquals:      return val->intVal != cond.intValue;
		case AnimCompareOp::Greater:        return val->intVal > cond.intValue;
		case AnimCompareOp::Less:           return val->intVal < cond.intValue;
		case AnimCompareOp::GreaterOrEqual: return val->intVal >= cond.intValue;
		case AnimCompareOp::LessOrEqual:    return val->intVal <= cond.intValue;
		default:                            return val->intVal == cond.intValue;
		}

	case AnimParamType::Float:
		switch (cond.op)
		{
		case AnimCompareOp::Equals:         return std::abs(val->floatVal - cond.floatValue) <= 1e-4f;
		case AnimCompareOp::NotEquals:      return std::abs(val->floatVal - cond.floatValue) > 1e-4f;
		case AnimCompareOp::Greater:        return val->floatVal > cond.floatValue;
		case AnimCompareOp::Less:           return val->floatVal < cond.floatValue;
		case AnimCompareOp::GreaterOrEqual: return val->floatVal >= cond.floatValue;
		case AnimCompareOp::LessOrEqual:    return val->floatVal <= cond.floatValue;
		default:                            return false;
		}
	}
	return false;
}

void AnimationSystem::ApplyFrameToSprite(U32 entityId, const AnimationClip& clip, U32 frameCursor, bool logicalFacingRight)
{
	if (!Registry::HasComponent<SpriteComponent>(entityId)) { return; }

	SpriteComponent& sprite = Registry::GetComponent<SpriteComponent>(entityId);
	if (clip.textureId != InvalidAssetId)
	{
		sprite.textureId = clip.textureId;
	}
	if (clip.normalTextureId != InvalidAssetId)
	{
		sprite.normalTextureId = clip.normalTextureId;
	}

	U16 tileIdx = 0;
	if (!clip.frames.Empty())
	{
		const U32 clamped = Math::Min(frameCursor, static_cast<U32>(clip.frames.Size() - 1));
		tileIdx = clip.frames[clamped].tileIndex;
	}

	Vector2 uvMin{ 0.0f, 0.0f }, uvMax{ 1.0f, 1.0f };
	clip.GetCellUV(tileIdx, uvMin, uvMax);
	sprite.uvRect = { uvMin.x, uvMin.y, uvMax.x, uvMax.y };
	sprite.flipX = (logicalFacingRight != clip.facingRight);
}

void AnimationSystem::ApplyPropertyTracks(U32 entityId, SpriteAnimator& anim, const AnimationClip& clip, F32 normalizedTime)
{
	if (clip.propertyTracks.Empty()) { return; }

	for (U32 ti = 0; ti < static_cast<U32>(clip.propertyTracks.Size()); ++ti)
	{
		const AnimationPropertyTrack& track = clip.propertyTracks[ti];
		if ((track.keyframes.Empty() && track.noiseAmplitude <= 1e-6f) || track.componentName.Empty() || track.fieldName.Empty()) { continue; }

		String sampledStr;
		Vector4 sampled = track.keyframes.Empty()
			? Vector4(0.0f)
			: track.Evaluate(normalizedTime, clip.loop, &sampledStr);

		if (track.componentName == "Transform2D")
		{
			FieldType trType = (track.fieldName == "rotation") ? FieldType::F32 : FieldType::Vec2;
			sampled += EvaluateTrackNoise(track, trType, anim.elapsedStateTime, anim.noiseSeed, ti);

			Transform2D& tr = Registry::GetTransform(entityId);
			String baseKey;
			const U64 fieldHash = Hash(track.fieldName);
			if (track.relative)
			{
				baseKey = String(FORMAT, "Transform2D.", track.fieldName);
				if (!anim.propertyBaseValues.Contains(baseKey))
				{
					Vector4 baseVal(0.0f);
					switch (fieldHash)
					{
					case "position"_Hash: { baseVal = { tr.position.x, tr.position.y, 0.0f, 0.0f }; } break;
					case "scale"_Hash:    { baseVal = { tr.scale.x, tr.scale.y, 0.0f, 0.0f }; } break;
					case "rotation"_Hash: { baseVal = { tr.rotation, 0.0f, 0.0f, 0.0f }; } break;
					default: break;
					}
					anim.propertyBaseValues[baseKey] = baseVal;
				}
				sampled += anim.propertyBaseValues[baseKey];
			}

			switch (fieldHash)
			{
			case "position"_Hash: { tr.position = { sampled.x, sampled.y }; } break;
			case "scale"_Hash:    { tr.scale = { sampled.x, sampled.y }; } break;
			case "rotation"_Hash: { tr.rotation = sampled.x; } break;
			default: break;
			}
			continue;
		}

		const ComponentMeta* meta = ComponentReflection::FindByName(track.componentName);
		if (!meta || !meta->has || !meta->getRaw || !meta->has(entityId)) { continue; }

		const FieldDesc* field = meta->FindField(track.fieldName);
		if (!field) { continue; }

		void* compPtr = meta->getRaw(entityId);
		if (!compPtr) { continue; }

		sampled += EvaluateTrackNoise(track, field->type, anim.elapsedStateTime, anim.noiseSeed, ti);

		if (track.relative)
		{
			String baseKey(FORMAT, track.componentName, ".", track.fieldName);
			if (!anim.propertyBaseValues.Contains(baseKey))
			{
				anim.propertyBaseValues[baseKey] = ReadFieldAsVec4(compPtr, *field);
			}
			sampled += anim.propertyBaseValues[baseKey];
		}

		WriteVec4ToField(compPtr, *field, sampled, sampledStr);
	}
}

void AnimationSystem::FireFrameEvents(U32 entityId, const AnimationClip& clip, StringView stateName, U32 frameCursor, bool logicalFacingRight)
{
	const Vector2 worldPos = Registry::GetWorldTransform(entityId).position;
	const bool flipForwardOffset = !logicalFacingRight;

	for (const AnimationEventDef& ev : clip.events)
	{
		if (ev.frameIndex == frameCursor)
		{
			ExecuteEvent(entityId, ev, stateName, clip.name, worldPos, flipForwardOffset);
		}
	}
}

void AnimationSystem::EnterState(U32 entityId, SpriteAnimator& anim, const AnimationController& ctrl, const AnimState& state, bool triggerEvents)
{
	anim.currentState = state.name;
	anim.currentFrameCursor = 0;
	anim.frameTimer = 0.0f;
	anim.elapsedStateTime = 0.0f;
	anim.clipFinished = false;
	anim.initialized = true;

	if (const AnimationClip* clip = ctrl.FindClip(state.clipName))
	{
		ApplyFrameToSprite(entityId, *clip, 0, anim.facingRight);
		ApplyPropertyTracks(entityId, anim, *clip, 0.0f);
		if (triggerEvents && !clip->frames.Empty())
		{
			FireFrameEvents(entityId, *clip, state.name, 0, anim.facingRight);
		}
	}
}

void AnimationSystem::Update()
{
	const EngineState engState = SceneManager::CurrentState();
	if (engState == EngineState::ProjectHub) { return; }

	const F32 dt = Math::Min((F32)Time::DeltaTime(), 0.1f);
	ComponentView<SpriteAnimator> view = Registry::View<SpriteAnimator>();

	if (engState == EngineState::Editor)
	{
		for (U32 i = 0; i < view.Size(); ++i)
		{
			U32 id = view.GetEntity(i);
			auto [anim] = view.Get(id);
			if (anim.controllerId == InvalidAssetId) { continue; }
			std::shared_ptr<AnimationController> ctrl = AnimationManager::Load(anim.controllerId);
			if (!ctrl) { continue; }

			const String& targetState = !anim.initialState.Empty() ? anim.initialState : ctrl->entryState;
			const AnimState* st = ctrl->FindState(targetState);
			if (!st && !ctrl->states.Empty()) { st = &ctrl->states[0]; }
			const AnimationClip* clip = st ? ctrl->FindClip(st->clipName) : (!ctrl->clips.Empty() ? &ctrl->clips[0] : nullptr);
			if (clip)
			{
				ApplyFrameToSprite(id, *clip, 0, anim.defaultFacingRight);
			}
		}
		activeParticles.Clear();
		return;
	}

	if (engState != EngineState::Playing)
	{
		UpdateParticles(0.0f);
		return;
	}

	for (U32 i = 0; i < view.Size(); ++i)
	{
		U32 id = view.GetEntity(i);
		auto [anim] = view.Get(id);
		if (anim.controllerId == InvalidAssetId) { continue; }

		std::shared_ptr<AnimationController> ctrl = AnimationManager::Load(anim.controllerId);
		if (!ctrl) { continue; }

		if (!anim.initialized || anim.boundControllerId != ctrl->id)
		{
			anim.boundControllerId = ctrl->id;
			anim.facingRight = anim.defaultFacingRight;
			anim.noiseSeed = ComputeEntityNoiseSeed(id, Registry::GetWorldTransform(id).position);
			for (const AnimParameterDef& pd : ctrl->parameters)
			{
				if (!anim.params.Contains(pd.name))
				{
					AnimParamValue pv{};
					pv.type = pd.type;
					pv.boolVal = pd.defaultBool;
					pv.floatVal = pd.defaultFloat;
					pv.intVal = pd.defaultInt;
					anim.params[pd.name] = pv;
				}
			}

			const String& startName = !anim.initialState.Empty() ? anim.initialState : ctrl->entryState;
			const AnimState* startState = ctrl->FindState(startName);
			if (!startState && !ctrl->states.Empty()) { startState = &ctrl->states[0]; }

			if (startState)
			{
				EnterState(id, anim, *ctrl, *startState, !anim.randomizeStartTime);
				if (anim.randomizeStartTime)
				{
					if (const AnimationClip* startClip = ctrl->FindClip(startState->clipName))
					{
						const F32 totalDur = startClip->TotalDuration();
						const F32 startOffset = Random::Float01() * totalDur;
						anim.elapsedStateTime = startOffset;
						if (!startClip->frames.Empty())
						{
							F32 rem = startOffset;
							U32 fIdx = 0;
							const U32 fCount = static_cast<U32>(startClip->frames.Size());
							while (fIdx + 1u < fCount)
							{
								const F32 fd = startClip->FrameDuration(fIdx);
								if (rem < fd) { break; }
								rem -= fd;
								++fIdx;
							}
							anim.currentFrameCursor = fIdx;
							anim.frameTimer = rem;
							ApplyFrameToSprite(id, *startClip, fIdx, anim.facingRight);
						}
						const F32 normT = Math::Clamp(startOffset / Math::Max(0.001f, totalDur), 0.0f, 1.0f);
						ApplyPropertyTracks(id, anim, *startClip, normT);
					}
				}
			}
			else if (!ctrl->clips.Empty())
			{
				anim.initialized = true;
				ApplyFrameToSprite(id, ctrl->clips[0], 0, anim.facingRight);
			}
			continue;
		}

		if (anim.autoDriveFromPhysics && Registry::HasComponent<Rigidbody2D>(id))
		{
			const Rigidbody2D& body = Registry::GetComponent<Rigidbody2D>(id);
			const F32 absVx = std::abs(body.velocity.x);

			if (ctrl->FindParameter("Speed"))      { anim.SetFloat("Speed", absVx); }
			if (ctrl->FindParameter("VelocityX"))  { anim.SetFloat("VelocityX", body.velocity.x); }
			if (ctrl->FindParameter("VelocityY"))  { anim.SetFloat("VelocityY", body.velocity.y); }
			if (ctrl->FindParameter("IsGrounded")) { anim.SetBool("IsGrounded", body.isGrounded); }
			if (ctrl->FindParameter("IsMoving"))   { anim.SetBool("IsMoving", absVx > 5.0f); }
			if (ctrl->FindParameter("IsClimbing")) { anim.SetBool("IsClimbing", body.isClimbing); }

			if (Registry::HasComponent<PlayerController>(id))
			{
				const PlayerController& pc = Registry::GetComponent<PlayerController>(id);
				if (ctrl->FindParameter("IsCrouching"))   { anim.SetBool("IsCrouching", pc.isCrouching); }
				if (ctrl->FindParameter("IsDashing"))     { anim.SetBool("IsDashing", pc.isDashing); }
				if (ctrl->FindParameter("IsWallSliding")) { anim.SetBool("IsWallSliding", pc.isWallSliding); }
				if (ctrl->FindParameter("FacingRight"))   { anim.SetBool("FacingRight", pc.facingRight); }
				anim.facingRight = pc.facingRight;
			}
			else
			{
				if (body.velocity.x < -5.0f)      { anim.facingRight = false; }
				else if (body.velocity.x > 5.0f)  { anim.facingRight = true; }
			}
		}

		const AnimState* curState = ctrl->FindState(anim.currentState);
		if (!curState && !ctrl->states.Empty())
		{
			curState = &ctrl->states[0];
			EnterState(id, anim, *ctrl, *curState, true);
			continue;
		}
		if (!curState) { continue; }

		const AnimationClip* curClip = ctrl->FindClip(curState->clipName);
		const F32 stateTotalDur = curClip ? curClip->TotalDuration() : 1.0f;

		if (anim.playing && curClip)
		{
			const F32 effectiveDt = dt * Math::Max(0.0f, anim.playbackSpeed * curState->speed);
			anim.elapsedStateTime += effectiveDt;

			if (!curClip->frames.Empty())
			{
				anim.frameTimer += effectiveDt;

				const U32 frameCount = static_cast<U32>(curClip->frames.Size());
				U32 safety = 0;
				while (safety < 8)
				{
					const F32 curDur = curClip->FrameDuration(anim.currentFrameCursor);
					if (anim.frameTimer < curDur) { break; }
					anim.frameTimer -= curDur;

					if (anim.currentFrameCursor + 1u < frameCount)
					{
						++anim.currentFrameCursor;
						ApplyFrameToSprite(id, *curClip, anim.currentFrameCursor, anim.facingRight);
						FireFrameEvents(id, *curClip, curState->name, anim.currentFrameCursor, anim.facingRight);
					}
					else if (curClip->loop)
					{
						anim.currentFrameCursor = 0;
						anim.clipFinished = true;
						ApplyFrameToSprite(id, *curClip, 0, anim.facingRight);
						FireFrameEvents(id, *curClip, curState->name, 0, anim.facingRight);
					}
					else
					{
						anim.clipFinished = true;
						anim.frameTimer = curDur;
						break;
					}
					++safety;
				}

				ApplyFrameToSprite(id, *curClip, anim.currentFrameCursor, anim.facingRight);
			}
			else if (anim.elapsedStateTime >= stateTotalDur)
			{
				anim.clipFinished = true;
			}

			F32 clipNormTime = 0.0f;
			if (!curClip->frames.Empty())
			{
				const F32 frameStart = curClip->FrameStartNormalized(anim.currentFrameCursor);
				clipNormTime = Math::Clamp(frameStart + (anim.frameTimer / stateTotalDur), 0.0f, 1.0f);
			}
			else if (curClip->loop)
			{
				clipNormTime = std::fmod(anim.elapsedStateTime, stateTotalDur) / stateTotalDur;
			}
			else
			{
				clipNormTime = Math::Clamp(anim.elapsedStateTime / stateTotalDur, 0.0f, 1.0f);
			}

			ApplyPropertyTracks(id, anim, *curClip, clipNormTime);
		}

		const F32 normalizedTime = anim.clipFinished ? 1.0f : Math::Clamp(anim.elapsedStateTime / stateTotalDur, 0.0f, 1.0f);
		const AnimTransition* bestTrans = nullptr;

		for (const AnimTransition& tr : ctrl->transitions)
		{
			const bool matchesFrom = (tr.fromState == curState->name) || (tr.fromState == "*" && tr.toState != curState->name);
			if (!matchesFrom) { continue; }
			if (tr.hasExitTime && normalizedTime < tr.exitTime) { continue; }

			bool allCondsPass = true;
			for (const AnimCondition& cond : tr.conditions)
			{
				if (!EvaluateCondition(cond, anim.params))
				{
					allCondsPass = false;
					break;
				}
			}

			if (tr.conditions.Empty() && !tr.hasExitTime) { continue; }

			if (allCondsPass && (!bestTrans || tr.priority > bestTrans->priority))
			{
				bestTrans = &tr;
			}
		}

		if (bestTrans)
		{
			if (const AnimState* nextState = ctrl->FindState(bestTrans->toState))
			{
				for (const AnimCondition& cond : bestTrans->conditions)
				{
					if (AnimParamValue* pv = anim.params.Get(cond.paramName))
					{
						if (pv->type == AnimParamType::Trigger)
						{
							pv->boolVal = false;
						}
					}
				}
				EnterState(id, anim, *ctrl, *nextState, true);
			}
		}
	}

	UpdateParticles(dt);
}

