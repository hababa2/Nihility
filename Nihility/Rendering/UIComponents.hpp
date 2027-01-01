#pragma once

#include "Rendering/UITypes.hpp"
#include "Components/Registry.hpp"
#include "Resources/Resources.hpp"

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

struct NH_API UIRect
{
	UIVector pos = { 0_px, 0_px };
	UIVector size = { 100_px, 100_px };

	UIValue marginTop = 0_px;
	UIValue marginRight = 0_px;
	UIValue marginBottom = 0_px;
	UIValue marginLeft = 0_px;

	Vector2 anchor{ 0.0f, 0.0f };
	Vector2 layoutScale{ 1.0f, 1.0f };
	F32 layoutRotation = 0.0f;

	Vector2 resolvedPos = { 0.0f, 0.0f };
	Vector2 resolvedSize = { 0.0f, 0.0f };

	Vector2 cachedAbsPos = { 0.0f, 0.0f };
	Vector2 cascadedScale{ 1.0f, 1.0f };
	F32 cascadedRotation = 0.0f;
	Vector2 cascadedPivot{ 0.0f, 0.0f };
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
	static constexpr U32 SpecialColorSV     = 0xFFFFFFFEu;
	static constexpr U32 SpecialColorHue    = 0xFFFFFFFDu;
	static constexpr U32 SpecialColorAlpha  = 0xFFFFFFFCu;
	static constexpr U32 SpecialColorSwatch = 0xFFFFFFFBu;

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
	U32 closeButtonEntity = U32_MAX;
	bool closeable = false;
	bool hidden = false;
};

struct NH_API UITabBar
{
	U32 tabStripEntity = U32_MAX;
	U32 contentAreaEntity = U32_MAX;
	Vector<UITabEntry> tabs;
	I32 activeTab = 0;
	F32 tabBarHeight = 28.0f;
	F32 fixedTabWidth = 0.0f;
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

	const String& DisplayText() const { return (!wrappedText.Empty()) ? wrappedText : text; }
	const String& WrappedOrRawText() const { return (wrapText && !wrappedText.Empty()) ? wrappedText : text; }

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

struct NH_API UIColorPicker
{
	Color color{ 1.0f, 1.0f, 1.0f, 1.0f };
	bool showAlpha = true;
	bool showHexLabel = true;
	F32 hue = 0.0f;        // [0..1]
	F32 saturation = 0.0f; // [0..1]
	F32 value = 1.0f;      // [0..1]

	U32 swatchEntity = U32_MAX;
	U32 labelEntity = U32_MAX;
	String onColorChangedName = "";

	static void RGBToHSV(F32 r, F32 g, F32 b, F32& outH, F32& outS, F32& outV);
	static void HSVToRGB(F32 h, F32 s, F32 v, F32& outR, F32& outG, F32& outB);
	static String FormatHex(const Color& c, bool includeAlpha);
	static bool TryParseHex(StringView hex, Color& outColor, bool preserveAlphaIfShort = true);

	void SyncHSVFromColor()
	{
		RGBToHSV(color.r, color.g, color.b, hue, saturation, value);
	}

	void Serialize(DataWriter& writer) const
	{
		writer.Write(color);
		writer.Write(showAlpha);
		writer.Write(showHexLabel);
		writer.Write(swatchEntity);
		writer.Write(labelEntity);
		writer.Write(onColorChangedName);
	}

	void Deserialize(DataReader& reader)
	{
		reader.Read(color);
		reader.Read(showAlpha);
		reader.Read(showHexLabel);
		reader.Read(swatchEntity);
		reader.Read(labelEntity);
		onColorChangedName = reader.ReadString();
		SyncHSVFromColor();
	}

	void RemapEntities(const EntityRemapper& remapper)
	{
		swatchEntity = remapper.Remap(swatchEntity);
		labelEntity = remapper.Remap(labelEntity);
	}
};

struct NH_API UIPropertyLayout
{
	Entity parent{};
	F32 x = 0.0f;
	F32 y = 0.0f;
	F32 width = 220.0f;
	F32 labelWidth = 84.0f;
	F32 rowHeight = 24.0f;
	F32 rowGap = 4.0f;
	bool stacked = false;
	bool noSerialization = false;

	F32 CtrlX() const { return stacked ? x : (x + labelWidth + 6.0f); }
	F32 CtrlW(F32 rightReserve = 0.0f) const
	{
		const F32 usable = Math::Max(60.0f, width - rightReserve);
		return stacked ? usable : Math::Max(60.0f, usable - labelWidth - 6.0f);
	}
	void Advance(F32 height = -1.0f) { y += ((height > 0.0f) ? height : rowHeight) + rowGap; }
	void Space(F32 px) { y += px; }
	Entity Divider(F32 topPad = 2.0f, F32 bottomPad = 6.0f, const Color& color = { 0.22f, 0.22f, 0.26f, 1.0f });
	Entity SectionHeader(const String& title, const Color& color = { 1.00f, 0.80f, 0.24f, 1.0f });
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

