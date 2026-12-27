#include "Time.hpp"

#include <time.h>
#include <cmath>
#include <algorithm>

#if defined(NH_PLATFORM_WINDOWS)
#include "Platform/WindowsInclude.hpp"
#endif

F64 Time::clockFrequency = ClockFrequency();
F64 Time::programStart = ProgramStart();
F64 Time::frameEndTime = 0.0;
F64 Time::unscaledDelta = 0.0;
F64 Time::delta = 0.0;
F64 Time::maxDeltaTime = 0.1;
F64 Time::timeScale = 1.0;
F64 Time::fixedDeltaTime = 1.0 / 60.0;
F64 Time::fixedAccumulator = 0.0;
U32 Time::maxFixedStepsPerFrame = 8;
U32 Time::fixedStepsThisFrame = 0;
F64 Time::frameTimer = 0.0;
U32 Time::frameRate = 0;
U32 Time::frameCounter = 0;

bool Time::Initialize()
{
	frameEndTime = AbsoluteTime();
	unscaledDelta = 0.0;
	delta = 0.0;
	fixedAccumulator = 0.0;
	fixedStepsThisFrame = 0;
	frameTimer = 0.0;
	frameRate = 0;
	frameCounter = 0;

	return true;
}

void Time::Shutdown()
{
}

void Time::Update()
{
	const F64 now = AbsoluteTime();
	F64 rawDelta = now - frameEndTime;
	if (rawDelta < 0.0) { rawDelta = 0.0; }

	frameEndTime = now;
	unscaledDelta = std::min(rawDelta, maxDeltaTime);
	delta = unscaledDelta * timeScale;
	fixedStepsThisFrame = 0;

	frameTimer += rawDelta;
	++frameCounter;

	if (frameTimer >= 1.0)
	{
		frameTimer -= 1.0;
		if (frameTimer >= 1.0) { frameTimer = 0.0; }
		frameRate = frameCounter;
		frameCounter = 0;
	}
}

const F64& Time::DeltaTime() { return delta; }
const F64& Time::UnscaledDeltaTime() { return unscaledDelta; }
const F64& Time::FixedDeltaTime() { return fixedDeltaTime; }

F32 Time::FixedAlpha()
{
	if (fixedDeltaTime <= 1e-6) { return 1.0f; }
	return static_cast<F32>(std::clamp(fixedAccumulator / fixedDeltaTime, 0.0, 1.0));
}

F64 Time::TimeScale() { return timeScale; }

void Time::SetTimeScale(F64 scale)
{
	timeScale = std::max(0.0, scale);
}

F64 Time::MaxDeltaTime() { return maxDeltaTime; }

void Time::SetMaxDeltaTime(F64 maxDt)
{
	maxDeltaTime = std::clamp(maxDt, 0.005, 1.0);
}

void Time::SetFixedDeltaTime(F64 fixedDt)
{
	fixedDeltaTime = std::clamp(fixedDt, 1.0 / 240.0, 1.0 / 15.0);
}

void Time::SetPhysicsTickRate(U32 ticksPerSecond)
{
	const U32 clamped = std::clamp(ticksPerSecond, 15u, 240u);
	fixedDeltaTime = 1.0 / static_cast<F64>(clamped);
}

U32 Time::PhysicsTickRate()
{
	if (fixedDeltaTime <= 1e-6) { return 60; }
	return static_cast<U32>(std::llround(1.0 / fixedDeltaTime));
}

void Time::AccumulateFixedTime(F64 dt)
{
	if (dt <= 0.0) { return; }
	const F64 maxAccum = fixedDeltaTime * static_cast<F64>(maxFixedStepsPerFrame);
	fixedAccumulator = std::min(fixedAccumulator + dt, maxAccum);
}

bool Time::ConsumeFixedStep()
{
	if (fixedStepsThisFrame >= maxFixedStepsPerFrame) { return false; }
	if (fixedAccumulator + 1e-9 < fixedDeltaTime) { return false; }

	fixedAccumulator = std::max(0.0, fixedAccumulator - fixedDeltaTime);
	++fixedStepsThisFrame;
	return true;
}

void Time::ResetFixedAccumulator()
{
	fixedAccumulator = 0.0;
	fixedStepsThisFrame = 0;
}

const F64& Time::FrameEndTime() { return frameEndTime; }
const U32& Time::FrameRate() { return frameRate; }
F64 Time::UpTime() { return AbsoluteTime() - programStart; }
F64 Time::FrameUpTime() { return AbsoluteTime() - frameEndTime; }

F64 Time::AbsoluteTime()
{
#if defined(NH_PLATFORM_WINDOWS)
	LARGE_INTEGER nowTime;
	QueryPerformanceCounter(&nowTime);

	return (F64)nowTime.QuadPart * clockFrequency;
#endif
}

U64 Time::SecondsSinceEpoch()
{
	return _time64(nullptr);
}

I64 Time::CoreCounter()
{
#if defined(NH_PLATFORM_WINDOWS)
	LARGE_INTEGER nowTime;
	QueryPerformanceCounter(&nowTime);

	return nowTime.QuadPart;
#endif
}

F64 Time::ClockFrequency()
{
#if defined(NH_PLATFORM_WINDOWS)
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	return 1.0 / (F64)frequency.QuadPart;
#endif
}

F64 Time::ProgramStart()
{
#if defined(NH_PLATFORM_WINDOWS)
	LARGE_INTEGER startTime;
	QueryPerformanceCounter(&startTime);

	return (F64)startTime.QuadPart * clockFrequency;
#endif
}

Timer::Timer() : start{ 0.0 }, elapsedTime{ 0.0 }, running{ false } {}

void Timer::Start()
{
	if (!running) { start = Time::AbsoluteTime(); }
	running = true;
}

void Timer::Stop()
{
	if (running) { elapsedTime += Time::AbsoluteTime() - start; }
	running = false;
}

void Timer::Reset()
{
	start = 0.0;
	elapsedTime = 0.0;
	running = false;
}

void Timer::Restart()
{
	start = Time::AbsoluteTime();
	elapsedTime = 0.0;
	running = true;
}

F64 Timer::CurrentTime() const
{
	if (running) { return elapsedTime + (Time::AbsoluteTime() - start); }
	return elapsedTime;
}