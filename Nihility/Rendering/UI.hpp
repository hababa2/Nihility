#pragma once

#include "Defines.hpp"

#include "Shader.hpp"
#include "Buffer.hpp"
#include "Core/Color.hpp"
#include "Core/Function.hpp"
#include "Core/Containers.hpp"
#include "Components/Registry.hpp"
#include "Resources/Resources.hpp"


#undef CreateWindow

enum class NH_API TextAlignment
{
	Left,
	Center,
	Right
};

enum class UIDrawType
{
	None,
	Panel,
	Text
};

enum class UIUnit : U8
{
	Pixel,			// Absolute physical pixels
	Percent,		// 1 percent of the parent's matching axis
	ParentWidth,	// 1 percent of the parent's width
	ParentHeight,	// 1 percent of the parent's height
	ParentMin,		// 1 percent of the parent's smaller dimension
	ParentMax,		// 1 percent of the parent's larger dimension
	ViewportWidth,	// 1 percent of the OS window's width
	ViewportHeight,	// 1 percent of the OS window's height
	ViewportMin,	// 1 percent of the OS window's smaller dimension
	ViewportMax,	// 1 percent of the OS window's larger dimension
	Inch,			// Physical screen inches
	Centimeters,	// Physical screen centimeters
	Millimeters,	// Physical screen millimeters
	Em,				// Relative to the parent element's font size
	Rem,			// Relative to the root OS window's font size
};

struct UIValue
{
	constexpr UIValue() : value(0.0f), unit(UIUnit::Pixel) {}
	constexpr UIValue(F32 value) : value(value), unit(UIUnit::Pixel) {}
	constexpr UIValue(F32 value, UIUnit unit) : value(value), unit(unit) {}

	constexpr UIValue& operator-() { value = -value; return *this; }

	F32 value = 0.0f;
	UIUnit unit = UIUnit::Pixel;
};

constexpr UIValue operator"" _px(LF64 value) { return { (F32)value, UIUnit::Pixel }; } // Absolute physical pixels
constexpr UIValue operator"" _per(LF64 value) { return { (F32)value, UIUnit::Percent }; } // 1 percent of the parent's matching axis
constexpr UIValue operator"" _pw(LF64 value) { return { (F32)value, UIUnit::ParentWidth }; } // 1 percent of the parent's width
constexpr UIValue operator"" _ph(LF64 value) { return { (F32)value, UIUnit::ParentHeight }; } // 1 percent of the parent's height
constexpr UIValue operator"" _pmin(LF64 value) { return { (F32)value, UIUnit::ParentMin }; } // 1 percent of the parent's smaller dimension
constexpr UIValue operator"" _pmax(LF64 value) { return { (F32)value, UIUnit::ParentMax }; } // 1 percent of the parent's larger dimension
constexpr UIValue operator"" _vw(LF64 value) { return { (F32)value, UIUnit::ViewportWidth }; } // 1 percent of the OS window's width
constexpr UIValue operator"" _vh(LF64 value) { return { (F32)value, UIUnit::ViewportHeight }; } // 1 percent of the OS window's height
constexpr UIValue operator"" _vmin(LF64 value) { return { (F32)value, UIUnit::ViewportMin }; } // 1 percent of the OS window's smaller dimension
constexpr UIValue operator"" _vmax(LF64 value) { return { (F32)value, UIUnit::ViewportMax }; } // 1 percent of the OS window's larger dimension
constexpr UIValue operator"" _in(LF64 value) { return { (F32)value, UIUnit::Inch }; } // Physical screen inches
constexpr UIValue operator"" _cm(LF64 value) { return { (F32)value, UIUnit::Centimeters }; } // Physical screen centimeters
constexpr UIValue operator"" _mm(LF64 value) { return { (F32)value, UIUnit::Millimeters }; } // Physical screen millimeters
constexpr UIValue operator"" _em(LF64 value) { return { (F32)value, UIUnit::Em }; } // Relative to the parent element's font size
constexpr UIValue operator"" _rem(LF64 value) { return { (F32)value, UIUnit::Rem }; } // Relative to the root OS window's font size

constexpr UIValue operator"" _px(U64 value) { return { (F32)value, UIUnit::Pixel }; } // Absolute physical pixels
constexpr UIValue operator"" _per(U64 value) { return { (F32)value, UIUnit::Percent }; } // 1 percent of the parent's matching axis
constexpr UIValue operator"" _pw(U64 value) { return { (F32)value, UIUnit::ParentWidth }; } // 1 percent of the parent's width
constexpr UIValue operator"" _ph(U64 value) { return { (F32)value, UIUnit::ParentHeight }; } // 1 percent of the parent's height
constexpr UIValue operator"" _pmin(U64 value) { return { (F32)value, UIUnit::ParentMin }; } // 1 percent of the parent's smaller dimension
constexpr UIValue operator"" _pmax(U64 value) { return { (F32)value, UIUnit::ParentMax }; } // 1 percent of the parent's larger dimension
constexpr UIValue operator"" _vw(U64 value) { return { (F32)value, UIUnit::ViewportWidth }; } // 1 percent of the OS window's width
constexpr UIValue operator"" _vh(U64 value) { return { (F32)value, UIUnit::ViewportHeight }; } // 1 percent of the OS window's height
constexpr UIValue operator"" _vmin(U64 value) { return { (F32)value, UIUnit::ViewportMin }; } // 1 percent of the OS window's smaller dimension
constexpr UIValue operator"" _vmax(U64 value) { return { (F32)value, UIUnit::ViewportMax }; } // 1 percent of the OS window's larger dimension
constexpr UIValue operator"" _in(U64 value) { return { (F32)value, UIUnit::Inch }; } // Physical screen inches
constexpr UIValue operator"" _cm(U64 value) { return { (F32)value, UIUnit::Centimeters }; } // Physical screen centimeters
constexpr UIValue operator"" _mm(U64 value) { return { (F32)value, UIUnit::Millimeters }; } // Physical screen millimeters
constexpr UIValue operator"" _em(U64 value) { return { (F32)value, UIUnit::Em }; } // Relative to the parent element's font size
constexpr UIValue operator"" _rem(U64 value) { return { (F32)value, UIUnit::Rem }; } // Relative to the root OS window's font size

struct NH_API UIVector
{
	UIValue x = 0_px;
	UIValue y = 0_px;
};

struct NH_API UIRectDef
{
	UIVector pos = { 0_px, 0_px };
	UIVector size = { 100_px, 100_px };
	Vector2 anchor{ 0.0f, 0.0f };

	UIValue marginTop = 0_px;
	UIValue marginRight = 0_px;
	UIValue marginBottom = 0_px;
	UIValue marginLeft = 0_px;
};

struct Scissor
{
	Vector2UInt extent;
	Vector2Int offset;
};

struct NH_API UIRect
{
	UIVector pos = { 0_px, 0_px };
	UIVector size = { 100_px, 100_px };

	UIValue marginTop = 0_px;
	UIValue marginRight = 0_px;
	UIValue marginBottom = 0_px;
	UIValue marginLeft = 0_px;

	Vector2 anchor{ 0.0f, 0.0f };

	Vector2 resolvedPos = { 0.0f, 0.0f };
	Vector2 resolvedSize = { 0.0f, 0.0f };

	Vector2 cachedAbsPos = { 0.0f, 0.0f };
	Scissor cachedScissor{};

	bool cascadedHidden = false;
	bool cascadedHitTestInvisible = false;

	U32 zIndex = 0;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(pos);
		writer.Write(size);
		writer.Write(marginTop);
		writer.Write(marginRight);
		writer.Write(marginBottom);
		writer.Write(marginLeft);
		writer.Write(anchor);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(pos);
		reader.Read(size);
		reader.Read(marginTop);
		reader.Read(marginRight);
		reader.Read(marginBottom);
		reader.Read(marginLeft);
		reader.Read(anchor);
	}
};

struct NH_API UIHierarchy
{
	Entity parent;
	Vector<Entity> children;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(parent);
		writer.Write(children.Size());
		writer.Write(children.Data(), children.Size() * sizeof(Entity));
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(parent);
		U64 size = 0;
		reader.Read(size);
		children.Resize(size);
		reader.Read(children.Data(), children.Size() * sizeof(Entity));
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		parent = remapper.Remap(parent);

		U64 writeIdx = 0;
		for (U64 i = 0; i < children.Size(); ++i)
		{
			Entity mapped = remapper.Remap(children[i]);
			if (mapped.Valid())
			{
				children[writeIdx++] = mapped;
			}
		}
		children.Resize(writeIdx);
	}
};

struct NH_API UIPanel
{
	Color color{ 0.2f, 0.2f, 0.2f, 1.0f };
	AssetId textureAssetId = InvalidAssetId;
	U32 runtimeTextureIndex = U32_MAX;
	Vector2 uvMin{ 0.0f, 0.0f };
	Vector2 uvMax{ 1.0f, 1.0f };
	F32 cornerRadius = 0.0f;
	F32 borderThickness = 0.0f;
	Color borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };

	void SetTexture(AssetId assetId)
	{
		textureAssetId = assetId;
		runtimeTextureIndex = U32_MAX;
		uvMin = { 0.0f, 0.0f };
		uvMax = { 1.0f, 1.0f };
	}

	void SetTextureRegion(AssetId assetId, const Vector2& minUv, const Vector2& maxUv)
	{
		textureAssetId = assetId;
		runtimeTextureIndex = U32_MAX;
		uvMin = minUv;
		uvMax = maxUv;
	}

	void SetRuntimeTexture(U32 bindlessSlot)
	{
		textureAssetId = InvalidAssetId;
		runtimeTextureIndex = bindlessSlot;
		uvMin = { 0.0f, 0.0f };
		uvMax = { 1.0f, 1.0f };
	}

	void ClearTexture()
	{
		textureAssetId = InvalidAssetId;
		runtimeTextureIndex = U32_MAX;
		uvMin = { 0.0f, 0.0f };
		uvMax = { 1.0f, 1.0f };
	}

	U32 ResolveBindlessIndex() const
	{
		if (runtimeTextureIndex != U32_MAX)
		{
			return runtimeTextureIndex;
		}
		if (textureAssetId != InvalidAssetId)
		{
			return Resources::GetTextureBindlessIndex(textureAssetId);
		}
		return U32_MAX;
	}

	void Serialize(DataWriter& writer) const
	{
		writer.Write(color);
		writer.Write(textureAssetId);
		writer.Write(cornerRadius);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(color);
		reader.Read(textureAssetId);
		reader.Read(cornerRadius);

		runtimeTextureIndex = U32_MAX;

		if (textureAssetId != InvalidAssetId)
		{
			Resources::Load<Texture>(textureAssetId);
		}
	}
};

struct NH_API UIInteractable
{
	bool isHovered = false;
	bool isPressed = false;
	bool hoverHighlight = true;

	String onClickName = "";
	String onHoverEnterName = "";
	String onHoverExitName = "";

	void Serialize(DataWriter& writer) const
	{
		writer.Write(onClickName);
		writer.Write(onHoverEnterName);
		writer.Write(onHoverExitName);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(onClickName);
		reader.Read(onHoverEnterName);
		reader.Read(onHoverExitName);
	}
};

struct NH_API Button
{
	Entity entity;
	UIInteractable& interactable;
};

struct NH_API UIIgnoreHitTest
{
	void Serialize(DataWriter& writer) const { }
	void Deserialize(DataReader& reader) { }
};

struct NH_API UIHidden
{
	void Serialize(DataWriter& writer) const {}
	void Deserialize(DataReader& reader) {}
};

struct NH_API UIEditorElement
{
	void Serialize(DataWriter& writer) const {}
	void Deserialize(DataReader& reader) {}
};

struct NH_API UIWindow
{
	F32 titleBarHeight = 24.0f;
	Vector2 dragOffset{ 0.0f, 0.0f };
	bool isDragging = false;

	U32 bodyEntity = U32_MAX;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(titleBarHeight);
		writer.Write(bodyEntity);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(titleBarHeight);
		reader.Read(bodyEntity);
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		bodyEntity = remapper.Remap(bodyEntity);
	}
};

struct NH_API UIResizable
{
	F32 edgeThickness = 6.0f;
	Vector2 minSize{ 50.0f, 50.0f };
	Vector2 maxSize{ FLT_MAX, FLT_MAX };

	bool isDragging = false;
	bool draggingRight = false;
	bool draggingBottom = false;
	bool draggingLeft = false;
	bool draggingTop = false;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(edgeThickness);
		writer.Write(minSize);
		writer.Write(maxSize);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(edgeThickness);
		reader.Read(minSize);
		reader.Read(maxSize);
	}
};

struct NH_API UIScrollArea
{
	static constexpr F32 ScrollbarWidth = 8.0f;
	static constexpr F32 ScrollbarMargin = 3.0f;

	U32 contentEntity = U32_MAX;
	Vector2 scrollOffset{ 0.0f, 0.0f };
	F32 scrollSpeed = 30.0f;
	F32 padding = 10.0f;
	F32 contentHeight = 0.0f;
	bool showScrollbar = true;

	// Transient scrollbar drag state (not serialized)
	bool isDraggingScrollbar = false;
	bool isHoveringScrollbar = false;
	F32 dragStartMouseY = 0.0f;
	F32 dragStartScrollY = 0.0f;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(contentEntity);
		writer.Write(scrollOffset);
		writer.Write(scrollSpeed);
		writer.Write(padding);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(contentEntity);
		reader.Read(scrollOffset);
		reader.Read(scrollSpeed);
		reader.Read(padding);
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		contentEntity = remapper.Remap(contentEntity);
	}
};

struct NH_API ScrollAreaEntities
{
	Entity viewport;
	Entity content;
};

struct NH_API WindowEntities
{
	Entity root;
	Entity body;
	Entity titleText;
};

struct NH_API CollapsibleSectionEntities
{
	Entity root;
	Entity header;
	Entity body;
};

struct NH_API TabBarEntities
{
	Entity root;
	Entity tabStrip;
	Entity contentArea;
};

struct NH_API UICollapsibleSection
{
	U32 headerEntity = U32_MAX;
	U32 chevronEntity = U32_MAX;
	U32 titleEntity = U32_MAX;
	U32 accentEntity = U32_MAX;
	U32 bodyEntity = U32_MAX;
	bool collapsed = false;
	F32 headerHeight = 26.0f;
	String onToggleName = "";

	void Serialize(DataWriter& writer) const
	{
		writer.Write(headerEntity);
		writer.Write(chevronEntity);
		writer.Write(titleEntity);
		writer.Write(accentEntity);
		writer.Write(bodyEntity);
		writer.Write(collapsed);
		writer.Write(headerHeight);
		writer.Write(onToggleName);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(headerEntity);
		reader.Read(chevronEntity);
		reader.Read(titleEntity);
		reader.Read(accentEntity);
		reader.Read(bodyEntity);
		reader.Read(collapsed);
		reader.Read(headerHeight);
		reader.Read(onToggleName);
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		headerEntity = remapper.Remap(headerEntity);
		chevronEntity = remapper.Remap(chevronEntity);
		titleEntity = remapper.Remap(titleEntity);
		accentEntity = remapper.Remap(accentEntity);
		bodyEntity = remapper.Remap(bodyEntity);
	}
};

struct NH_API UITabEntry
{
	String label;
	U32 buttonEntity = U32_MAX;
	U32 indicatorEntity = U32_MAX;
	U32 contentEntity = U32_MAX;
};

struct NH_API UITabBar
{
	U32 tabStripEntity = U32_MAX;
	U32 contentAreaEntity = U32_MAX;
	Vector<UITabEntry> tabs;
	I32 activeTab = 0;
	F32 tabBarHeight = 28.0f;
	Color activeTabColor{ 0.20f, 0.22f, 0.28f, 1.0f };
	Color inactiveTabColor{ 0.12f, 0.12f, 0.15f, 1.0f };
	Color indicatorColor{ 0.30f, 0.58f, 0.90f, 1.0f };
	String onTabChangedName = "";

	void Serialize(DataWriter& writer) const
	{
		writer.Write(tabStripEntity);
		writer.Write(contentAreaEntity);
		writer.Write(activeTab);
		writer.Write(tabBarHeight);
		writer.Write(activeTabColor);
		writer.Write(inactiveTabColor);
		writer.Write(indicatorColor);
		writer.Write(onTabChangedName);
		writer.Write(tabs.Size());
		for (const UITabEntry& tab : tabs)
		{
			writer.Write(tab.label);
			writer.Write(tab.buttonEntity);
			writer.Write(tab.indicatorEntity);
			writer.Write(tab.contentEntity);
		}
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(tabStripEntity);
		reader.Read(contentAreaEntity);
		reader.Read(activeTab);
		reader.Read(tabBarHeight);
		reader.Read(activeTabColor);
		reader.Read(inactiveTabColor);
		reader.Read(indicatorColor);
		reader.Read(onTabChangedName);
		U64 count = 0;
		reader.Read(count);
		tabs.Resize(count);
		for (U64 i = 0; i < count; ++i)
		{
			reader.Read(tabs[i].label);
			reader.Read(tabs[i].buttonEntity);
			reader.Read(tabs[i].indicatorEntity);
			reader.Read(tabs[i].contentEntity);
		}
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		tabStripEntity = remapper.Remap(tabStripEntity);
		contentAreaEntity = remapper.Remap(contentAreaEntity);
		for (UITabEntry& tab : tabs)
		{
			tab.buttonEntity = remapper.Remap(tab.buttonEntity);
			tab.indicatorEntity = remapper.Remap(tab.indicatorEntity);
			tab.contentEntity = remapper.Remap(tab.contentEntity);
		}
	}
};

struct NH_API UIClipMask
{
	void Serialize(DataWriter& writer) const {}
	void Deserialize(DataReader& reader) {}
};

struct NH_API UIText
{
	String text = "";
	std::shared_ptr<Font> font;
	Color color{ 1.0f, 1.0f, 1.0f, 1.0f };
	TextAlignment alignment = TextAlignment::Left;
	F32 boldness = 0.5f;

	UIValue fontSize = 1_rem;

	F32 resolvedFontSize = 16.0f;

	bool wrapText = false;
	bool autoFit = false;
	bool verticalCenter = false;
	F32 minAutoFitSize = 8.0f;

	String wrappedText;

	// Transient layout cache (not serialized)
	U64 cachedLayoutHash = 0;
	F32 cachedLayoutWidth = -1.0f;
	F32 cachedBaseFontSize = -1.0f;
	F32 cachedFittedFontSize = 16.0f;
	F32 cachedMinAutoFitSize = 8.0f;
	const Font* cachedFontPtr = nullptr;
	bool cachedWrapFlag = false;
	bool cachedAutoFitFlag = false;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(text);
		writer.Write(font ? font->Name() : String{});
		writer.Write(color);
		writer.Write(alignment);
		writer.Write(boldness);
		writer.Write(fontSize);
		writer.Write(wrapText);
		writer.Write(autoFit);
		writer.Write(minAutoFitSize);
	}

	void Deserialize(DataReader& reader);
};

struct NH_API UITextInput
{
	static constexpr U32 MaxLength = 256;
	static constexpr F32 LeftPadding = 6.0f;
	static constexpr F32 RightPadding = 12.0f;

	String text = "";
	String hintText = "Enter Text";
	std::shared_ptr<Font> font;
	U32 textEntity = U32_MAX;
	U32 caretEntity = U32_MAX;
	U32 selectionEntity = U32_MAX;
	U32 caretIndex = 0;
	U32 selectionAnchor = 0;
	F32 scrollOffset = 0.0f;
	F64 caretBlinkResetTime = 0.0;
	bool isFocused = false;
	bool isSelecting = false;
	F32 dragSpeed = 0.0f;
	bool isPendingDrag = false;
	bool isDraggingValue = false;
	F32 dragStartMouseX = 0.0f;
	F64 dragStartValue = 0.0;
	String onChangeName = "";
	String onSubmitName = "";

	enum class InputType { Text, Integer, Float };
	InputType type = InputType::Text;

	bool HasSelection() const { return selectionAnchor != caretIndex; }
	U32 SelectionStart() const { return selectionAnchor < caretIndex ? selectionAnchor : caretIndex; }
	U32 SelectionEnd() const { return selectionAnchor > caretIndex ? selectionAnchor : caretIndex; }
	void ClearSelection() { selectionAnchor = caretIndex; }

	void Serialize(DataWriter& writer) const
	{
		writer.Write(text);
		writer.Write(hintText);
		writer.Write(font ? font->Name() : String{});
		writer.Write(textEntity);
		writer.Write(caretEntity);
		writer.Write(caretIndex);
		writer.Write(type);
	}

	void Deserialize(DataReader& reader);

	void RemapEntities(const EntityRemapper& remapper)
	{
		textEntity = remapper.Remap(textEntity);
		caretEntity = remapper.Remap(caretEntity);
		selectionEntity = remapper.Remap(selectionEntity);
	}
};

struct NH_API UICheckbox
{
	bool checked = false;
	U32 checkMarkEntity = U32_MAX;
	Color uncheckedColor{ 0.16f, 0.16f, 0.19f, 1.0f };
	Color checkedColor{ 0.28f, 0.56f, 0.85f, 1.0f };
	String onToggleName = "";

	void Serialize(DataWriter& writer) const
	{
		writer.Write(checked);
		writer.Write(checkMarkEntity);
		writer.Write(uncheckedColor);
		writer.Write(checkedColor);
		writer.Write(onToggleName);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(checked);
		reader.Read(checkMarkEntity);
		reader.Read(uncheckedColor);
		reader.Read(checkedColor);
		onToggleName = reader.ReadString();
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		checkMarkEntity = remapper.Remap(checkMarkEntity);
	}
};

struct NH_API UISlider
{
	F32 value = 0.0f;
	F32 minValue = 0.0f;
	F32 maxValue = 1.0f;
	bool isDragging = false;
	U32 fillEntity = U32_MAX;
	U32 knobEntity = U32_MAX;
	String onValueChangedName = "";

	F32 Normalized() const
	{
		F32 span = maxValue - minValue;
		return (span > 0.0f) ? Math::Clamp((value - minValue) / span, 0.0f, 1.0f) : 0.0f;
	}

	void Serialize(DataWriter& writer) const
	{
		writer.Write(value);
		writer.Write(minValue);
		writer.Write(maxValue);
		writer.Write(fillEntity);
		writer.Write(knobEntity);
		writer.Write(onValueChangedName);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(value);
		reader.Read(minValue);
		reader.Read(maxValue);
		reader.Read(fillEntity);
		reader.Read(knobEntity);
		onValueChangedName = reader.ReadString();
		isDragging = false;
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		fillEntity = remapper.Remap(fillEntity);
		knobEntity = remapper.Remap(knobEntity);
	}
};

struct NH_API UILayoutGroup
{
	enum class Direction : U8
	{
		Vertical = 0,
		Horizontal
	};

	Direction direction = Direction::Vertical;
	F32 spacing = 6.0f;
	F32 paddingLeft = 0.0f;
	F32 paddingTop = 0.0f;
	F32 paddingRight = 0.0f;
	F32 paddingBottom = 0.0f;
	bool stretchCrossAxis = false;
	bool resizeToFit = false;

	void Serialize(DataWriter& writer) const
	{
		writer.Write(direction);
		writer.Write(spacing);
		writer.Write(paddingLeft);
		writer.Write(paddingTop);
		writer.Write(paddingRight);
		writer.Write(paddingBottom);
		writer.Write(stretchCrossAxis);
		writer.Write(resizeToFit);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(direction);
		reader.Read(spacing);
		reader.Read(paddingLeft);
		reader.Read(paddingTop);
		reader.Read(paddingRight);
		reader.Read(paddingBottom);
		reader.Read(stretchCrossAxis);
		reader.Read(resizeToFit);
	}
};

struct UIDrawCmd
{
	UIDrawType type = UIDrawType::None;
	U32 indexCount = 0;
	U32 indexOffset = 0;
	Scissor scissor;
};

struct UIVertex
{
	Vector2 position;
	Vector2 uv;
	Vector2 texUv;
	Vector4 color;
	U32 textureIndex = U32_MAX;
	Vector2 rectSize{ 0.0f, 0.0f };
	F32 cornerRadius = 0.0f;
	F32 borderThickness = 0.0f;
	Vector4 borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
};

struct TextVertex
{
	Vector2 position;
	Vector2 uv;
	Vector4 color;
	F32 boldness;
	U32 textureIndex;
};

struct VkCommandBuffer_T;

class NH_API UI
{
public:
	static Entity CreateContainer(const UIRectDef& def, Entity parent = {});
	static Entity CreatePanel(const UIRectDef& def, const Color& color, Entity parent = {});
	static Entity CreateText(const UIRectDef& def, const String& text, UIValue fontSize, bool wrapText = false, bool autoFit = false, const Color& color = { 0.0f, 0.0f, 0.0f, 1.0f }, Entity parent = {});
	static Entity CreateTextInput(const UIRectDef& def, Entity parent = {}, bool noSerialization = false);
	static Button CreateButton(const UIRectDef& def, const String& text, const Color& color = { 0.3f, 0.3f, 0.3f, 1.0f }, Entity parent = {}, bool defaultHoverEffect = true, bool noSerialization = false);
	static Entity CreateWindow(const UIRectDef& def, const String& title, bool resizable = false, bool noSerialization = false);
	static WindowEntities CreateFloatingWindow(const UIRectDef& def, const String& title, bool resizable = true, bool noSerialization = false);
	static ScrollAreaEntities CreateScrollArea(const UIRectDef& def, Entity parent = {}, bool noSerialization = false);
	static Entity CreateCheckbox(const UIRectDef& def, const String& label, bool initialChecked = false, Entity parent = {}, bool noSerialization = false);
	static Entity CreateSlider(const UIRectDef& def, F32 minVal, F32 maxVal, F32 initialVal, Entity parent = {}, bool noSerialization = false);
	static Entity CreateLayoutGroup(const UIRectDef& def, UILayoutGroup::Direction direction = UILayoutGroup::Direction::Vertical, F32 spacing = 6.0f, Entity parent = {}, bool noSerialization = false);
	static CollapsibleSectionEntities CreateCollapsibleSection(
		const UIRectDef& def,
		const String& title,
		Entity parent = {},
		bool initiallyCollapsed = false,
		bool autoLayoutBody = false,
		const Color& accentColor = { 0.30f, 0.58f, 0.90f, 1.0f },
		bool noSerialization = false
	);
	static void SetCollapsibleSectionCollapsed(Entity sectionRoot, bool collapsed, bool triggerCallback = true);

	static TabBarEntities CreateTabBar(const UIRectDef& def, Entity parent = {}, F32 tabBarHeight = 28.0f, bool noSerialization = false);
	static Entity AddTab(Entity tabBarRoot, const String& label, bool noSerialization = false);
	static void SetActiveTab(Entity tabBarRoot, I32 tabIndex, bool triggerCallback = true);
	static I32 GetActiveTab(Entity tabBarRoot);

	static void SetTextInputText(Entity inputEntity, const String& text);
	static bool HasTextFocus();
	static void ClearFocus();

	static U32 HoveredEntity();
	static U32 ActiveEntity();
	static void BringWindowToFront(U32 windowId);
	static Vector2 WindowSize();

	static void RebuildZOrder();
	static void DestroyChildren(Entity parent);

	static void RegisterAction(const String& name, Function<void()> callback);
	static void UnregisterAction(const String& name);
	static void UnloadModuleActions(void* nativeModuleHandle);

	// Reactive programmatic UI data bindings (auto-synced every frame, auto-cleaned on entity destroy / module unload)
	static void BindCheckbox(Entity checkboxEntity, Function<bool()> getter, bool isProjectScoped = false);
	static void BindSlider(Entity sliderEntity, Function<F32()> getter, bool isProjectScoped = false);
	static void BindText(Entity textEntity, Function<String()> getter, bool isProjectScoped = false);
	static void BindPanelColor(Entity panelEntity, Function<Color()> getter, bool isProjectScoped = false);
	static void BindHidden(Entity entity, Function<bool()> getter, bool isProjectScoped = false);
	static void Unbind(Entity entity);
	static void UnloadProjectBindings();

	static bool IsEditorEntity(U32 entityId);
	static bool GetViewportBoundsForEntity(U32 entityId, Vector2& outOrigin, Vector2& outSize);

	static Vector2 GetAbsoluteUIPosition(U32 entityId);
	static Scissor GetAbsoluteScissor(U32 entityId);

	static U32 FocusedEntity();
	static void SetFocusedEntity(U32 entityId, bool showFocusRing = true);
	static bool IsNavigationActive();
	static void ScrollEntityIntoView(U32 entityId);

	static std::shared_ptr<Font> GetFont();

private:
	static bool Initialize();
	static void Shutdown();
	static void Update();

	static void ResolveUnits();
	static void UpdateCachedTransforms();
	static void UpdateInput();
	static void SyncBindingsAndWidgets();
	static void UpdateNavigation();
	static void UpdateLayouts();
	static void UpdateVisuals();

	static void ProcessInteractable(U32 id);
	static void ProcessScrollArea(U32 id);
	static void ProcessTextInput(U32 id);
	static void ProcessCheckbox(U32 id);
	static void ProcessSlider(U32 id);
	static void ProcessResizable(U32 id);
	static void ProcessWindow(U32 id);

	static void HandleCursor(const UIResizable& resizable, bool onRightEdge, bool onLeftEdge, bool onBottomEdge, bool onTopEdge);
	static void GenerateTextData(const Vector2& absPos, const Vector2& containerSize, const Matrix4& uiProjection, const UIText& textComp, Vector<TextVertex>& outVertices, Vector<U32>& outIndices, UIDrawCmd& command);
	static void GenerateTextDataView(
		const Vector2& absPos,
		const Vector2& containerSize,
		const Vector2& projScale,
		const Vector2& projOffset,
		StringView displayText,
		Font& fontRef,
		F32 fontSize,
		const Color& color,
		F32 boldness,
		TextAlignment alignment,
		bool verticalCenter,
		Vector<TextVertex>& outVertices,
		Vector<U32>& outIndices,
		UIDrawCmd& command
	);
	static F32 GetTextWidth(const UIText& textComp);
	static F32 GetTextWidthUpToIndex(const UIText& textComp, U32 stopIndex);
	static U32 CalculateCursorIndexFromMouse(const UIText& textComp, F32 localMouseX);
	static F32 MeasureTextWidth(std::shared_ptr<Font> font, const String& text, F32 fontSize);
	static String CalculateWrappedText(std::shared_ptr<Font> font, const String& text, F32 fontSize, F32 maxWidth);
	static Vector2 GetParentSize(U32 id);
	static F32 ResolveUIValue(const UIValue& val, F32 parentAxis, Vector2 parentSize, Vector2 viewportSize, F32 dpi, F32 parentFontSize);
	static void SetUIValueFromPixels(UIValue& val, F32 targetPixels, F32 parentAxis, Vector2 parentSize, Vector2 viewportSize, F32 dpi, F32 parentFontSize);

	static void TriggerAction(const String& name);
	static void FlushDeferredUnregisters();
	static void UnregisterUnusedActions(Hashset<String>& candidateNames);

	static void Render(VkCommandBuffer_T* cmd);

	static void AttachToParent(Entity child, Entity parent);

	static void EnsurePanelBufferCapacity(U32 frame, U32 requiredPanels);
	static void EnsureTextBufferCapacity(U32 frame, U32 requiredChars);

	static constexpr U32 InitialPanelCapacity = 2048;
	static constexpr U32 InitialCharacterCapacity = 8192;
	static constexpr F32 WindowBorderWidth = 2.0f;
	static constexpr F32 RootFontSize = 16.0f;

	static U32 panelBufferCapacity[MaxFramesInFlight];
	static U32 textBufferCapacity[MaxFramesInFlight];

	static U32 currentGlobalZ;

	static Shader uiShader;
	static Buffer uiVertexBuffers[MaxFramesInFlight];
	static Buffer uiIndexBuffers[MaxFramesInFlight];

	static Shader textShader;
	static Buffer textVertexBuffers[MaxFramesInFlight];
	static Buffer textIndexBuffers[MaxFramesInFlight];

	static Vector<UIDrawCmd> drawCommands[MaxFramesInFlight];

	static std::shared_ptr<Font> font;

	static U32 focusedEntity;
	static U32 hoveredEntity;
	static U32 activeEntity;
	static bool cursorChanged;
	static bool navigationActive;
	static F32 navRepeatTimer;

	static Hashmap<String, Function<void()>> registeredActions;
	static U32 actionDispatchDepth;
	static Vector<String> deferredUnregisters;

	friend class Nihility;
	friend class Renderer;
	STATIC_CLASS(UI);
};