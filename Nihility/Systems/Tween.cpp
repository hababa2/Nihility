#include "Tween.hpp"

#include "Components/Registry.hpp"
#include "Components/Components.hpp"
#include "Rendering/UI.hpp"

Vector<Tweens::Entry> Tweens::entries{};
Vector<Tweens::Entry> Tweens::pendingEntries{};
TweenHandle Tweens::nextHandle = 1;
bool Tweens::updating = false;

TweenBuilder& TweenBuilder::Delay(F32 delaySeconds)
{
	if (Tweens::Entry* e = Tweens::FindEntry(handle))
	{
		e->delay = Math::Max(0.0f, delaySeconds);
	}
	return *this;
}

TweenBuilder& TweenBuilder::Loop(TweenLoop mode, I32 repeatCount)
{
	if (Tweens::Entry* e = Tweens::FindEntry(handle))
	{
		e->loopMode = mode;
		e->repeatsLeft = repeatCount;
	}
	return *this;
}

TweenBuilder& TweenBuilder::Unscaled(bool unscaled)
{
	if (Tweens::Entry* e = Tweens::FindEntry(handle))
	{
		e->unscaled = unscaled;
	}
	return *this;
}

TweenBuilder& TweenBuilder::BindEntity(U32 entityId)
{
	if (Tweens::Entry* e = Tweens::FindEntry(handle))
	{
		e->boundEntity = entityId;
	}
	return *this;
}

TweenBuilder& TweenBuilder::OnComplete(Function<void()> callback)
{
	if (Tweens::Entry* e = Tweens::FindEntry(handle))
	{
		e->onComplete = Move(callback);
	}
	return *this;
}

bool Tweens::Initialize()
{
	entries.Clear();
	pendingEntries.Clear();
	nextHandle = 1;
	updating = false;
	return true;
}

void Tweens::Shutdown()
{
	entries.Clear();
	pendingEntries.Clear();
	updating = false;
}

Tweens::Entry* Tweens::FindEntry(TweenHandle handle)
{
	if (handle == InvalidTweenHandle) { return nullptr; }
	for (Entry& e : entries)
	{
		if (e.handle == handle && !e.cancelled) { return &e; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.handle == handle && !e.cancelled) { return &e; }
	}
	return nullptr;
}

TweenHandle Tweens::AddEntry(Entry&& entry)
{
	if (!entry.evalCallback) { return InvalidTweenHandle; }
	const TweenHandle handle = nextHandle++;
	if (nextHandle == InvalidTweenHandle) { nextHandle = 1; }
	entry.handle = handle;

	if (updating)
	{
		pendingEntries.Push(Move(entry));
	}
	else
	{
		entries.Push(Move(entry));
	}
	return handle;
}

TweenBuilder Tweens::Float(F32 from, F32 to, F32 duration, Ease ease, Function<void(F32)> onUpdate)
{
	Entry e{};
	e.duration = Math::Max(0.0f, duration);
	e.ease = ease;
	std::shared_ptr<Function<void(F32)>> cb = std::make_shared<Function<void(F32)>>(Move(onUpdate));
	e.evalCallback = [from, to, cb](F32 t) {
		if (*cb) { (*cb)(from + (to - from) * t); }
	};
	return TweenBuilder(AddEntry(Move(e)));
}

TweenBuilder Tweens::Vec2(const Vector2& from, const Vector2& to, F32 duration, Ease ease, Function<void(const Vector2&)> onUpdate)
{
	Entry e{};
	e.duration = Math::Max(0.0f, duration);
	e.ease = ease;
	std::shared_ptr<Function<void(const Vector2&)>> cb = std::make_shared<Function<void(const Vector2&)>>(Move(onUpdate));
	e.evalCallback = [from, to, cb](F32 t) {
		if (*cb) { (*cb)(from + (to - from) * t); }
	};
	return TweenBuilder(AddEntry(Move(e)));
}

TweenBuilder Tweens::Vec3(const Vector3& from, const Vector3& to, F32 duration, Ease ease, Function<void(const Vector3&)> onUpdate)
{
	Entry e{};
	e.duration = Math::Max(0.0f, duration);
	e.ease = ease;
	std::shared_ptr<Function<void(const Vector3&)>> cb = std::make_shared<Function<void(const Vector3&)>>(Move(onUpdate));
	e.evalCallback = [from, to, cb](F32 t) {
		if (*cb) { (*cb)(from + (to - from) * t); }
	};
	return TweenBuilder(AddEntry(Move(e)));
}

TweenBuilder Tweens::Vec4(const Vector4& from, const Vector4& to, F32 duration, Ease ease, Function<void(const Vector4&)> onUpdate)
{
	Entry e{};
	e.duration = Math::Max(0.0f, duration);
	e.ease = ease;
	std::shared_ptr<Function<void(const Vector4&)>> cb = std::make_shared<Function<void(const Vector4&)>>(Move(onUpdate));
	e.evalCallback = [from, to, cb](F32 t) {
		if (*cb) { (*cb)(from + (to - from) * t); }
	};
	return TweenBuilder(AddEntry(Move(e)));
}

TweenBuilder Tweens::ColorTo(const Color& from, const Color& to, F32 duration, Ease ease, Function<void(const Color&)> onUpdate)
{
	Entry e{};
	e.duration = Math::Max(0.0f, duration);
	e.ease = ease;
	std::shared_ptr<Function<void(const Color&)>> cb = std::make_shared<Function<void(const Color&)>>(Move(onUpdate));
	e.evalCallback = [from, to, cb](F32 t) {
		if (*cb)
		{
			(*cb)(Color{
				from.r + (to.r - from.r) * t,
				from.g + (to.g - from.g) * t,
				from.b + (to.b - from.b) * t,
				from.a + (to.a - from.a) * t
			});
		}
	};
	return TweenBuilder(AddEntry(Move(e)));
}

TweenBuilder Tweens::MoveTo(U32 entityId, const Vector2& targetPos, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(entityId)) { return TweenBuilder(InvalidTweenHandle); }
	const Vector2 startPos = Registry::GetTransform(entityId).position;
	return Vec2(startPos, targetPos, duration, ease, [entityId](const Vector2& p) {
		if (Registry::IsAlive(entityId))
		{
			Registry::GetTransform(entityId).position = p;
		}
	}).BindEntity(entityId);
}

TweenBuilder Tweens::ScaleTo(U32 entityId, const Vector2& targetScale, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(entityId)) { return TweenBuilder(InvalidTweenHandle); }
	const Vector2 startScale = Registry::GetTransform(entityId).scale;
	return Vec2(startScale, targetScale, duration, ease, [entityId](const Vector2& s) {
		if (Registry::IsAlive(entityId))
		{
			Registry::GetTransform(entityId).scale = s;
		}
	}).BindEntity(entityId);
}

TweenBuilder Tweens::RotateTo(U32 entityId, F32 targetRotRad, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(entityId)) { return TweenBuilder(InvalidTweenHandle); }
	const F32 startRot = Registry::GetTransform(entityId).rotation;
	return Float(startRot, targetRotRad, duration, ease, [entityId](F32 r) {
		if (Registry::IsAlive(entityId))
		{
			Registry::GetTransform(entityId).rotation = r;
		}
	}).BindEntity(entityId);
}

TweenBuilder Tweens::SpriteColorTo(U32 entityId, const Vector4& targetColor, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(entityId) || !Registry::HasComponent<SpriteComponent>(entityId))
	{
		return TweenBuilder(InvalidTweenHandle);
	}
	const Vector4 startCol = Registry::GetComponent<SpriteComponent>(entityId).color;
	return Vec4(startCol, targetColor, duration, ease, [entityId](const Vector4& c) {
		if (Registry::IsAlive(entityId) && Registry::HasComponent<SpriteComponent>(entityId))
		{
			Registry::GetComponent<SpriteComponent>(entityId).color = c;
		}
	}).BindEntity(entityId);
}

TweenBuilder Tweens::CameraZoomTo(U32 cameraEntityId, F32 targetZoom, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(cameraEntityId) || !Registry::HasComponent<Camera>(cameraEntityId))
	{
		return TweenBuilder(InvalidTweenHandle);
	}
	const F32 startZoom = Registry::GetComponent<Camera>(cameraEntityId).zoom;
	return Float(startZoom, targetZoom, duration, ease, [cameraEntityId](F32 z) {
		if (Registry::IsAlive(cameraEntityId) && Registry::HasComponent<Camera>(cameraEntityId))
		{
			Registry::GetComponent<Camera>(cameraEntityId).SetZoom(z, true);
		}
	}).BindEntity(cameraEntityId);
}

TweenBuilder Tweens::LightIntensityTo(U32 entityId, F32 targetIntensity, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(entityId)) { return TweenBuilder(InvalidTweenHandle); }

	if (Registry::HasComponent<PointLight>(entityId))
	{
		const F32 start = Registry::GetComponent<PointLight>(entityId).intensity;
		return Float(start, targetIntensity, duration, ease, [entityId](F32 v) {
			if (Registry::IsAlive(entityId) && Registry::HasComponent<PointLight>(entityId))
			{
				Registry::GetComponent<PointLight>(entityId).intensity = v;
			}
		}).BindEntity(entityId);
	}
	if (Registry::HasComponent<SpotLight>(entityId))
	{
		const F32 start = Registry::GetComponent<SpotLight>(entityId).intensity;
		return Float(start, targetIntensity, duration, ease, [entityId](F32 v) {
			if (Registry::IsAlive(entityId) && Registry::HasComponent<SpotLight>(entityId))
			{
				Registry::GetComponent<SpotLight>(entityId).intensity = v;
			}
		}).BindEntity(entityId);
	}
	if (Registry::HasComponent<DirectionalLight>(entityId))
	{
		const F32 start = Registry::GetComponent<DirectionalLight>(entityId).intensity;
		return Float(start, targetIntensity, duration, ease, [entityId](F32 v) {
			if (Registry::IsAlive(entityId) && Registry::HasComponent<DirectionalLight>(entityId))
			{
				Registry::GetComponent<DirectionalLight>(entityId).intensity = v;
			}
		}).BindEntity(entityId);
	}
	return TweenBuilder(InvalidTweenHandle);
}

TweenBuilder Tweens::UIPanelColorTo(U32 uiEntityId, const Color& targetColor, F32 duration, Ease ease)
{
	if (!Registry::IsAlive(uiEntityId) || !Registry::HasComponent<UIPanel>(uiEntityId))
	{
		return TweenBuilder(InvalidTweenHandle);
	}
	const Color startCol = Registry::GetComponent<UIPanel>(uiEntityId).color;
	return ColorTo(startCol, targetColor, duration, ease, [uiEntityId](const Color& c) {
		if (Registry::IsAlive(uiEntityId) && Registry::HasComponent<UIPanel>(uiEntityId))
		{
			Registry::GetComponent<UIPanel>(uiEntityId).color = c;
		}
	}).BindEntity(uiEntityId).Unscaled(true);
}

void Tweens::Cancel(TweenHandle handle)
{
	if (Entry* e = FindEntry(handle)) { e->cancelled = true; }
}

void Tweens::CancelForEntity(U32 entityId)
{
	if (entityId == U32_MAX) { return; }
	for (Entry& e : entries)
	{
		if (e.boundEntity == entityId) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (e.boundEntity == entityId) { e.cancelled = true; }
	}
}

void Tweens::Pause(TweenHandle handle)
{
	if (Entry* e = FindEntry(handle)) { e->paused = true; }
}

void Tweens::Resume(TweenHandle handle)
{
	if (Entry* e = FindEntry(handle)) { e->paused = false; }
}

bool Tweens::IsActive(TweenHandle handle)
{
	return FindEntry(handle) != nullptr;
}

U32 Tweens::ActiveCount()
{
	U32 count = 0;
	for (const Entry& e : entries)
	{
		if (!e.cancelled) { ++count; }
	}
	for (const Entry& e : pendingEntries)
	{
		if (!e.cancelled) { ++count; }
	}
	return count;
}

void Tweens::ClearGameplay()
{
	for (Entry& e : entries)
	{
		if (!e.unscaled || e.boundEntity != U32_MAX) { e.cancelled = true; }
	}
	for (Entry& e : pendingEntries)
	{
		if (!e.unscaled || e.boundEntity != U32_MAX) { e.cancelled = true; }
	}
	if (!updating)
	{
		entries.RemoveAll([](const Entry& e) { return e.cancelled; });
		pendingEntries.RemoveAll([](const Entry& e) { return e.cancelled; });
	}
}

void Tweens::ClearAll()
{
	if (updating)
	{
		for (Entry& e : entries) { e.cancelled = true; }
		for (Entry& e : pendingEntries) { e.cancelled = true; }
	}
	else
	{
		entries.Clear();
		pendingEntries.Clear();
	}
}

void Tweens::Update(F32 scaledDt, F32 unscaledDt)
{
	if (entries.Empty() && pendingEntries.Empty()) { return; }

	updating = true;

	const U64 count = entries.Size();
	for (U64 i = 0; i < count; ++i)
	{
		Entry& e = entries[i];
		if (e.cancelled || e.paused) { continue; }

		if (e.boundEntity != U32_MAX && !Registry::IsAlive(e.boundEntity))
		{
			e.cancelled = true;
			continue;
		}

		const F32 dt = e.unscaled ? unscaledDt : scaledDt;
		if (dt <= 0.0f) { continue; }

		if (e.delay > 0.0f)
		{
			e.delay -= dt;
			if (e.delay > 0.0f) { continue; }
			e.elapsed += -e.delay;
			e.delay = 0.0f;
		}
		else
		{
			e.elapsed += dt;
		}

		bool finished = false;
		F32 rawT = 1.0f;

		if (e.duration <= 1e-6f)
		{
			rawT = 1.0f;
			finished = true;
		}
		else if (e.elapsed >= e.duration)
		{
			if (e.loopMode == TweenLoop::Once)
			{
				rawT = 1.0f;
				finished = true;
			}
			else
			{
				if (e.repeatsLeft > 0)
				{
					--e.repeatsLeft;
					if (e.repeatsLeft == 0)
					{
						rawT = e.reversed ? 0.0f : 1.0f;
						finished = true;
					}
				}
				if (!finished)
				{
					e.elapsed = std::fmod(e.elapsed, e.duration);
					if (e.loopMode == TweenLoop::PingPong) { e.reversed = !e.reversed; }
					const F32 norm = Math::Clamp(e.elapsed / e.duration, 0.0f, 1.0f);
					rawT = e.reversed ? (1.0f - norm) : norm;
				}
			}
		}
		else
		{
			const F32 norm = Math::Clamp(e.elapsed / e.duration, 0.0f, 1.0f);
			rawT = e.reversed ? (1.0f - norm) : norm;
		}

		const F32 easedT = Easing::Evaluate(e.ease, rawT);
		if (e.evalCallback) { e.evalCallback(easedT); }

		if (finished)
		{
			e.cancelled = true;
			if (e.onComplete) { e.onComplete(); }
		}
	}

	updating = false;

	entries.RemoveAll([](const Entry& e) { return e.cancelled; });

	if (!pendingEntries.Empty())
	{
		for (U64 i = 0; i < pendingEntries.Size(); ++i)
		{
			if (!pendingEntries[i].cancelled)
			{
				entries.Push(Move(pendingEntries[i]));
			}
		}
		pendingEntries.Clear();
	}
}

