#pragma once

#include "Defines.hpp"

class NH_API Time
{
public:
	static const F64& DeltaTime();
	static const F64& UnscaledDeltaTime();
	static const F64& FixedDeltaTime();
	static F32 FixedAlpha();

	static F64 TimeScale();
	static void SetTimeScale(F64 scale);

	static F64 MaxDeltaTime();
	static void SetMaxDeltaTime(F64 maxDt);

	static void SetFixedDeltaTime(F64 fixedDt);
	static void SetPhysicsTickRate(U32 ticksPerSecond);
	static U32 PhysicsTickRate();

	static void AccumulateFixedTime(F64 dt);
	static bool ConsumeFixedStep();
	static void ResetFixedAccumulator();

	static const F64& FrameEndTime();
	static const U32& FrameRate();
	static F64 UpTime();
	static F64 FrameUpTime();

	static F64 AbsoluteTime();
	static U64 SecondsSinceEpoch();

	static I64 CoreCounter();

private:
	static bool Initialize();
	static void Shutdown();

	static void Update();

	static F64 ClockFrequency();
	static F64 ProgramStart();

	static F64 clockFrequency;
	static F64 programStart;
	static F64 frameEndTime;
	static F64 unscaledDelta;
	static F64 delta;
	static F64 maxDeltaTime;
	static F64 timeScale;
	static F64 fixedDeltaTime;
	static F64 fixedAccumulator;
	static U32 maxFixedStepsPerFrame;
	static U32 fixedStepsThisFrame;
	static F64 frameTimer;
	static U32 frameRate;
	static U32 frameCounter;

	friend class Nihility;

	STATIC_CLASS(Time);
};

struct NH_API Timer
{
	Timer();

	void Start();
	void Stop();
	void Reset();
	void Restart();
	F64 CurrentTime() const;

private:
	F64 start;
	F64 elapsedTime;
	bool running;
};