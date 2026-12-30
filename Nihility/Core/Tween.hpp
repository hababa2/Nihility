#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/Function.hpp"
#include "Math/Easing.hpp"
#include "Core/Color.hpp"

using TweenHandle = U32;
inline constexpr TweenHandle InvalidTweenHandle = 0;

enum class TweenLoop : U8
{
	Once     = 0,
	Loop     = 1,
	PingPong = 2
};

class NH_API TweenBuilder
{
public:
	explicit TweenBuilder(TweenHandle handle = InvalidTweenHandle) : handle(handle) {}

	TweenBuilder& Delay(F32 delaySeconds);
	TweenBuilder& Loop(TweenLoop mode, I32 repeatCount = -1);
	TweenBuilder& Unscaled(bool unscaled = true);
	TweenBuilder& BindEntity(U32 entityId);
	TweenBuilder& OnComplete(Function<void()> callback);

	TweenHandle Handle() const { return handle; }
	operator TweenHandle() const { return handle; }

private:
	TweenHandle handle = InvalidTweenHandle;
};

class NH_API Tweens
{
public:
	// Generic value tweens
	static TweenBuilder Float(
		F32 from, F32 to, F32 duration,
		Ease ease,
		Function<void(F32)> onUpdate
	);

	static TweenBuilder Vec2(
		const Vector2& from, const Vector2& to, F32 duration,
		Ease ease,
		Function<void(const Vector2&)> onUpdate
	);

	static TweenBuilder Vec3(
		const Vector3& from, const Vector3& to, F32 duration,
		Ease ease,
		Function<void(const Vector3&)> onUpdate
	);

	static TweenBuilder Vec4(
		const Vector4& from, const Vector4& to, F32 duration,
		Ease ease,
		Function<void(const Vector4&)> onUpdate
	);

	static TweenBuilder ColorTo(
		const Color& from, const Color& to, F32 duration,
		Ease ease,
		Function<void(const Color&)> onUpdate
	);

	// Built-in Entity / Component / UI / Camera convenience tweens (auto-bound to entityId)
	static TweenBuilder MoveTo(U32 entityId, const Vector2& targetPos, F32 duration, Ease ease = Ease::OutCubic);
	static TweenBuilder ScaleTo(U32 entityId, const Vector2& targetScale, F32 duration, Ease ease = Ease::OutBack);
	static TweenBuilder RotateTo(U32 entityId, F32 targetRotRad, F32 duration, Ease ease = Ease::OutCubic);
	static TweenBuilder SpriteColorTo(U32 entityId, const Vector4& targetColor, F32 duration, Ease ease = Ease::InOutSine);
	static TweenBuilder CameraZoomTo(U32 cameraEntityId, F32 targetZoom, F32 duration, Ease ease = Ease::InOutCubic);
	static TweenBuilder LightIntensityTo(U32 entityId, F32 targetIntensity, F32 duration, Ease ease = Ease::InOutSine);
	static TweenBuilder UIPanelColorTo(U32 uiEntityId, const Color& targetColor, F32 duration, Ease ease = Ease::OutQuad);

	// Control & queries
	static void Cancel(TweenHandle handle);
	static void CancelForEntity(U32 entityId);
	static void Pause(TweenHandle handle);
	static void Resume(TweenHandle handle);
	static bool IsActive(TweenHandle handle);
	static U32 ActiveCount();

	static void ClearGameplay();
	static void ClearAll();

private:
	struct Entry
	{
		TweenHandle handle = InvalidTweenHandle;
		F32 elapsed = 0.0f;
		F32 duration = 0.0f;
		F32 delay = 0.0f;
		Ease ease = Ease::Linear;
		TweenLoop loopMode = TweenLoop::Once;
		I32 repeatsLeft = 1; // < 0 = infinite
		bool reversed = false;
		bool unscaled = false;
		bool paused = false;
		bool cancelled = false;
		U32 boundEntity = U32_MAX;
		Function<void(F32)> evalCallback;
		Function<void()> onComplete;
	};

	static bool Initialize();
	static void Shutdown();
	static void Update(F32 scaledDt, F32 unscaledDt);

	static Entry* FindEntry(TweenHandle handle);
	static TweenHandle AddEntry(Entry&& entry);

	static Vector<Entry> entries;
	static Vector<Entry> pendingEntries;
	static TweenHandle nextHandle;
	static bool updating;

	friend class TweenBuilder;
	friend class Nihility;
	friend class SceneManager;
	friend class ProjectManager;

	STATIC_CLASS(Tweens);
};

