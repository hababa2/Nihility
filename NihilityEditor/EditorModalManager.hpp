#pragma once

#include "Defines.hpp"
#include "Core/Function.hpp"
#include "Components/Registry.hpp"

enum class EditorModalId : U8
{
	None = 0,
	SaveScene,
	LoadScene,
	ProjectSettings,
	ExportGame,
	TilesetEditor,
	ImportAssets,
	PrefabEditor,
	PostProcess,
	InputMap,
	SceneBrowser,
	AddComponent,
	Count
};

class EditorModalManager
{
public:
	static void Initialize(Entity editorRoot);
	static void Shutdown();

	static void Register(
		EditorModalId id,
		Function<void(Entity backdrop)> buildFn,
		Function<void()> onCloseFn = {},
		bool rebuildOnResize = true
	);

	static void Open(EditorModalId id);
	static void Close();
	static void MarkDirty(EditorModalId id);
	static void OnResize();
	static void Update();

	static bool IsOpen();
	static bool IsOpen(EditorModalId id);
	static EditorModalId ActiveModal();
	static Entity Backdrop();

private:
	STATIC_CLASS(EditorModalManager);
};

