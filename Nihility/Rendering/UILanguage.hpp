#pragma once

#include "RenderingDefines.hpp"
#include "UI.hpp"

#include "Core/Containers.hpp"
#include "Core/Function.hpp"


enum class UINodeKind : U8
{
	Container = 0,
	Panel,
	Text,
	Button,
	Input,
	Checkbox,
	Slider,
	ColorPicker,
	Scroll,
	Window,
	Section,
	Tabs,
	Tab,
	Column,
	Row
};

namespace UINodeFlags
{
	inline constexpr U32 Hidden          = 1u << 0;
	inline constexpr U32 Ghost           = 1u << 1;
	inline constexpr U32 Clip            = 1u << 2;
	inline constexpr U32 Transient       = 1u << 3;
	inline constexpr U32 Resizable       = 1u << 4;
	inline constexpr U32 HoverEffect     = 1u << 5;
	inline constexpr U32 Checked         = 1u << 6;
	inline constexpr U32 Collapsed       = 1u << 7;
	inline constexpr U32 AutoLayout      = 1u << 8;
	inline constexpr U32 WrapText        = 1u << 9;
	inline constexpr U32 AutoFitText     = 1u << 10;
	inline constexpr U32 VerticalCenter  = 1u << 11;
	inline constexpr U32 ResizeToFit     = 1u << 12;
	inline constexpr U32 StretchCross    = 1u << 13;
	inline constexpr U32 ShowScrollbar   = 1u << 14;
	inline constexpr U32 HasBg           = 1u << 15;
	inline constexpr U32 HasBorder       = 1u << 16;
	inline constexpr U32 HasRadius       = 1u << 17;
	inline constexpr U32 HasTexture      = 1u << 18;
	inline constexpr U32 HasZIndex       = 1u << 19;
	inline constexpr U32 HasAlignment    = 1u << 20;
	inline constexpr U32 HasTextColor    = 1u << 21;
	inline constexpr U32 HasCheckedColor = 1u << 22;
	inline constexpr U32 HasUnchkColor   = 1u << 23;
	inline constexpr U32 HasTrackColor   = 1u << 24;
	inline constexpr U32 HasFillColor    = 1u << 25;
	inline constexpr U32 HasKnobColor    = 1u << 26;
	inline constexpr U32 HasTabColors    = 1u << 27;
	inline constexpr U32 HasAccentColor  = 1u << 28;
	inline constexpr U32 HasMinMaxSize   = 1u << 29;
	inline constexpr U32 HideAlpha       = 1u << 30;
}

struct NH_API CompiledUINode
{
	UINodeKind kind = UINodeKind::Container;
	I32 parentIndex = -1;
	U32 idStr = U32_MAX;
	U32 primaryTextStr = U32_MAX;
	U32 flags = 0;

	UIRectDef rect{};
	U32 zIndex = 0;

	// Visuals (Panel / Button / LayoutGroup card / Window)
	Color bgColor{ 0.2f, 0.2f, 0.2f, 1.0f };
	Color borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
	F32 borderThickness = 0.0f;
	F32 cornerRadius = 0.0f;
	U32 texturePathStr = U32_MAX;
	Vector2 uvMin{ 0.0f, 0.0f };
	Vector2 uvMax{ 1.0f, 1.0f };

	// Text
	UIValue fontSize = 16_px;
	Color textColor{ 1.0f, 1.0f, 1.0f, 1.0f };
	TextAlignment textAlignment = TextAlignment::Left;
	F32 boldness = 0.5f;
	F32 minAutoFitSize = 8.0f;
	U32 fontPathStr = U32_MAX;

	// Layout Group / Scroll / Window / Section / Tabs
	F32 spacing = 6.0f;
	F32 padTop = 0.0f;
	F32 padRight = 0.0f;
	F32 padBottom = 0.0f;
	F32 padLeft = 0.0f;

	// Input / Slider / Checkbox / Tabs / Window
	U8 inputType = 0; // 0=Text, 1=Integer, 2=Float
	F32 dragSpeed = 0.0f;
	U32 hintTextStr = U32_MAX;

	F32 sliderMin = 0.0f;
	F32 sliderMax = 1.0f;
	F32 sliderValue = 0.0f;
	F32 scrollSpeed = 30.0f;
	F32 titleOrTabHeight = 28.0f;
	I32 activeTab = 0;

	Vector2 minSize{ 50.0f, 50.0f };
	Vector2 maxSize{ 100000.0f, 100000.0f };

	// Accent / Secondary widget colors
	Color accentColor{ 0.30f, 0.58f, 0.90f, 1.0f };
	Color secondaryColorA{ 0.16f, 0.16f, 0.19f, 1.0f }; // unchecked / track / inactiveTab
	Color secondaryColorB{ 0.28f, 0.56f, 0.85f, 1.0f }; // checked / fill / activeTab
	Color secondaryColorC{ 0.94f, 0.95f, 0.98f, 1.0f }; // knob

	// Actions
	U32 onClickStr = U32_MAX;
	U32 onHoverEnterStr = U32_MAX;
	U32 onHoverExitStr = U32_MAX;
	U32 onChangeStr = U32_MAX;
	U32 onSubmitStr = U32_MAX;
	U32 onToggleStr = U32_MAX;
};

struct NH_API CompiledUILayout
{
	U64 sourceHash = 0;
	Vector<String> stringTable;
	Vector<CompiledUINode> nodes;

	StringView GetString(U32 index) const
	{
		if (index >= stringTable.Size()) { return {}; }
		return stringTable[index].View();
	}

	bool Empty() const { return nodes.Empty(); }
};

struct UILayoutCacheStats
{
	U32 hits = 0;
	U32 misses = 0;
};

class NH_API UIDocument
{
public:
	UIDocument() = default;
	~UIDocument();

	UIDocument(const UIDocument&) = delete;
	UIDocument& operator=(const UIDocument&) = delete;

	UIDocument(UIDocument&& other) noexcept;
	UIDocument& operator=(UIDocument&& other) noexcept;

	bool Valid() const { return !rootEntities.Empty(); }
	Entity Root() const { return rootEntities.Empty() ? Entity{} : rootEntities[0]; }
	const Vector<Entity>& Roots() const { return rootEntities; }
	const String& VirtualPath() const { return sourceVirtualPath; }

	// O(1) lookup by #id
	Entity Get(StringView id) const;
	// Returns the inner content container for scroll/window/section/tab widgets (or the entity itself)
	Entity GetContent(StringView id) const;
	bool Has(StringView id) const;

	// Convenience runtime mutators
	void SetText(StringView id, const String& text);
	void SetHidden(StringView id, bool hidden);
	void SetPanelColor(StringView id, const Color& color);
	void SetInputText(StringView id, const String& text);
	String GetInputText(StringView id) const;
	void SetCheckbox(StringView id, bool checked);
	bool GetCheckbox(StringView id) const;
	void SetSlider(StringView id, F32 value);
	F32 GetSlider(StringView id) const;
	void SetActiveTab(StringView id, I32 tabIndex);
	void SetSectionCollapsed(StringView id, bool collapsed);

	// Register an action callback associated with this document
	void Bind(const String& actionName, Function<void()> callback);
	void SetReloadCallback(Function<void(UIDocument&)> callback);

	bool Reload();
	void Destroy();

private:
	void RegisterLive();
	void UnregisterLive();
	void DestroyEntitiesOnly();
	bool InstantiateFromCompiled(const CompiledUILayout& compiled);

	String sourceVirtualPath;
	Path resolvedSourcePath;
	Vector<Path> dependencyPaths;
	Entity parentEntity{};
	bool noSerialization = false;
	U64 lastFingerprint = 0;
	bool isRegisteredLive = false;

	Vector<Entity> rootEntities;
	Hashmap<String, Entity> namedEntities;
	Hashmap<String, Entity> contentEntities;
	Function<void(UIDocument&)> onReloadCallback;

	friend class UILayout;
};

class NH_API UILayout
{
public:
	// Parse & compile .nhui text into binary-ready CompiledUILayout
	static bool CompileSource(StringView source, const Path& sourcePath, CompiledUILayout& outLayout, Vector<Path>* outDependencies = nullptr, String* outError = nullptr);
	static bool CompileFile(const Path& sourcePath, CompiledUILayout& outLayout, Vector<Path>* outDependencies = nullptr, String* outError = nullptr);

	// Binary .nhuib serialization
	static bool SaveBinary(const Path& outputPath, const CompiledUILayout& layout);
	static bool LoadBinary(const Path& binaryPath, CompiledUILayout& outLayout, U64* outSourceHash = nullptr);
	static bool CompileFileToBinary(const Path& sourcePath, const Path& outputPath, String* outError = nullptr);

	// Cached/cooked loader (prefers cooked .nhuib in release, else cache://ui/, else compiles .nhui & caches)
	static bool LoadCompiled(StringView virtualPath, CompiledUILayout& outLayout, Vector<Path>* outDependencies = nullptr, String* outError = nullptr);

	// Instantiate a live UI tree from a .nhui / .nhuib file
	static UIDocument Load(StringView virtualPath, Entity parent = {}, bool noSerialization = true);
	static UIDocument LoadFromSource(StringView source, Entity parent = {}, bool noSerialization = true, String* outError = nullptr);

	// Scene-attached UILayoutComponent synchronization
	static void SyncLayoutComponents();
	static void ClearLayoutComponents();
	static UIDocument* GetComponentDocument(U32 entityId);
	static void SetShowLayoutsInEditor(bool show);
	static bool ShowLayoutsInEditor();

	// Hot reload & disk cache management
	static U32 PollHotReload(F64 pollIntervalSeconds = 0.25);
	static U32 ReloadAll();
	static void UnloadModuleCallbacks(void* nativeModuleHandle);
	static void ClearDiskCache();
	static UILayoutCacheStats CacheStats();

private:
	static Path GetDiskCachePath(StringView virtualPath);
	static U64 ComputeFileFingerprint(const Path& mainPath, const Vector<Path>& deps);

	static Vector<UIDocument*> liveDocuments;
	static F64 lastHotReloadPollTime;
	static UILayoutCacheStats cacheStats;

	friend class UIDocument;
	STATIC_CLASS(UILayout);
};

