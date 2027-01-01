#include "Components/Registry.hpp"
#include "Nihility.hpp"

#include "Core/Time.hpp"
#include "Rendering/Renderer.hpp"
#include "Resources/Scene.hpp"
#include "Resources/Resources.hpp"
#include "Physics/Tilemap.hpp"

#include "shaders/includes/ShaderTypes.h"
#include "enkiTS/TaskScheduler.h"

#undef max
#undef min

void UpdateSprites()
{
	if (SceneManager::CurrentState() == EngineState::ProjectHub) { return; }

	SparseSet<SpriteComponent>& spriteSet = Registry::GetSet<SpriteComponent>();
	std::span<SpriteComponent> sprites = spriteSet.GetDenseData();

	if (!sprites.empty())
	{
		std::span<const U32> entities = spriteSet.GetDenseEntities();
		const U32 defaultWhiteSlot = Resources::GetDefaultWhiteBindlessIndex();
		const bool isPlaying = (SceneManager::CurrentState() == EngineState::Playing);
		const F32 dt = (F32)Time::DeltaTime();

		Vector2 screenWorldMin{ 0.0f, 0.0f };
		Vector2 screenWorldSize{ (F32)Renderer::TargetRenderWidth, (F32)Renderer::TargetRenderHeight };
		Renderer::GetScreenWorldBounds(screenWorldMin, screenWorldSize);
		const Vector2 camCenter = screenWorldMin + screenWorldSize * 0.5f;

		enki::TaskSet updateTask((U32)sprites.size(), [&](enki::TaskSetPartition range, U32 threadnum)
		{
			const U32 start = static_cast<const volatile U32&>(range.start);
			const U32 end = static_cast<const volatile U32&>(range.end);
			for (U32 i = start; i < end; ++i)
			{
				U32 id = entities[i];

				Transform2D transform = Registry::GetInterpolatedTransform(id);
				if (isPlaying && Registry::HasComponent<PlayerController>(id) && Registry::GetComponent<PlayerController>(id).snapSpriteToPixel)
				{
					transform.position.x = Math::Round(transform.position.x);
					transform.position.y = Math::Round(transform.position.y);
				}
				SpriteComponent& sprite = sprites[i];

				F32 u0 = sprite.uvRect.x;
				F32 v0 = sprite.uvRect.y;
				F32 u1 = sprite.uvRect.z;
				F32 v1 = sprite.uvRect.w;
				if (sprite.flipX) { F32 tmp = u0; u0 = u1; u1 = tmp; }
				if (sprite.flipY) { F32 tmp = v0; v0 = v1; v1 = tmp; }

				SpriteData baseData{};
				baseData.color = sprite.color;
				baseData.shadowMaterial = { 0.0f, 0.0f, 0.0f, 1.0f };
				baseData.uvRect = { u0, v0, u1, v1 };
				baseData.textureIndex = (sprite.textureId == InvalidAssetId) ? defaultWhiteSlot : Resources::GetTextureBindlessIndex(sprite.textureId);
				baseData.normalTextureIndex = (sprite.normalTextureId == InvalidAssetId)
					? Renderer::InvalidBindlessIndex
					: Resources::GetTextureBindlessIndex(sprite.normalTextureId);
				baseData.zIndex = sprite.zIndex;
				baseData.castShadow = 0;

				if (Registry::HasComponent<ShadowCaster>(id))
				{
					const ShadowCaster& sc = Registry::GetComponent<ShadowCaster>(id);
					if (sc.enabled && sc.opacity > 0.001f)
					{
						baseData.castShadow = 1;
						baseData.shadowMaterial = Vector4(sc.absorption, Math::Clamp(sc.opacity, 0.0f, 1.0f));
					}
				}

				const F32 unitPx = Tilemap::UnitSize();
				const Vector2 pixelScale = transform.scale * unitPx;

				auto SubmitAt = [&](const Vector2& pos)
				{
					Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(pos, 0.0f));
					if (transform.rotation != 0.0f)
					{
						model = Matrix4::RotateRadians(model, transform.rotation, Vector3(0.0f, 0.0f, 1.0f));
					}
					model = Matrix4::Scale(model, Vector3(pixelScale, 1.0f));
					baseData.model = model;
					Renderer::SubmitSprite(baseData);
				};

				if (isPlaying && Registry::HasComponent<ParallaxLayer>(id))
				{
					ParallaxLayer& pl = Registry::GetComponent<ParallaxLayer>(id);
					pl.driftOffset += pl.autoScrollSpeed * dt;

					const Vector2 basePos = transform.position +
						camCenter * (Vector2(1.0f) - pl.scrollFactor) +
						pl.driftOffset;

					const F32 tileW = std::abs(pixelScale.x);
					const F32 tileH = std::abs(pixelScale.y);
					const bool doRepX = pl.repeatX && tileW > 1.0f;
					const bool doRepY = pl.repeatY && tileH > 1.0f;

					if (doRepX || doRepY)
					{
						I32 minIx = 0, maxIx = 0;
						I32 minIy = 0, maxIy = 0;
						if (doRepX)
						{
							minIx = (I32)std::floor((screenWorldMin.x - basePos.x) / tileW) - 1;
							maxIx = (I32)std::ceil((screenWorldMin.x + screenWorldSize.x - basePos.x) / tileW) + 1;
							if (maxIx - minIx > 16) { maxIx = minIx + 16; }
						}
						if (doRepY)
						{
							minIy = (I32)std::floor((screenWorldMin.y - basePos.y) / tileH) - 1;
							maxIy = (I32)std::ceil((screenWorldMin.y + screenWorldSize.y - basePos.y) / tileH) + 1;
							if (maxIy - minIy > 16) { maxIy = minIy + 16; }
						}
						for (I32 iy = minIy; iy <= maxIy; ++iy)
						{
							for (I32 ix = minIx; ix <= maxIx; ++ix)
							{
								SubmitAt(basePos + Vector2(ix * tileW, iy * tileH));
							}
						}
					}
					else
					{
						SubmitAt(basePos);
					}
				}
				else
				{
					SubmitAt(transform.position);
				}
			}
		});

		Nihility::scheduler.AddTaskSetToPipe(&updateTask);
		Nihility::scheduler.WaitforTask(&updateTask);
	}

	// Submit custom LightOccluder entities (shadow-only pass, never drawn to visible albedo)
	ComponentView<LightOccluder> occView = Registry::View<LightOccluder>();
	if (occView.Size() > 0)
	{
		const F32 unitPx = Tilemap::UnitSize();
		for (U32 i = 0; i < occView.Size(); ++i)
		{
			const U32 id = occView.GetEntity(i);
			const LightOccluder& occ = Registry::GetComponent<LightOccluder>(id);
			if (!occ.enabled || occ.opacity <= 0.001f) { continue; }

			const Transform2D transform = Registry::GetInterpolatedTransform(id);
			const Vector2 scaledOff = occ.offset * transform.scale * unitPx;
			Vector2 worldPos = transform.position;
			if (transform.rotation != 0.0f)
			{
				const F32 c = std::cos(transform.rotation);
				const F32 s = std::sin(transform.rotation);
				worldPos.x += scaledOff.x * c - scaledOff.y * s;
				worldPos.y += scaledOff.x * s + scaledOff.y * c;
			}
			else
			{
				worldPos += scaledOff;
			}

			const Vector2 fullSize = Vector2(
				Math::Max(1.0f, Math::Abs(occ.halfExtents.x * 2.0f * transform.scale.x * unitPx)),
				Math::Max(1.0f, Math::Abs(occ.halfExtents.y * 2.0f * transform.scale.y * unitPx))
			);

			Matrix4 model = Matrix4::Translate(Matrix4(1.0f), Vector3(worldPos, 0.0f));
			if (transform.rotation != 0.0f)
			{
				model = Matrix4::RotateRadians(model, transform.rotation, Vector3(0.0f, 0.0f, 1.0f));
			}
			model = Matrix4::Scale(model, Vector3(fullSize, 1.0f));

			SpriteData occData{};
			occData.model = model;
			occData.color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
			occData.shadowMaterial = Vector4(occ.absorption, Math::Clamp(occ.opacity, 0.0f, 1.0f));
			occData.uvRect = Vector4(0.0f, 0.0f, 1.0f, 1.0f);
			occData.textureIndex = 0u;
			occData.normalTextureIndex = Renderer::InvalidBindlessIndex;
			occData.zIndex = 0u;
			occData.castShadow = (occ.shape == LightOccluderShape::Circle) ? 3u : 2u;

			Renderer::SubmitShadowSprite(occData);
		}
	}
}

