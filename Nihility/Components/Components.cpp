#include "Components.hpp"

#include "Registry.hpp"
#include "Resources/AssetRegistry.hpp"

void CameraTarget::RemapEntities(const EntityRemapper& remapper)
{
	targetEntity = remapper.Remap(targetEntity);
}

static constexpr U32 PlayerControllerMagicV2 = 0x50435632u; // "PCV2"
static constexpr U32 PlayerControllerVersion = 2u;

void PlayerController::ResetRuntimeState()
{
	facingRight = true;
	isCrouching = false;
	isDashing = false;
	isWallSliding = false;
	wasGrounded = false;
	wasClimbing = false;
	jumpsRemaining = Math::Max(0, maxJumps + modifiers.bonusAirJumps);
	airDashesRemaining = Math::Max(0, maxAirDashes + modifiers.bonusAirDashes);
	coyoteTimer = 0.0f;
	jumpBufferTimer = 0.0f;
	dashTimer = 0.0f;
	dashCooldownTimer = 0.0f;
	inputLockTimer = 0.0f;
	dashDirection = { 1.0f, 0.0f };
	rawMoveInput = { 0.0f, 0.0f };
	jumpPressedThisStep = false;
	jumpReleasedThisStep = false;
	dashPressedThisStep = false;
	crouchHeldThisStep = false;
	colliderBaselineCaptured = false;
}

F32 PlayerController::ComputeJumpSpeedPx(F32 unitPx, F32 heightMultiplier) const
{
	const F32 gPx = Math::Max(0.01f, gravity * Math::Max(0.01f, modifiers.gravityMultiplier)) * unitPx;
	const F32 hPx = Math::Max(0.0f, jumpHeight * Math::Max(0.0f, modifiers.jumpHeightMultiplier) * Math::Max(0.0f, heightMultiplier)) * unitPx;
	return Math::Sqrt(2.0f * gPx * hPx);
}

void PlayerController::Serialize(DataWriter& writer) const
{
	writer.Write(PlayerControllerMagicV2);
	writer.Write(PlayerControllerVersion);

	writer.Write(maxSpeed);
	writer.Write(accelerationTime);
	writer.Write(decelerationTime);
	writer.Write(airAccelerationFactor);
	writer.Write(airDecelerationFactor);
	writer.Write(turnaroundMultiplier);
	writer.Write(snapSpriteToPixel);

	writer.Write(enableJump);
	writer.Write(jumpHeight);
	writer.Write(maxJumps);
	writer.Write(airJumpHeightMultiplier);
	writer.Write(gravity);
	writer.Write(descendingGravityFactor);
	writer.Write(terminalVelocity);

	writer.Write(enableVariableJump);
	writer.Write(jumpCutMultiplier);

	writer.Write(enableApexHang);
	writer.Write(apexVelocityThreshold);
	writer.Write(apexGravityFactor);

	writer.Write(coyoteTime);
	writer.Write(jumpBufferTime);

	writer.Write(enableCornerCorrection);
	writer.Write(cornerCorrectionDistance);

	writer.Write(enableCrouch);
	writer.Write(crouchSpeedMultiplier);
	writer.Write(crouchColliderHeightScale);

	writer.Write(enableDash);
	writer.Write(dashSpeedMultiplier);
	writer.Write(dashDuration);
	writer.Write(dashCooldown);
	writer.Write(maxAirDashes);
	writer.Write(dashGravityScale);
	writer.Write(dashAllowVertical);
	writer.Write(dashEndVelocityFactor);

	writer.Write(enableWallSlide);
	writer.Write(wallSlideSpeed);
	writer.Write(enableWallJump);
	writer.Write(wallJumpForce);
	writer.Write(wallJumpLockTime);

	writer.Write(enableClimbing);
	writer.Write(climbSpeed);
	writer.Write(enableDropThrough);
	writer.Write(enableSwimming);
	writer.Write(spawnPosition);

	writer.Write(moveHorizontalAxis);
	writer.Write(moveVerticalAxis);
	writer.Write(jumpAction);
	writer.Write(dashAction);
	writer.Write(crouchAction);
}

void PlayerController::Deserialize(DataReader& reader)
{
	*this = PlayerController{};

	const U64 totalBytes = static_cast<U64>(reader.Size());
	constexpr U64 LegacyV1Size = sizeof(F32) * 6 + sizeof(Vector2);

	if (totalBytes == LegacyV1Size)
	{
		F32 legacyMoveSpeed = 0.0f;
		F32 legacyJumpForce = 0.0f;
		F32 legacyCoyoteTimer = 0.0f;
		F32 legacyJumpBufferTimer = 0.0f;
		reader.Read(legacyMoveSpeed);
		reader.Read(legacyJumpForce);
		reader.Read(coyoteTime);
		reader.Read(legacyCoyoteTimer);
		reader.Read(jumpBufferTime);
		reader.Read(legacyJumpBufferTimer);
		reader.Read(spawnPosition);
		ResetRuntimeState();
		return;
	}

	if (reader.Position() + sizeof(U32) * 2 > totalBytes)
	{
		ResetRuntimeState();
		return;
	}

	U32 magic = 0;
	U32 version = 0;
	reader.Read(magic);
	reader.Read(version);
	if (magic != PlayerControllerMagicV2 || version < 2u)
	{
		ResetRuntimeState();
		return;
	}

	reader.Read(maxSpeed);
	reader.Read(accelerationTime);
	reader.Read(decelerationTime);
	reader.Read(airAccelerationFactor);
	reader.Read(airDecelerationFactor);
	reader.Read(turnaroundMultiplier);
	reader.Read(snapSpriteToPixel);

	reader.Read(enableJump);
	reader.Read(jumpHeight);
	reader.Read(maxJumps);
	reader.Read(airJumpHeightMultiplier);
	reader.Read(gravity);
	reader.Read(descendingGravityFactor);
	reader.Read(terminalVelocity);

	reader.Read(enableVariableJump);
	reader.Read(jumpCutMultiplier);

	reader.Read(enableApexHang);
	reader.Read(apexVelocityThreshold);
	reader.Read(apexGravityFactor);

	reader.Read(coyoteTime);
	reader.Read(jumpBufferTime);

	reader.Read(enableCornerCorrection);
	reader.Read(cornerCorrectionDistance);

	reader.Read(enableCrouch);
	reader.Read(crouchSpeedMultiplier);
	reader.Read(crouchColliderHeightScale);

	reader.Read(enableDash);
	reader.Read(dashSpeedMultiplier);
	reader.Read(dashDuration);
	reader.Read(dashCooldown);
	reader.Read(maxAirDashes);
	reader.Read(dashGravityScale);
	reader.Read(dashAllowVertical);
	reader.Read(dashEndVelocityFactor);

	reader.Read(enableWallSlide);
	reader.Read(wallSlideSpeed);
	reader.Read(enableWallJump);
	reader.Read(wallJumpForce);
	reader.Read(wallJumpLockTime);

	reader.Read(enableClimbing);
	reader.Read(climbSpeed);
	reader.Read(enableDropThrough);
	reader.Read(enableSwimming);
	reader.Read(spawnPosition);

	if (reader.Position() < totalBytes) { reader.Read(moveHorizontalAxis); }
	if (reader.Position() < totalBytes) { reader.Read(moveVerticalAxis); }
	if (reader.Position() < totalBytes) { reader.Read(jumpAction); }
	if (reader.Position() < totalBytes) { reader.Read(dashAction); }
	if (reader.Position() < totalBytes) { reader.Read(crouchAction); }

	ResetRuntimeState();
}

void EntityHierarchy::Serialize(DataWriter& writer) const
{
	writer.Write(parent);
	writer.Write(static_cast<U32>(children.Size()));
	for (U32 childId : children)
	{
		writer.Write(childId);
	}
	writer.Write(sortOrder);
}

void EntityHierarchy::Deserialize(DataReader& reader)
{
	parent = U32_MAX;
	children.Clear();
	sortOrder = 0;
	if (reader.Position() + sizeof(U32) > static_cast<U64>(reader.Size())) { return; }
	reader.Read(parent);

	if (reader.Position() + sizeof(U32) > static_cast<U64>(reader.Size())) { return; }
	U32 count = 0;
	reader.Read(count);
	children.Reserve(count);
	for (U32 i = 0; i < count; ++i)
	{
		if (reader.Position() + sizeof(U32) > static_cast<U64>(reader.Size())) { break; }
		U32 childId = U32_MAX;
		reader.Read(childId);
		children.Push(childId);
	}

	if (reader.Position() + sizeof(I32) <= static_cast<U64>(reader.Size()))
	{
		reader.Read(sortOrder);
	}
}

void EntityHierarchy::RemapEntities(const EntityRemapper& remapper)
{
	parent = remapper.Remap(parent);
	Vector<U32> remapped;
	remapped.Reserve(children.Size());
	for (U32 oldChild : children)
	{
		U32 liveChild = remapper.Remap(oldChild);
		if (liveChild != U32_MAX)
		{
			remapped.Push(liveChild);
		}
	}
	children = Move(remapped);
}

String PrefabInstance::MakeFieldKey(StringView componentName, StringView fieldName)
{
	return String(FORMAT, componentName, ".", fieldName);
}

bool PrefabInstance::IsFieldOverridden(StringView componentName, StringView fieldName) const
{
	String key = MakeFieldKey(componentName, fieldName);
	for (const String& entry : overriddenFields)
	{
		if (entry == key) { return true; }
	}
	return false;
}

void PrefabInstance::MarkFieldOverridden(StringView componentName, StringView fieldName)
{
	String key = MakeFieldKey(componentName, fieldName);
	for (const String& entry : overriddenFields)
	{
		if (entry == key) { return; }
	}
	overriddenFields.Push(Move(key));
}

void PrefabInstance::ClearFieldOverride(StringView componentName, StringView fieldName)
{
	String key = MakeFieldKey(componentName, fieldName);
	overriddenFields.RemoveAll([&key](const String& entry) { return entry == key; });
}

bool PrefabInstance::IsComponentRemoved(StringView componentName) const
{
	for (const String& entry : removedComponents)
	{
		if (entry == componentName) { return true; }
	}
	return false;
}

void PrefabInstance::MarkComponentRemoved(StringView componentName)
{
	for (const String& entry : removedComponents)
	{
		if (entry == componentName) { return; }
	}
	removedComponents.Push(String(componentName));

	String prefix = String(componentName) + ".";
	overriddenFields.RemoveAll([&prefix](const String& entry) { return entry.StartsWith(prefix); });
}

void PrefabInstance::ClearComponentRemoved(StringView componentName)
{
	removedComponents.RemoveAll([componentName](const String& entry) { return entry == componentName; });
}

bool PrefabInstance::IsComponentAdded(StringView componentName) const
{
	for (const String& entry : addedComponents)
	{
		if (entry == componentName) { return true; }
	}
	return false;
}

void PrefabInstance::MarkComponentAdded(StringView componentName)
{
	for (const String& entry : addedComponents)
	{
		if (entry == componentName) { return; }
	}
	addedComponents.Push(String(componentName));
}

void PrefabInstance::ClearComponentAdded(StringView componentName)
{
	addedComponents.RemoveAll([componentName](const String& entry) { return entry == componentName; });
}

bool PrefabInstance::HasAnyOverrides() const
{
	return !overriddenFields.Empty() || !removedComponents.Empty() || !addedComponents.Empty();
}

void PrefabInstance::ClearAllOverrides()
{
	overriddenFields.Clear();
	removedComponents.Clear();
	addedComponents.Clear();
}

void PrefabInstance::Serialize(DataWriter& writer) const
{
	writer.Write(prefabId);

	auto WriteVec = [&](const Vector<String>& vec)
	{
		writer.Write((U32)vec.Size());
		for (const String& s : vec)
		{
			writer.Write(s);
		}
	};

	WriteVec(overriddenFields);
	WriteVec(removedComponents);
	WriteVec(addedComponents);
}

void PrefabInstance::Deserialize(DataReader& reader)
{
	reader.Read(prefabId);

	auto ReadVec = [&](Vector<String>& vec)
	{
		vec.Clear();
		U32 count = 0;
		reader.Read(count);
		vec.Reserve(count);
		for (U32 i = 0; i < count; ++i)
		{
			String s;
			reader.Read(s);
			vec.Push(Move(s));
		}
	};

	ReadVec(overriddenFields);
	ReadVec(removedComponents);
	ReadVec(addedComponents);
}

void UILayoutComponent::Serialize(DataWriter& writer) const
{
	String pathToWrite = layoutPath;
	if (layoutId != InvalidAssetId)
	{
		String vPath = AssetRegistry::GetVirtualPath(layoutId);
		if (!vPath.Empty()) { pathToWrite = Move(vPath); }
	}
	writer.Write(layoutId);
	writer.Write(pathToWrite);
	writer.Write(visible);
	writer.Write(loadInEditor);
	writer.Write(zOrderOffset);
}

void UILayoutComponent::Deserialize(DataReader& reader)
{
	*this = UILayoutComponent{};
	reader.Read(layoutId);
	reader.Read(layoutPath);
	reader.Read(visible);
	reader.Read(loadInEditor);
	reader.Read(zOrderOffset);
}