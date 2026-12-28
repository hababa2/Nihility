#include "Particles.hpp"

#include "Nihility.hpp"
#include "Core/Time.hpp"
#include "Core/Logger.hpp"
#include "Components/Registry.hpp"
#include "Physics/Tilemap.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Resources.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Animation.hpp"

#include "../Assets/shaders/includes/ShaderTypes.h"
#include "enkiTS/TaskScheduler.h"

#include <cmath>

Vector<ParticleSystem::Particle> ParticleSystem::particles{};

namespace
{
	Vector2 Rotate2D(const Vector2& v, F32 rad)
	{
		if (std::abs(rad) < 1e-6f) { return v; }
		const F32 c = std::cos(rad);
		const F32 s = std::sin(rad);
		return { v.x * c - v.y * s, v.x * s + v.y * c };
	}

	Vector2 SampleShapeOffset(const ParticleEmitter& em)
	{
		const ParticleShape sh = static_cast<ParticleShape>(em.shape % 4u);
		switch (sh)
		{
		case ParticleShape::Circle:
		{
			const Vector2 pt = Random::InUnitCircle();
			return { pt.x * em.shapeExtents.x, pt.y * em.shapeExtents.y };
		}
		case ParticleShape::Ring:
		{
			const Vector2 pt = Random::OnUnitCircle();
			return { pt.x * em.shapeExtents.x, pt.y * em.shapeExtents.y };
		}
		case ParticleShape::Box:
		{
			return Random::InBox(em.shapeExtents);
		}
		case ParticleShape::Point:
		default:
			return { 0.0f, 0.0f };
		}
	}

	bool IsTileSolidAt(const Vector2& worldPos)
	{
		const F32 unitPx = Tilemap::UnitSize();
		const I32 tx = static_cast<I32>(std::floor(worldPos.x / unitPx));
		const I32 ty = static_cast<I32>(std::floor(worldPos.y / unitPx));
		const CollisionType col = static_cast<CollisionType>(Tilemap::GetTileCollision(tx, ty));
		return col == CollisionType::Solid || col == CollisionType::Slippery;
	}
}

void ParticleEmitter::Serialize(DataWriter& writer) const
{
	writer.Write(enabled);
	writer.Write(looping);
	writer.Write(worldSpace);
	writer.Write(previewInEditor);
	writer.Write(duration);

	writer.Write(rate);
	writer.Write(burstCount);
	writer.Write(maxParticles);
	writer.Write(shape);
	writer.Write(shapeExtents);
	writer.Write(offset);

	writer.Write(minLifetime);
	writer.Write(maxLifetime);
	writer.Write(directionDeg);
	writer.Write(spreadDeg);
	writer.Write(minSpeed);
	writer.Write(maxSpeed);
	writer.Write(gravity);
	writer.Write(drag);
	writer.Write(turbulence);
	writer.Write(turbulenceFrequency);

	writer.Write(textureId);
	writer.Write(startSize);
	writer.Write(endSize);
	writer.Write(sizeVariance);
	writer.Write(startColor);
	writer.Write(endColor);
	writer.Write(minAngularVelocity);
	writer.Write(maxAngularVelocity);
	writer.Write(randomStartRotation);
	writer.Write(alignToVelocity);
	writer.Write(zIndex);

	writer.Write(collideWithTiles);
	writer.Write(bounciness);
}

void ParticleEmitter::Deserialize(DataReader& reader)
{
	reader.Read(enabled);
	reader.Read(looping);
	reader.Read(worldSpace);
	reader.Read(previewInEditor);
	reader.Read(duration);

	reader.Read(rate);
	reader.Read(burstCount);
	reader.Read(maxParticles);
	reader.Read(shape);
	reader.Read(shapeExtents);
	reader.Read(offset);

	reader.Read(minLifetime);
	reader.Read(maxLifetime);
	reader.Read(directionDeg);
	reader.Read(spreadDeg);
	reader.Read(minSpeed);
	reader.Read(maxSpeed);
	reader.Read(gravity);
	reader.Read(drag);
	reader.Read(turbulence);
	reader.Read(turbulenceFrequency);

	reader.Read(textureId);
	reader.Read(startSize);
	reader.Read(endSize);
	reader.Read(sizeVariance);
	reader.Read(startColor);
	reader.Read(endColor);
	reader.Read(minAngularVelocity);
	reader.Read(maxAngularVelocity);
	reader.Read(randomStartRotation);
	reader.Read(alignToVelocity);
	reader.Read(zIndex);

	reader.Read(collideWithTiles);
	reader.Read(bounciness);

	spawnAccumulator = 0.0f;
	elapsed = 0.0f;
	burstFired = false;
	pendingManualBurst = 0;

	if (textureId != InvalidAssetId)
	{
		Resources::Load<Texture>(textureId);
	}
}

bool ParticleSystem::Initialize()
{
	Logger::Trace("Initializing Particle System...");
	particles.Reserve(4096);

	Registry::ReflectComponent<ParticleEmitter>("ParticleEmitter", "Particle Emitter", "Rendering")
		.Field("enabled", "Enabled", &ParticleEmitter::enabled)
		.Field("looping", "Looping", &ParticleEmitter::looping)
		.Field("worldSpace", "World Space", &ParticleEmitter::worldSpace)
		.Field("previewInEditor", "Editor Preview", &ParticleEmitter::previewInEditor)
		.Field("duration", "Duration (s)", &ParticleEmitter::duration, 0.0f, 30.0f, 0.1f)
		.Field("rate", "Emit Rate (/s)", &ParticleEmitter::rate, 0.0f, 500.0f, 1.0f)
		.Field("burstCount", "Initial Burst", &ParticleEmitter::burstCount)
		.Field("maxParticles", "Max Particles", &ParticleEmitter::maxParticles)
		.Field("shape", "Shape (0Pt/1Cir/2Rng/3Box)", &ParticleEmitter::shape)
		.Field("shapeExtents", "Shape Extents", &ParticleEmitter::shapeExtents)
		.Field("offset", "Spawn Offset", &ParticleEmitter::offset)
		.Field("minLifetime", "Min Life (s)", &ParticleEmitter::minLifetime, 0.05f, 20.0f, 0.05f)
		.Field("maxLifetime", "Max Life (s)", &ParticleEmitter::maxLifetime, 0.05f, 20.0f, 0.05f)
		.Field("directionDeg", "Direction (deg)", &ParticleEmitter::directionDeg, -360.0f, 360.0f, 5.0f)
		.Field("spreadDeg", "Spread (deg)", &ParticleEmitter::spreadDeg, 0.0f, 360.0f, 5.0f)
		.Field("minSpeed", "Min Speed", &ParticleEmitter::minSpeed, 0.0f, 1000.0f, 5.0f)
		.Field("maxSpeed", "Max Speed", &ParticleEmitter::maxSpeed, 0.0f, 1000.0f, 5.0f)
		.Field("gravity", "Gravity", &ParticleEmitter::gravity)
		.Field("drag", "Drag", &ParticleEmitter::drag, 0.0f, 15.0f, 0.1f)
		.Field("turbulence", "Turbulence", &ParticleEmitter::turbulence, 0.0f, 500.0f, 5.0f)
		.Field("turbulenceFrequency", "Turb Freq (Hz)", &ParticleEmitter::turbulenceFrequency, 0.1f, 20.0f, 0.2f)
		.Field("textureId", "Texture", &ParticleEmitter::textureId, FieldType::AssetTexture)
		.Field("startSize", "Start Size", &ParticleEmitter::startSize, 0.5f, 128.0f, 0.5f)
		.Field("endSize", "End Size", &ParticleEmitter::endSize, 0.0f, 128.0f, 0.5f)
		.Field("sizeVariance", "Size Variance", &ParticleEmitter::sizeVariance, 0.0f, 1.0f, 0.05f)
		.Field("startColor", "Start Color", &ParticleEmitter::startColor, FieldType::Color4)
		.Field("endColor", "End Color", &ParticleEmitter::endColor, FieldType::Color4)
		.Field("minAngularVelocity", "Min Spin (deg/s)", &ParticleEmitter::minAngularVelocity, -720.0f, 720.0f, 10.0f)
		.Field("maxAngularVelocity", "Max Spin (deg/s)", &ParticleEmitter::maxAngularVelocity, -720.0f, 720.0f, 10.0f)
		.Field("randomStartRotation", "Random Start Rot", &ParticleEmitter::randomStartRotation)
		.Field("alignToVelocity", "Align To Velocity", &ParticleEmitter::alignToVelocity)
		.Field("zIndex", "Z-Index", &ParticleEmitter::zIndex)
		.Field("collideWithTiles", "Tile Collision", &ParticleEmitter::collideWithTiles)
		.Field("bounciness", "Bounciness", &ParticleEmitter::bounciness, 0.0f, 1.0f, 0.05f);

	Registry::RegisterComponentUpdate("Particles", Update, { "Camera" }, true);
	return true;
}

void ParticleSystem::Shutdown()
{
	particles.Clear();
}

void ParticleSystem::Clear()
{
	particles.Clear();
}

U32 ParticleSystem::ActiveParticleCount()
{
	return static_cast<U32>(particles.Size());
}

void ParticleSystem::EmitFromEmitter(U32 entityId, const ParticleEmitter& em, U32 count)
{
	if (count == 0 || !Registry::IsAlive(entityId)) { return; }

	const Transform2D worldT = Registry::GetWorldTransform(entityId);
	const F32 halfSpread = em.spreadDeg * 0.5f;

	for (U32 i = 0; i < count; ++i)
	{
		if (particles.Size() >= MaxGlobalParticles) { break; }

		const Vector2 shapeOff = SampleShapeOffset(em);
		const Vector2 localSpawn = em.offset + shapeOff;
		const F32 angleRad = Math::DegreesToRadians(em.directionDeg + Random::FloatSigned() * halfSpread) + worldT.rotation;
		const F32 speed = Random::Range(em.minSpeed, em.maxSpeed);
		const F32 life = Math::Max(0.05f, Random::Range(em.minLifetime, em.maxLifetime));
		const F32 szVar = 1.0f + Random::FloatSigned() * Math::Clamp(em.sizeVariance, 0.0f, 0.95f);

		Particle p{};
		p.position = em.worldSpace ? (worldT.position + Rotate2D(localSpawn, worldT.rotation)) : localSpawn;
		p.velocity = { std::cos(angleRad) * speed, std::sin(angleRad) * speed };
		p.gravity = em.gravity;
		p.startColor = em.startColor;
		p.endColor = em.endColor;
		p.age = 0.0f;
		p.lifetime = life;
		p.startSize = Math::Max(0.5f, em.startSize * szVar);
		p.endSize = Math::Max(0.0f, em.endSize * szVar);
		p.rotation = em.randomStartRotation ? Random::AngleRad() : 0.0f;
		p.angularVelocity = Math::DegreesToRadians(Random::Range(em.minAngularVelocity, em.maxAngularVelocity));
		p.drag = Math::Max(0.0f, em.drag);
		p.turbulence = Math::Max(0.0f, em.turbulence);
		p.turbulenceFreq = Math::Max(0.05f, em.turbulenceFrequency);
		p.noiseSeed = Random::Float01() * 1000.0f;
		p.bounciness = Math::Clamp(em.bounciness, 0.0f, 1.0f);
		p.textureId = em.textureId;
		p.ownerEntity = entityId;
		p.zIndex = em.zIndex;
		p.worldSpace = em.worldSpace;
		p.alignToVelocity = em.alignToVelocity;
		p.collideWithTiles = em.collideWithTiles;

		particles.Push(p);
	}
}

void ParticleSystem::SpawnBurst(const ParticleBurstDesc& desc, const Vector2& worldPos, bool flipX)
{
	const U32 count = Math::Clamp(desc.count, 1u, 256u);
	Vector2 off = desc.offset;
	if (flipX) { off.x = -off.x; }

	F32 baseDir = desc.directionDeg;
	if (flipX) { baseDir = 180.0f - baseDir; }
	const F32 halfSpread = desc.spreadDeg * 0.5f;

	for (U32 i = 0; i < count; ++i)
	{
		if (particles.Size() >= MaxGlobalParticles) { break; }

		const F32 angleRad = Math::DegreesToRadians(baseDir + Random::FloatSigned() * halfSpread);
		const F32 spd = desc.speed * Random::Range(0.55f, 1.25f);
		const F32 life = Math::Max(0.05f, desc.lifetime * Random::Range(0.75f, 1.25f));

		Particle p{};
		p.position = worldPos + off + Random::InBox({ 2.0f, 2.0f });
		p.velocity = { std::cos(angleRad) * spd, std::sin(angleRad) * spd };
		p.gravity = { 0.0f, desc.gravity };
		p.startColor = desc.startColor;
		p.endColor = desc.endColor;
		p.age = 0.0f;
		p.lifetime = life;
		p.startSize = Math::Max(1.0f, desc.size);
		p.endSize = Math::Max(0.0f, desc.endSize);
		p.zIndex = desc.zIndex;
		p.worldSpace = true;

		particles.Push(p);
	}
}

void ParticleSystem::Update()
{
	const EngineState engState = SceneManager::CurrentState();
	if (engState == EngineState::ProjectHub) { return; }

	const bool isEditor = (engState == EngineState::Editor);
	const bool isPlaying = (engState == EngineState::Playing);
	const F32 dt = isPlaying
		? Math::Min(static_cast<F32>(Time::DeltaTime()), 0.1f)
		: (isEditor ? Math::Min(static_cast<F32>(Time::UnscaledDeltaTime()), 0.1f) : 0.0f);

	// 1. Update emitters and spawn new particles
	if (dt > 0.0f)
	{
		ComponentView<ParticleEmitter> view = Registry::View<ParticleEmitter>();
		for (U32 i = 0; i < view.Size(); ++i)
		{
			const U32 id = view.GetEntity(i);
			if (!Registry::IsAlive(id)) { continue; }

			ParticleEmitter& em = Registry::GetComponent<ParticleEmitter>(id);
			if (!em.enabled) { continue; }
			if (isEditor && !em.previewInEditor) { continue; }

			if (em.pendingManualBurst > 0)
			{
				const U32 burst = Math::Min(em.pendingManualBurst, em.maxParticles);
				em.pendingManualBurst = 0;
				EmitFromEmitter(id, em, burst);
			}

			if (em.burstCount > 0 && !em.burstFired)
			{
				em.burstFired = true;
				EmitFromEmitter(id, em, Math::Min(em.burstCount, em.maxParticles));
			}

			em.elapsed += dt;
			if (!em.looping && em.duration > 0.0f && em.elapsed >= em.duration)
			{
				em.enabled = false;
				continue;
			}
			if (em.looping && em.duration > 0.0f && em.elapsed >= em.duration)
			{
				em.elapsed = std::fmod(em.elapsed, em.duration);
				em.burstFired = false;
			}

			if (em.rate > 0.0f)
			{
				em.spawnAccumulator += em.rate * dt;
				const U32 toSpawn = static_cast<U32>(em.spawnAccumulator);
				if (toSpawn > 0)
				{
					em.spawnAccumulator -= static_cast<F32>(toSpawn);
					const U32 clampedSpawn = Math::Min(toSpawn, Math::Max(1u, em.maxParticles));
					EmitFromEmitter(id, em, clampedSpawn);
				}
			}
		}
	}

	if (particles.Empty()) { return; }

	// 2. Simulate & submit all live particles (parallelized via enkiTS for large particle counts)
	const U32 whiteSlot = Resources::GetDefaultWhiteBindlessIndex();
	const U32 totalCount = static_cast<U32>(particles.Size());

	auto StepParticle = [&](Particle& p)
	{
		if (dt > 0.0f)
		{
			p.age += dt;
			if (p.age >= p.lifetime) { return; }

			p.velocity += p.gravity * dt;

			if (p.turbulence > 0.001f)
			{
				const F32 nt = p.age * p.turbulenceFreq + p.noiseSeed;
				p.velocity.x += Noise::Simplex(nt, 17u) * p.turbulence * dt;
				p.velocity.y += Noise::Simplex(nt, 53u) * p.turbulence * dt;
			}

			if (p.drag > 0.001f)
			{
				p.velocity *= std::exp(-p.drag * dt);
			}

			if (p.collideWithTiles && p.worldSpace)
			{
				const Vector2 nextX{ p.position.x + p.velocity.x * dt, p.position.y };
				if (IsTileSolidAt(nextX))
				{
					p.velocity.x = -p.velocity.x * p.bounciness;
				}
				else
				{
					p.position.x = nextX.x;
				}

				const Vector2 nextY{ p.position.x, p.position.y + p.velocity.y * dt };
				if (IsTileSolidAt(nextY))
				{
					p.velocity.y = -p.velocity.y * p.bounciness;
					p.velocity.x *= (0.7f + 0.3f * p.bounciness);
				}
				else
				{
					p.position.y = nextY.y;
				}
			}
			else
			{
				p.position += p.velocity * dt;
			}

			p.rotation += p.angularVelocity * dt;
		}

		const F32 t = Math::Clamp(p.age / p.lifetime, 0.0f, 1.0f);
		const F32 sz = Math::Mix(p.startSize, p.endSize, t);
		const Vector4 col = Math::Mix(p.startColor, p.endColor, t);

		if (sz > 0.05f && col.w > 0.01f)
		{
			Vector2 renderPos = p.position;
			if (!p.worldSpace && p.ownerEntity != U32_MAX && Registry::IsAlive(p.ownerEntity))
			{
				const Transform2D ownerWorld = Registry::GetInterpolatedTransform(p.ownerEntity);
				renderPos = ownerWorld.position + Rotate2D(p.position, ownerWorld.rotation);
			}

			F32 rot = p.rotation;
			if (p.alignToVelocity && Math::Dot(p.velocity, p.velocity) > 1e-4f)
			{
				rot = std::atan2(p.velocity.y, p.velocity.x);
			}

			Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(renderPos, 0.0f));
			if (std::abs(rot) > 1e-5f)
			{
				model = Matrix4::RotateRadians(model, rot, Vector3(0.0f, 0.0f, 1.0f));
			}
			model = Matrix4::Scale(model, Vector3(sz, sz, 1.0f));

			U32 texSlot = whiteSlot;
			if (p.textureId != InvalidAssetId)
			{
				const U32 slot = Resources::GetTextureBindlessIndex(p.textureId);
				if (slot != Renderer::InvalidBindlessIndex) { texSlot = slot; }
			}

			SpriteData sd{};
			sd.model = model;
			sd.color = col;
			sd.shadowMaterial = { 0.0f, 0.0f, 0.0f, 0.0f };
			sd.uvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
			sd.textureIndex = texSlot;
			sd.normalTextureIndex = Renderer::InvalidBindlessIndex;
			sd.zIndex = p.zIndex;
			sd.castShadow = 0;
			Renderer::SubmitSprite(sd);
		}
	};

	if (totalCount >= 256u)
	{
		enki::TaskSet particleTask(totalCount, [&](enki::TaskSetPartition range, U32)
		{
			const U32 start = static_cast<const volatile U32&>(range.start);
			const U32 end = static_cast<const volatile U32&>(range.end);
			for (U32 i = start; i < end; ++i)
			{
				StepParticle(particles[i]);
			}
		});
		Nihility::scheduler.AddTaskSetToPipe(&particleTask);
		Nihility::scheduler.WaitforTask(&particleTask);
	}
	else
	{
		for (U32 i = 0; i < totalCount; ++i)
		{
			StepParticle(particles[i]);
		}
	}

	// Compact expired particles in one fast linear pass
	if (dt > 0.0f)
	{
		for (U64 i = 0; i < particles.Size(); )
		{
			if (particles[i].age >= particles[i].lifetime)
			{
				particles.RemoveSwap(i);
			}
			else
			{
				++i;
			}
		}
	}
}

