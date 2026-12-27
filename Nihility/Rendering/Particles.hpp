#pragma once

#include "Defines.hpp"
#include "Core/Containers.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Resources/AssetHash.hpp"


struct ParticleBurstDesc;

enum class ParticleShape : U32
{
	Point = 0,
	Circle = 1,
	Ring = 2,
	Box = 3
};

struct NH_API ParticleEmitter
{
	// Playback & Space
	bool enabled = true;
	bool looping = true;
	bool worldSpace = true;
	bool previewInEditor = true;
	F32 duration = 0.0f; // 0 = infinite when looping

	// Emission
	F32 rate = 20.0f; // Particles per second
	U32 burstCount = 0;
	U32 maxParticles = 256;
	U32 shape = static_cast<U32>(ParticleShape::Point); // 0=Point, 1=Circle, 2=Ring, 3=Box
	Vector2 shapeExtents{ 8.0f, 8.0f };
	Vector2 offset{ 0.0f, 0.0f };

	// Lifetime & Motion
	F32 minLifetime = 0.4f;
	F32 maxLifetime = 0.9f;
	F32 directionDeg = -90.0f;
	F32 spreadDeg = 35.0f;
	F32 minSpeed = 30.0f;
	F32 maxSpeed = 70.0f;
	Vector2 gravity{ 0.0f, 0.0f };
	F32 drag = 0.0f;
	F32 turbulence = 0.0f;
	F32 turbulenceFrequency = 2.0f;

	// Appearance & Rotation
	AssetId textureId = InvalidAssetId;
	F32 startSize = 6.0f;
	F32 endSize = 1.0f;
	F32 sizeVariance = 0.25f;
	Vector4 startColor{ 1.0f, 0.85f, 0.40f, 1.0f };
	Vector4 endColor{ 1.0f, 0.25f, 0.05f, 0.0f };
	F32 minAngularVelocity = 0.0f; // deg/s
	F32 maxAngularVelocity = 0.0f; // deg/s
	bool randomStartRotation = false;
	bool alignToVelocity = false;
	U32 zIndex = 20;

	// Tilemap Collision
	bool collideWithTiles = false;
	F32 bounciness = 0.4f;

	// Transient runtime state (not serialized)
	F32 spawnAccumulator = 0.0f;
	F32 elapsed = 0.0f;
	bool burstFired = false;
	U32 pendingManualBurst = 0;

	void Play()
	{
		enabled = true;
		elapsed = 0.0f;
		burstFired = false;
	}

	void Stop()
	{
		enabled = false;
	}

	void TriggerBurst(U32 count)
	{
		pendingManualBurst += count;
	}

	void Serialize(DataWriter& writer) const;
	void Deserialize(DataReader& reader);
};

class NH_API ParticleSystem
{
public:
	static constexpr U32 MaxGlobalParticles = 16384;

	static bool Initialize();
	static void Shutdown();
	static void Update();

	static void EmitFromEmitter(U32 entityId, const ParticleEmitter& emitter, U32 count);
	static void SpawnBurst(const ParticleBurstDesc& desc, const Vector2& worldPos, bool flipX = false);
	static void Clear();

	static U32 ActiveParticleCount();

private:
	struct Particle
	{
		Vector2 position{ 0.0f, 0.0f };
		Vector2 velocity{ 0.0f, 0.0f };
		Vector2 gravity{ 0.0f, 0.0f };
		Vector4 startColor{ 1.0f };
		Vector4 endColor{ 1.0f, 1.0f, 1.0f, 0.0f };
		F32 age = 0.0f;
		F32 lifetime = 0.5f;
		F32 startSize = 4.0f;
		F32 endSize = 1.0f;
		F32 rotation = 0.0f;
		F32 angularVelocity = 0.0f;
		F32 drag = 0.0f;
		F32 turbulence = 0.0f;
		F32 turbulenceFreq = 2.0f;
		F32 noiseSeed = 0.0f;
		F32 bounciness = 0.4f;
		AssetId textureId = InvalidAssetId;
		U32 ownerEntity = U32_MAX;
		U32 zIndex = 20;
		bool worldSpace = true;
		bool alignToVelocity = false;
		bool collideWithTiles = false;
	};

	static Vector<Particle> particles;

	STATIC_CLASS(ParticleSystem);
};

