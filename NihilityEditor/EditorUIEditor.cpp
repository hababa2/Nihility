#include "Editor.hpp"
#include "EditorUI.hpp"

#include "Rendering/UILanguage.hpp"
#include "Projects/ProjectManager.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Platform/Input.hpp"
#include "Platform/Platform.hpp"
#include "Core/File.hpp"
#include "Core/Logger.hpp"

#include <cstdio>
#include <cmath>
#include <algorithm>

using namespace EditorTheme;

static Entity uiEditorCard;


struct EditableUINode
{
	UINodeKind kind = UINodeKind::Panel;
	I32 parentIndex = -1;
	String id;
	String primaryText;
	U32 flags = 0;

	UIRectDef rect{};
	U32 zIndex = 0;

	Color bgColor{ 0.16f, 0.18f, 0.22f, 1.0f };
	Color borderColor{ 0.28f, 0.30f, 0.36f, 1.0f };
	F32 borderThickness = 0.0f;
	F32 cornerRadius = 0.0f;
	String texturePath;

	UIValue fontSize = 14_px;
	Color textColor{ 0.94f, 0.95f, 0.98f, 1.0f };
	TextAlignment textAlignment = TextAlignment::Left;
	F32 spacing = 6.0f;
	F32 padTop = 0.0f;
	F32 padRight = 0.0f;
	F32 padBottom = 0.0f;
	F32 padLeft = 0.0f;

	U8 inputType = 0;
	String hintText;
	F32 sliderMin = 0.0f;
	F32 sliderMax = 1.0f;
	F32 sliderValue = 0.5f;
	F32 titleOrTabHeight = 28.0f;
	Color accentColor{ 0.30f, 0.58f, 0.90f, 1.0f };

	String onClick;
	String onChange;
	String onToggle;
	String onSubmit;
};

enum class CanvasDragMode : U8
{
	None = 0,
	Move,
	ResizeR,
	ResizeB,
	ResizeBR
};

static Vector<EditableUINode> gNodes;
static I32 gSelectedIdx = -1;
static String gEditingPath = "assets://ui/new_layout.nhui";
static I32 gSnapPx = 4;
static U32 gNextAutoId = 1;

static Entity gTreeScrollViewport{};
static Entity gPropScrollViewport{};
static F32 gSavedTreeScrollY = 0.0f;
static F32 gSavedPropScrollY = 0.0f;
static Vector<std::pair<I32, Entity>> gTreeRowEntities;
static Entity gTreeDropIndicator{};

// Hierarchy drag-and-drop state
static I32 gTreeDragIdx = -1;
static I32 gTreeDropTargetIdx = -1;
static U8 gTreeDropMode = 0; // 0=None, 1=Before, 2=Into, 3=After, 4=RootEnd
static bool gTreeDraggingActive = false;
static Vector2 gTreeDragStartPos{ 0.0f, 0.0f };

static Entity gCanvasFrame{};
static UIDocument gCanvasDoc{};
static Vector<String> gPreviewNodeIds;

// Live selection outline + 3 resize handles on canvas
static Entity gSelTop{}, gSelBot{}, gSelLeft{}, gSelRight{};
static Entity gHandleR{}, gHandleB{}, gHandleBR{};

static CanvasDragMode gDragMode = CanvasDragMode::None;
static Vector2 gDragStartMouse{ 0.0f, 0.0f };
static UIRectDef gDragStartRect{};
static Vector2 gDragStartParentSize{ 800.0f, 450.0f };

static const char* KindKeyword(UINodeKind k)
{
	switch (k)
	{
	case UINodeKind::Container: return "container";
	case UINodeKind::Panel:     return "panel";
	case UINodeKind::Text:      return "text";
	case UINodeKind::Button:    return "button";
	case UINodeKind::Input:     return "input";
	case UINodeKind::Checkbox:  return "checkbox";
	case UINodeKind::Slider:      return "slider";
	case UINodeKind::ColorPicker: return "color_picker";
	case UINodeKind::Scroll:      return "scroll";
	case UINodeKind::Window:    return "window";
	case UINodeKind::Section:   return "section";
	case UINodeKind::Tabs:      return "tabs";
	case UINodeKind::Tab:       return "tab";
	case UINodeKind::Column:    return "column";
	case UINodeKind::Row:       return "row";
	default:                    return "panel";
	}
}

static const char* KindBadge(UINodeKind k)
{
	switch (k)
	{
	case UINodeKind::Container: return "CNT";
	case UINodeKind::Panel:     return "PNL";
	case UINodeKind::Text:      return "TXT";
	case UINodeKind::Button:    return "BTN";
	case UINodeKind::Input:     return "INP";
	case UINodeKind::Checkbox:  return "CHK";
	case UINodeKind::Slider:      return "SLD";
	case UINodeKind::ColorPicker: return "CLR";
	case UINodeKind::Scroll:      return "SCR";
	case UINodeKind::Window:    return "WIN";
	case UINodeKind::Section:   return "SEC";
	case UINodeKind::Tabs:      return "TAB";
	case UINodeKind::Tab:       return "PG";
	case UINodeKind::Column:    return "COL";
	case UINodeKind::Row:       return "ROW";
	default:                    return "UI";
	}
}

static const char* UnitSuffix(UIUnit u)
{
	switch (u)
	{
	case UIUnit::Pixel:          return "px";
	case UIUnit::Percent:        return "%";
	case UIUnit::ParentWidth:    return "pw";
	case UIUnit::ParentHeight:   return "ph";
	case UIUnit::ViewportWidth:  return "vw";
	case UIUnit::ViewportHeight: return "vh";
	default:                     return "px";
	}
}

static UIUnit CycleCommonUnit(UIUnit u, I32 dir)
{
	static constexpr UIUnit kUnits[] = { UIUnit::Pixel, UIUnit::ParentWidth, UIUnit::ParentHeight, UIUnit::Percent };
	constexpr I32 n = static_cast<I32>(CountOf32(kUnits));
	I32 cur = 0;
	for (I32 i = 0; i < n; ++i) { if (kUnits[i] == u) { cur = i; break; } }
	return kUnits[(cur + dir + n) % n];
}

static String FormatUIVal(const UIValue& v)
{
	char buf[48]{};
	if (std::abs(v.value - std::round(v.value)) < 0.01f)
	{
		std::snprintf(buf, sizeof(buf), "%d%s", static_cast<I32>(std::round(v.value)), UnitSuffix(v.unit));
	}
	else
	{
		std::snprintf(buf, sizeof(buf), "%.2f%s", v.value, UnitSuffix(v.unit));
	}
	return String(buf);
}

static String FormatHexColor(const Color& c)
{
	auto ToByte = [](F32 f) -> U32 { return static_cast<U32>(Math::Clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
	char buf[16]{};
	std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", ToByte(c.r), ToByte(c.g), ToByte(c.b), ToByte(c.a));
	return String(buf);
}

static String EscapeString(StringView sv)
{
	String out;
	out.Reserve(sv.Size() + 4);
	for (U64 i = 0; i < sv.Size(); ++i)
	{
		const char c = sv[i];
		if (c == '"' || c == '\\') { out.Push('\\'); }
		if (c == '\n') { out.Append("\\n"); }
		else { out.Push(c); }
	}
	return out;
}

struct AnchorPreset { const char* name; const char* nhui; Vector2 val; };
static constexpr AnchorPreset kAnchors[] = {
	{ "Top Left",      "top-left",      { 0.0f, 0.0f } },
	{ "Top Center",    "top-center",    { 0.5f, 0.0f } },
	{ "Top Right",     "top-right",     { 1.0f, 0.0f } },
	{ "Center Left",   "center-left",   { 0.0f, 0.5f } },
	{ "Center",        "center",        { 0.5f, 0.5f } },
	{ "Center Right",  "center-right",  { 1.0f, 0.5f } },
	{ "Bottom Left",   "bottom-left",   { 0.0f, 1.0f } },
	{ "Bottom Center", "bottom-center", { 0.5f, 1.0f } },
	{ "Bottom Right",  "bottom-right",  { 1.0f, 1.0f } },
};

static I32 FindAnchorPresetIndex(const Vector2& anchor)
{
	for (I32 i = 0; i < static_cast<I32>(CountOf32(kAnchors)); ++i)
	{
		if (std::abs(kAnchors[i].val.x - anchor.x) < 0.02f && std::abs(kAnchors[i].val.y - anchor.y) < 0.02f)
		{
			return i;
		}
	}
	return 0;
}

static void LoadFromCompiled(const CompiledUILayout& compiled)
{
	gNodes.Clear();
	gNodes.Reserve(compiled.nodes.Size());
	for (U32 i = 0; i < static_cast<U32>(compiled.nodes.Size()); ++i)
	{
		const CompiledUINode& src = compiled.nodes[i];
		EditableUINode dst{};
		dst.kind = src.kind;
		dst.parentIndex = src.parentIndex;
		dst.id = String(compiled.GetString(src.idStr));
		dst.primaryText = String(compiled.GetString(src.primaryTextStr));
		dst.flags = src.flags;
		dst.rect = src.rect;
		dst.zIndex = src.zIndex;
		dst.bgColor = src.bgColor;
		dst.borderColor = src.borderColor;
		dst.borderThickness = src.borderThickness;
		dst.cornerRadius = src.cornerRadius;
		dst.texturePath = String(compiled.GetString(src.texturePathStr));
		dst.fontSize = src.fontSize;
		dst.textColor = src.textColor;
		dst.textAlignment = src.textAlignment;
		dst.spacing = src.spacing;
		dst.padTop = src.padTop;
		dst.padRight = src.padRight;
		dst.padBottom = src.padBottom;
		dst.padLeft = src.padLeft;
		dst.inputType = src.inputType;
		dst.hintText = String(compiled.GetString(src.hintTextStr));
		dst.sliderMin = src.sliderMin;
		dst.sliderMax = src.sliderMax;
		dst.sliderValue = src.sliderValue;
		dst.titleOrTabHeight = src.titleOrTabHeight;
		dst.accentColor = src.accentColor;
		dst.onClick = String(compiled.GetString(src.onClickStr));
		dst.onChange = String(compiled.GetString(src.onChangeStr));
		dst.onToggle = String(compiled.GetString(src.onToggleStr));
		dst.onSubmit = String(compiled.GetString(src.onSubmitStr));
		gNodes.Push(Move(dst));
	}
	gSelectedIdx = gNodes.Empty() ? -1 : 0;
}

static void BuildStarterLayout()
{
	gNodes.Clear();
	gNextAutoId = 1;

	EditableUINode root{};
	root.kind = UINodeKind::Panel;
	root.parentIndex = -1;
	root.id = "hudRoot";
	root.rect.pos = { 24_px, 24_px };
	root.rect.size = { 320_px, 140_px };
	root.flags = UINodeFlags::HasBg | UINodeFlags::HasBorder | UINodeFlags::HasRadius;
	root.bgColor = { 0.10f, 0.12f, 0.16f, 0.90f };
	root.borderColor = { 0.28f, 0.34f, 0.44f, 1.0f };
	root.borderThickness = 1.0f;
	root.cornerRadius = 6.0f;
	gNodes.Push(Move(root));

	EditableUINode title{};
	title.kind = UINodeKind::Text;
	title.parentIndex = 0;
	title.id = "titleText";
	title.primaryText = "New UI Layout";
	title.rect.pos = { 14_px, 12_px };
	title.rect.size = { 240_px, 24_px };
	title.fontSize = 18_px;
	title.flags = UINodeFlags::HasTextColor | UINodeFlags::VerticalCenter | UINodeFlags::Ghost;
	title.textColor = { 0.94f, 0.96f, 1.0f, 1.0f };
	gNodes.Push(Move(title));

	EditableUINode btn{};
	btn.kind = UINodeKind::Button;
	btn.parentIndex = 0;
	btn.id = "actionBtn";
	btn.primaryText = "Click Me";
	btn.rect.pos = { 14_px, 50_px };
	btn.rect.size = { 132_px, 32_px };
	btn.flags = UINodeFlags::HasBg | UINodeFlags::HasRadius | UINodeFlags::HoverEffect;
	btn.bgColor = { 0.22f, 0.54f, 0.34f, 1.0f };
	btn.cornerRadius = 4.0f;
	btn.onClick = "OnActionClick";
	gNodes.Push(Move(btn));

	gSelectedIdx = 0;
}

static void EmitNodeRecursive(I32 idx, U32 depth, bool forPreview, String& out)
{
	if (idx < 0 || idx >= static_cast<I32>(gNodes.Size())) { return; }
	const EditableUINode& n = gNodes[static_cast<U64>(idx)];

	for (U32 d = 0; d < depth; ++d) { out.Append("    "); }
	out.Append(KindKeyword(n.kind));

	if (forPreview)
	{
		const String pid = String(FORMAT, "__uied_", idx);
		if (static_cast<U64>(idx) < gPreviewNodeIds.Size())
		{
			gPreviewNodeIds[static_cast<U64>(idx)] = pid;
		}
		out.Append(" #", pid);
	}
	else if (!n.id.Empty())
	{
		out.Append(" #", n.id);
	}

	if (!n.primaryText.Empty() || n.kind == UINodeKind::Text || n.kind == UINodeKind::Button ||
		n.kind == UINodeKind::Checkbox || n.kind == UINodeKind::Section || n.kind == UINodeKind::Tab ||
		n.kind == UINodeKind::Window)
	{
		out.Append(" \"", EscapeString(n.primaryText.View()), "\"");
	}

	if (n.rect.pos.x.value != 0.0f || n.rect.pos.y.value != 0.0f ||
		n.rect.pos.x.unit != UIUnit::Pixel || n.rect.pos.y.unit != UIUnit::Pixel)
	{
		out.Append(" | at ", FormatUIVal(n.rect.pos.x), " ", FormatUIVal(n.rect.pos.y));
	}

	out.Append(" | size ", FormatUIVal(n.rect.size.x), " ", FormatUIVal(n.rect.size.y));

	if (std::abs(n.rect.anchor.x) > 0.001f || std::abs(n.rect.anchor.y) > 0.001f)
	{
		const I32 ai = FindAnchorPresetIndex(n.rect.anchor);
		out.Append(" | anchor ", kAnchors[ai].nhui);
	}

	if ((n.flags & UINodeFlags::HasBg) != 0u)
	{
		out.Append(" | bg ", FormatHexColor(n.bgColor));
	}
	if ((n.flags & UINodeFlags::HasBorder) != 0u && n.borderThickness > 0.0f)
	{
		out.Append(" | border ", UI::FormatFloat(n.borderThickness, 1), " ", FormatHexColor(n.borderColor));
	}
	if ((n.flags & UINodeFlags::HasRadius) != 0u && n.cornerRadius > 0.0f)
	{
		out.Append(" | radius ", UI::FormatFloat(n.cornerRadius, 1));
	}
	if ((n.flags & UINodeFlags::HasAccentColor) != 0u)
	{
		out.Append(" | accent ", FormatHexColor(n.accentColor));
	}

	if (n.kind == UINodeKind::Text || n.kind == UINodeKind::Button)
	{
		out.Append(" | font ", FormatUIVal(n.fontSize));
		if ((n.flags & UINodeFlags::HasTextColor) != 0u)
		{
			out.Append(" ", FormatHexColor(n.textColor));
		}
		if (n.textAlignment == TextAlignment::Center) { out.Append(" center"); }
		else if (n.textAlignment == TextAlignment::Right) { out.Append(" right"); }
		if ((n.flags & UINodeFlags::VerticalCenter) != 0u) { out.Append(" vcenter"); }
		if ((n.flags & UINodeFlags::WrapText) != 0u) { out.Append(" wrap"); }
	}

	if (n.kind == UINodeKind::Column || n.kind == UINodeKind::Row || n.kind == UINodeKind::Scroll || n.kind == UINodeKind::Section)
	{
		if (n.spacing > 0.0f) { out.Append(" | gap ", UI::FormatFloat(n.spacing, 1)); }
		if (n.padTop > 0.0f || n.padRight > 0.0f || n.padBottom > 0.0f || n.padLeft > 0.0f)
		{
			out.Append(" | pad ", UI::FormatFloat(n.padTop, 1), " ", UI::FormatFloat(n.padRight, 1),
				" ", UI::FormatFloat(n.padBottom, 1), " ", UI::FormatFloat(n.padLeft, 1));
		}
	}

	if (n.kind == UINodeKind::Slider)
	{
		out.Append(" | range ", UI::FormatFloat(n.sliderMin, 2), "..", UI::FormatFloat(n.sliderMax, 2),
			" = ", UI::FormatFloat(n.sliderValue, 2));
	}
	if (n.kind == UINodeKind::Input && !n.hintText.Empty())
	{
		out.Append(" | hint \"", EscapeString(n.hintText.View()), "\"");
	}

	if ((n.flags & UINodeFlags::HasZIndex) != 0u) { out.Append(" | z ", n.zIndex); }
	if ((n.flags & UINodeFlags::HoverEffect) != 0u) { out.Append(" | hover"); }
	if ((n.flags & UINodeFlags::Checked) != 0u) { out.Append(" | checked"); }
	if ((n.flags & UINodeFlags::Clip) != 0u) { out.Append(" | clip"); }
	if ((n.flags & UINodeFlags::Ghost) != 0u) { out.Append(" | ghost"); }
	if ((n.flags & UINodeFlags::Hidden) != 0u && !forPreview) { out.Append(" | hidden"); }

	if (!forPreview)
	{
		if (!n.onClick.Empty())  { out.Append(" | onClick -> ", n.onClick); }
		if (!n.onChange.Empty()) { out.Append(" | onChange -> ", n.onChange); }
		if (!n.onToggle.Empty()) { out.Append(" | onToggle -> ", n.onToggle); }
		if (!n.onSubmit.Empty()) { out.Append(" | onSubmit -> ", n.onSubmit); }
	}

	out.Append("\n");

	for (I32 ci = 0; ci < static_cast<I32>(gNodes.Size()); ++ci)
	{
		if (gNodes[static_cast<U64>(ci)].parentIndex == idx)
		{
			EmitNodeRecursive(ci, depth + 1, forPreview, out);
		}
	}
}

static String SerializeLayoutToNHUI(bool forPreview)
{
	if (forPreview)
	{
		gPreviewNodeIds.Clear();
		gPreviewNodeIds.Resize(gNodes.Size());
	}
	String out;
	if (!forPreview)
	{
		out.Append("// Generated by Nihility Visual UI Editor\n\n");
	}
	for (I32 i = 0; i < static_cast<I32>(gNodes.Size()); ++i)
	{
		if (gNodes[static_cast<U64>(i)].parentIndex < 0)
		{
			EmitNodeRecursive(i, 0, forPreview, out);
		}
	}
	return out;
}

static void AddNewWidget(UINodeKind kind)
{
	EditableUINode n{};
	n.kind = kind;
	n.parentIndex = (gSelectedIdx >= 0 && gSelectedIdx < static_cast<I32>(gNodes.Size())) ? gSelectedIdx : -1;
	if (n.parentIndex >= 0)
	{
		const UINodeKind pk = gNodes[static_cast<U64>(n.parentIndex)].kind;
		if (pk == UINodeKind::Text || pk == UINodeKind::Button || pk == UINodeKind::Input ||
			pk == UINodeKind::Checkbox || pk == UINodeKind::Slider || pk == UINodeKind::ColorPicker)
		{
			n.parentIndex = gNodes[static_cast<U64>(n.parentIndex)].parentIndex;
		}
	}

	n.id = String(FORMAT, KindKeyword(kind), gNextAutoId++);
	n.rect.pos = { 16_px, 16_px };

	switch (kind)
	{
	case UINodeKind::Panel:
		n.rect.size = { 180_px, 100_px };
		n.flags = UINodeFlags::HasBg | UINodeFlags::HasBorder | UINodeFlags::HasRadius;
		n.bgColor = { 0.14f, 0.16f, 0.21f, 0.92f };
		n.borderColor = { 0.28f, 0.34f, 0.44f, 1.0f };
		n.borderThickness = 1.0f;
		n.cornerRadius = 5.0f;
		break;
	case UINodeKind::Text:
		n.primaryText = "Label";
		n.rect.size = { 140_px, 24_px };
		n.fontSize = 15_px;
		n.flags = UINodeFlags::HasTextColor | UINodeFlags::VerticalCenter | UINodeFlags::Ghost;
		n.textColor = { 0.94f, 0.95f, 0.98f, 1.0f };
		break;
	case UINodeKind::Button:
		n.primaryText = "Button";
		n.rect.size = { 120_px, 30_px };
		n.flags = UINodeFlags::HasBg | UINodeFlags::HasRadius | UINodeFlags::HoverEffect;
		n.bgColor = { 0.24f, 0.48f, 0.78f, 1.0f };
		n.cornerRadius = 4.0f;
		break;
	case UINodeKind::Input:
		n.rect.size = { 160_px, 28_px };
		n.hintText = "Enter text...";
		break;
	case UINodeKind::Checkbox:
		n.primaryText = "Toggle";
		n.rect.size = { 18_px, 18_px };
		break;
	case UINodeKind::Slider:
		n.rect.size = { 160_px, 16_px };
		n.sliderMin = 0.0f;
		n.sliderMax = 1.0f;
		n.sliderValue = 0.5f;
		break;
	case UINodeKind::ColorPicker:
		n.rect.size = { 120_px, 26_px };
		n.flags = UINodeFlags::HasBg;
		n.bgColor = { 0.30f, 0.65f, 0.96f, 1.0f };
		break;
	case UINodeKind::Column:
	case UINodeKind::Row:
		n.rect.size = { 220_px, 120_px };
		n.spacing = 6.0f;
		n.padTop = n.padRight = n.padBottom = n.padLeft = 8.0f;
		break;
	case UINodeKind::Scroll:
		n.rect.size = { 220_px, 160_px };
		n.spacing = 6.0f;
		n.padTop = n.padRight = n.padBottom = n.padLeft = 6.0f;
		break;
	case UINodeKind::Section:
		n.primaryText = "Section";
		n.rect.size = { 200_px, 26_px };
		n.flags = UINodeFlags::HasAccentColor | UINodeFlags::AutoLayout;
		break;
	case UINodeKind::Tabs:
		n.rect.size = { 260_px, 180_px };
		n.flags = UINodeFlags::HasAccentColor;
		break;
	case UINodeKind::Tab:
		n.primaryText = "Tab";
		n.rect.size = { 100_pw, 100_ph };
		break;
	default:
		n.rect.size = { 140_px, 80_px };
		break;
	}

	gNodes.Push(Move(n));
	gSelectedIdx = static_cast<I32>(gNodes.Size()) - 1;
}

static void DeleteNodeSubtree(I32 rootIdx)
{
	if (rootIdx < 0 || rootIdx >= static_cast<I32>(gNodes.Size())) { return; }
	Vector<U8> removeMask(gNodes.Size(), 0);
	removeMask[static_cast<U64>(rootIdx)] = 1;

	bool changed = true;
	while (changed)
	{
		changed = false;
		for (U32 i = 0; i < static_cast<U32>(gNodes.Size()); ++i)
		{
			const I32 p = gNodes[i].parentIndex;
			if (!removeMask[i] && p >= 0 && removeMask[static_cast<U64>(p)])
			{
				removeMask[i] = 1;
				changed = true;
			}
		}
	}

	Vector<I32> remap(gNodes.Size(), -1);
	Vector<EditableUINode> kept;
	kept.Reserve(gNodes.Size());
	for (U32 i = 0; i < static_cast<U32>(gNodes.Size()); ++i)
	{
		if (!removeMask[i])
		{
			remap[i] = static_cast<I32>(kept.Size());
			kept.Push(Move(gNodes[i]));
		}
	}
	for (EditableUINode& n : kept)
	{
		if (n.parentIndex >= 0 && n.parentIndex < static_cast<I32>(remap.Size()))
		{
			n.parentIndex = remap[static_cast<U64>(n.parentIndex)];
		}
	}
	gNodes = Move(kept);
	if (gNodes.Empty()) { gSelectedIdx = -1; }
	else { gSelectedIdx = Math::Clamp(gSelectedIdx, 0, static_cast<I32>(gNodes.Size()) - 1); }
}

static void DuplicateSelectedNode()
{
	if (gSelectedIdx < 0 || gSelectedIdx >= static_cast<I32>(gNodes.Size())) { return; }
	EditableUINode copy = gNodes[static_cast<U64>(gSelectedIdx)];
	if (!copy.id.Empty()) { copy.id = copy.id + "_copy"; }
	copy.rect.pos.x.value += 16.0f;
	copy.rect.pos.y.value += 16.0f;
	gNodes.Push(Move(copy));
	gSelectedIdx = static_cast<I32>(gNodes.Size()) - 1;
}

static bool IsNodeDescendantOf(I32 nodeIdx, I32 potentialAncestor)
{
	I32 cur = nodeIdx;
	for (U32 guard = 0; guard < 64u && cur >= 0 && cur < static_cast<I32>(gNodes.Size()); ++guard)
	{
		if (cur == potentialAncestor) { return true; }
		cur = gNodes[static_cast<U64>(cur)].parentIndex;
	}
	return false;
}

static void ReorderUINode(I32 dragIdx, I32 newParentIdx, I32 targetSiblingIdx, bool placeAfter)
{
	if (dragIdx < 0 || dragIdx >= static_cast<I32>(gNodes.Size())) { return; }
	if (newParentIdx == dragIdx || (newParentIdx >= 0 && IsNodeDescendantOf(newParentIdx, dragIdx))) { return; }

	// Update parent first
	gNodes[static_cast<U64>(dragIdx)].parentIndex = newParentIdx;

	// Build new order of indices in gNodes so dragIdx sits right before/after targetSiblingIdx (or at end)
	Vector<I32> oldOrder;
	oldOrder.Reserve(gNodes.Size());
	for (I32 i = 0; i < static_cast<I32>(gNodes.Size()); ++i)
	{
		if (i == dragIdx) { continue; }
		if (targetSiblingIdx >= 0 && i == targetSiblingIdx && !placeAfter)
		{
			oldOrder.Push(dragIdx);
		}
		oldOrder.Push(i);
		if (targetSiblingIdx >= 0 && i == targetSiblingIdx && placeAfter)
		{
			oldOrder.Push(dragIdx);
		}
	}
	if (targetSiblingIdx < 0)
	{
		oldOrder.Push(dragIdx);
	}

	Vector<I32> oldToNew(gNodes.Size(), -1);
	Vector<EditableUINode> reordered;
	reordered.Reserve(gNodes.Size());
	for (I32 newIdx = 0; newIdx < static_cast<I32>(oldOrder.Size()); ++newIdx)
	{
		const I32 oldIdx = oldOrder[static_cast<U64>(newIdx)];
		oldToNew[static_cast<U64>(oldIdx)] = newIdx;
		reordered.Push(Move(gNodes[static_cast<U64>(oldIdx)]));
	}
	for (EditableUINode& n : reordered)
	{
		if (n.parentIndex >= 0 && n.parentIndex < static_cast<I32>(oldToNew.Size()))
		{
			n.parentIndex = oldToNew[static_cast<U64>(n.parentIndex)];
		}
	}
	gNodes = Move(reordered);
	gSelectedIdx = oldToNew[static_cast<U64>(dragIdx)];
}

static void MoveNodeAmongSiblings(I32 nodeIdx, I32 dir)
{
	if (nodeIdx < 0 || nodeIdx >= static_cast<I32>(gNodes.Size()) || dir == 0) { return; }
	const I32 parent = gNodes[static_cast<U64>(nodeIdx)].parentIndex;
	Vector<I32> siblings;
	for (I32 i = 0; i < static_cast<I32>(gNodes.Size()); ++i)
	{
		if (gNodes[static_cast<U64>(i)].parentIndex == parent) { siblings.Push(i); }
	}
	I32 pos = -1;
	for (I32 k = 0; k < static_cast<I32>(siblings.Size()); ++k)
	{
		if (siblings[static_cast<U64>(k)] == nodeIdx) { pos = k; break; }
	}
	const I32 targetPos = pos + (dir < 0 ? -1 : 1);
	if (pos < 0 || targetPos < 0 || targetPos >= static_cast<I32>(siblings.Size())) { return; }

	const I32 a = siblings[static_cast<U64>(pos)];
	const I32 b = siblings[static_cast<U64>(targetPos)];
	EditableUINode tmp = Move(gNodes[static_cast<U64>(a)]);
	gNodes[static_cast<U64>(a)] = Move(gNodes[static_cast<U64>(b)]);
	gNodes[static_cast<U64>(b)] = Move(tmp);

	// Remap any children whose parentIndex pointed to a or b
	for (EditableUINode& n : gNodes)
	{
		if (n.parentIndex == a) { n.parentIndex = b; }
		else if (n.parentIndex == b) { n.parentIndex = a; }
	}
	gSelectedIdx = b;
}

static bool SaveCurrentLayoutToDisk(bool quiet = false)
{
	if (gEditingPath.Empty()) { gEditingPath = "assets://ui/new_layout.nhui"; }
	if (!gEditingPath.StartsWith("assets://") && !gEditingPath.StartsWith("engine://"))
	{
		gEditingPath = "assets://ui/" + gEditingPath;
	}
	if (!gEditingPath.EndsWith(".nhui")) { gEditingPath += ".nhui"; }

	Path resolved = FileIO::ResolvePath(gEditingPath);
	if (resolved.Empty()) { return false; }
	if (resolved.HasParentPath()) { FileSystem::CreateDirectories(resolved.ParentPath()); }

	const String src = SerializeLayoutToNHUI(false);
	if (!FileIO::WriteFileSync(gEditingPath, src.CStr(), src.Size()))
	{
		return false;
	}
	AssetRegistry::RegisterFile(gEditingPath);
	AssetRegistry::Refresh();
	UILayout::ReloadAll();
	if (!quiet) { Logger::Info("Saved UI layout: ", gEditingPath); }
	return true;
}

static void CollectTreeOrder(I32 parentIdx, U32 depth, Vector<std::pair<I32, U32>>& out)
{
	for (I32 i = 0; i < static_cast<I32>(gNodes.Size()); ++i)
	{
		if (gNodes[static_cast<U64>(i)].parentIndex == parentIdx)
		{
			out.Push({ i, depth });
			CollectTreeOrder(i, depth + 1, out);
		}
	}
}

static void ApplyNodePropertiesLive(I32 idx)
{
	if (idx < 0 || idx >= static_cast<I32>(gNodes.Size()) || idx >= static_cast<I32>(gPreviewNodeIds.Size())) { return; }
	Entity target = gCanvasDoc.Get(gPreviewNodeIds[static_cast<U64>(idx)].View());
	if (!target.Valid() || !Registry::IsAlive(target.Id())) { return; }

	const EditableUINode& nd = gNodes[static_cast<U64>(idx)];
	if (Registry::HasComponent<UIRect>(target.Id()))
	{
		UIRect& r = Registry::GetComponent<UIRect>(target.Id());
		r.pos = nd.rect.pos;
		r.size = nd.rect.size;
		r.anchor = nd.rect.anchor;
	}
	if (Registry::HasComponent<UIColorPicker>(target.Id()))
	{
		if ((nd.flags & UINodeFlags::HasBg) != 0u)
		{
			UI::SetColorPickerColor(target, nd.bgColor, false);
		}
	}
	else if (Registry::HasComponent<UIPanel>(target.Id()))
	{
		UIPanel& p = Registry::GetComponent<UIPanel>(target.Id());
		if ((nd.flags & UINodeFlags::HasBg) != 0u) { p.color = nd.bgColor; }
		p.borderThickness = ((nd.flags & UINodeFlags::HasBorder) != 0u) ? nd.borderThickness : 0.0f;
		p.borderColor = nd.borderColor;
		p.cornerRadius = ((nd.flags & UINodeFlags::HasRadius) != 0u) ? nd.cornerRadius : 0.0f;
	}
	if (Registry::HasComponent<UIText>(target.Id()))
	{
		UIText& t = Registry::GetComponent<UIText>(target.Id());
		t.text = nd.primaryText;
		t.fontSize = nd.fontSize;
		if ((nd.flags & UINodeFlags::HasTextColor) != 0u) { t.color = nd.textColor; }
		if ((nd.flags & UINodeFlags::HasAlignment) != 0u) { t.alignment = nd.textAlignment; }
	}
	else if ((nd.kind == UINodeKind::Button || nd.kind == UINodeKind::Checkbox) &&
		Registry::HasComponent<UIHierarchy>(target.Id()))
	{
		// Only update the internal label of composite Button/Checkbox widgets (never Panel/Container children!)
		const Vector<Entity>& kids = Registry::GetComponent<UIHierarchy>(target.Id()).children;
		for (Entity k : kids)
		{
			if (k.Valid() && Registry::IsAlive(k.Id()) && Registry::HasComponent<UIText>(k.Id()))
			{
				UIText& t = Registry::GetComponent<UIText>(k.Id());
				t.text = nd.primaryText;
				t.fontSize = nd.fontSize;
				if ((nd.flags & UINodeFlags::HasTextColor) != 0u) { t.color = nd.textColor; }
				if ((nd.flags & UINodeFlags::HasAlignment) != 0u) { t.alignment = nd.textAlignment; }
				break;
			}
		}
	}
	if (Registry::HasComponent<UILayoutGroup>(target.Id()))
	{
		UILayoutGroup& lg = Registry::GetComponent<UILayoutGroup>(target.Id());
		lg.spacing = nd.spacing;
		lg.paddingTop = nd.padTop;
		lg.paddingRight = nd.padRight;
		lg.paddingBottom = nd.padBottom;
		lg.paddingLeft = nd.padLeft;
	}
	Entity contentEnt = gCanvasDoc.GetContent(gPreviewNodeIds[static_cast<U64>(idx)].View());
	if (contentEnt.Valid() && contentEnt.Id() != target.Id() && Registry::IsAlive(contentEnt.Id()) &&
		Registry::HasComponent<UILayoutGroup>(contentEnt.Id()))
	{
		UILayoutGroup& lg = Registry::GetComponent<UILayoutGroup>(contentEnt.Id());
		lg.spacing = nd.spacing;
		lg.paddingTop = nd.padTop;
		lg.paddingRight = nd.padRight;
		lg.paddingBottom = nd.padBottom;
		lg.paddingLeft = nd.padLeft;
	}
}

static void SyncSelectionOverlay();

static void RefreshUIEditorLivePreview()
{
	if (!gCanvasFrame.Valid() || !Registry::IsAlive(gCanvasFrame.Id())) { return; }

	gCanvasDoc.Destroy();
	UI::DestroyChildren(gCanvasFrame);
	gSelTop = gSelBot = gSelLeft = gSelRight = {};
	gHandleR = gHandleB = gHandleBR = {};

	const Vector2 canvasSz = Registry::GetComponent<UIRect>(gCanvasFrame.Id()).resolvedSize;
	const String previewSrc = SerializeLayoutToNHUI(true);
	String compileErr;
	gCanvasDoc = UILayout::LoadFromSource(previewSrc.View(), gCanvasFrame, true, &compileErr);
	if (!compileErr.Empty())
	{
		Entity errTxt = UI::CreateText({ { 12_px, 12_px }, { Math::Max(120.0f, canvasSz.x - 24.0f), 40_px } }, "Preview error: " + compileErr, 11_px, true, false, { 0.98f, 0.45f, 0.45f, 1.0f }, gCanvasFrame);
		errTxt.AddComponent<UIIgnoreHitTest>();
	}

	auto MakeOverlay = [&](const Color& col, U32 z) -> Entity {
		Entity e = UI::CreatePanel({ { 0_px, 0_px }, { 2_px, 2_px } }, col, gCanvasFrame);
		Registry::GetComponent<UIRect>(e.Id()).zIndex = z;
		e.AddComponent<UIIgnoreHitTest>();
		e.AddComponent<UIHidden>();
		return e;
	};
	gSelTop   = MakeOverlay(SelectionGold, 1800);
	gSelBot   = MakeOverlay(SelectionGold, 1800);
	gSelLeft  = MakeOverlay(SelectionGold, 1800);
	gSelRight = MakeOverlay(SelectionGold, 1800);
	gHandleR  = MakeOverlay(AccentBlue, 1805);
	gHandleB  = MakeOverlay(AccentBlue, 1805);
	gHandleBR = MakeOverlay({ 0.28f, 0.92f, 0.98f, 1.0f }, 1806);

	UI::MarkNoSerialization(gCanvasFrame, true);
	SyncSelectionOverlay();
}


static void SyncSelectionOverlay()
{
	auto HideAll = []() {
		Entity all[7] = { gSelTop, gSelBot, gSelLeft, gSelRight, gHandleR, gHandleB, gHandleBR };
		for (Entity e : all)
		{
			if (e.Valid() && Registry::IsAlive(e.Id())) { UI::SetHidden(e, true); }
		}
	};

	if (gSelectedIdx < 0 || gSelectedIdx >= static_cast<I32>(gPreviewNodeIds.Size()) ||
		!gCanvasFrame.Valid() || !Registry::IsAlive(gCanvasFrame.Id()))
	{
		HideAll();
		return;
	}

	Entity target = gCanvasDoc.Get(gPreviewNodeIds[static_cast<U64>(gSelectedIdx)].View());
	if (!target.Valid() || !Registry::IsAlive(target.Id()) || !Registry::HasComponent<UIRect>(target.Id()))
	{
		HideAll();
		return;
	}

	const Vector2 canvasAbs = UI::GetAbsoluteUIPosition(gCanvasFrame.Id());
	const Vector2 elemAbs = UI::GetAbsoluteUIPosition(target.Id());
	const Vector2 sz = Registry::GetComponent<UIRect>(target.Id()).resolvedSize;
	const Vector2 rel = elemAbs - canvasAbs;

	constexpr F32 T = 2.0f;
	constexpr F32 H = 8.0f;

	auto Place = [](Entity e, F32 x, F32 y, F32 w, F32 h) {
		if (!e.Valid() || !Registry::IsAlive(e.Id())) { return; }
		UIRect& r = Registry::GetComponent<UIRect>(e.Id());
		r.pos = { UIValue(x), UIValue(y) };
		r.size = { UIValue(w), UIValue(h) };
		UI::SetHidden(e, false);
	};

	Place(gSelTop,   rel.x - 1.0f, rel.y - 1.0f, sz.x + 2.0f, T);
	Place(gSelBot,   rel.x - 1.0f, rel.y + sz.y - 1.0f, sz.x + 2.0f, T);
	Place(gSelLeft,  rel.x - 1.0f, rel.y - 1.0f, T, sz.y + 2.0f);
	Place(gSelRight, rel.x + sz.x - 1.0f, rel.y - 1.0f, T, sz.y + 2.0f);

	Place(gHandleR,  rel.x + sz.x - H * 0.5f, rel.y + sz.y * 0.5f - H * 0.5f, H, H);
	Place(gHandleB,  rel.x + sz.x * 0.5f - H * 0.5f, rel.y + sz.y - H * 0.5f, H, H);
	Place(gHandleBR, rel.x + sz.x - H * 0.5f, rel.y + sz.y - H * 0.5f, H, H);
}

void Editor::OpenUIEditor(bool createNew, StringView virtualPath)
{
	if (!ProjectManager::HasActiveProject()) { return; }

	gDragMode = CanvasDragMode::None;
	gSavedTreeScrollY = 0.0f;
	gSavedPropScrollY = 0.0f;

	if (createNew || virtualPath.Empty())
	{
		gEditingPath = "assets://ui/new_layout.nhui";
		BuildStarterLayout();
	}
	else
	{
		gEditingPath = String(virtualPath);
		CompiledUILayout compiled{};
		String err;
		Path resolved = FileIO::ResolvePath(virtualPath);
		if (!resolved.Empty() && UILayout::CompileFile(resolved, compiled, nullptr, &err))
		{
			LoadFromCompiled(compiled);
		}
		else
		{
			SetStatusToast("Failed to parse '" + gEditingPath + "': " + err, true);
			BuildStarterLayout();
		}
	}

	OpenViewportTab(kTabUIEditor);
	uiEditorDirty = true;
	BuildUIEditorModal();
}

void Editor::BuildUIEditorModal()
{
	uiEditorDirty = false;
	gDragMode = CanvasDragMode::None;

	EditorUI::SaveScrollOffset(gTreeScrollViewport, gSavedTreeScrollY);
	EditorUI::SaveScrollOffset(gPropScrollViewport, gSavedPropScrollY);

	gCanvasDoc.Destroy();
	gTreeScrollViewport = {};
	gPropScrollViewport = {};
	gTreeRowEntities.Clear();
	gTreeDropIndicator = {};
	gTreeDragIdx = -1;
	gTreeDropTargetIdx = -1;
	gTreeDropMode = 0;
	gTreeDraggingActive = false;
	gCanvasFrame = {};
	gSelTop = gSelBot = gSelLeft = gSelRight = {};
	gHandleR = gHandleB = gHandleBR = {};

	if (!ProjectManager::HasActiveProject() || !uiEditorTabContent.Valid() || !Registry::IsAlive(uiEditorTabContent.Id()))
	{
		if (uiEditorTabContent.Valid() && Registry::IsAlive(uiEditorTabContent.Id())) { UI::DestroyChildren(uiEditorTabContent); }
		return;
	}

	if (gNodes.Empty())
	{
		BuildStarterLayout();
	}

	UI::DestroyChildren(uiEditorTabContent);
	F32 cardW = 960.0f;
	F32 cardH = 580.0f;
	if (viewportContainer.Valid() && Registry::IsAlive(viewportContainer.Id()) && Registry::HasComponent<UIRect>(viewportContainer.Id()))
	{
		const UIRect& vr = Registry::GetComponent<UIRect>(viewportContainer.Id());
		const F32 vw = (vr.size.x.value > 100.0f) ? vr.size.x.value : vr.resolvedSize.x;
		const F32 vh = (vr.size.y.value > 100.0f) ? vr.size.y.value : vr.resolvedSize.y;
		if (vw > 100.0f) { cardW = vw; }
		if (vh > 100.0f) { cardH = Math::Max(320.0f, vh - 28.0f); }
	}
	const F32 pad = 10.0f;
	uiEditorCard = UI::CreatePanel({ { 0_px, 0_px }, { 100_pw, 100_ph } }, Surface, uiEditorTabContent);
	const F32 headerH = 42.0f;
	const F32 footerH = 44.0f;
	const F32 bodyY = headerH + 6.0f;
	const F32 bodyH = Math::Max(200.0f, cardH - bodyY - footerH - 8.0f);

	// ---- Header ----
	UI::CreateLabel({ { pad, 10.0f }, { 170_px, 24_px } }, "Visual UI Editor", 17.0f, TextPrimary, uiEditorCard, false, false, true);

	Entity pathIn = UI::CreateTextInput(
		{ { pad + 178.0f, 8_px }, { Math::Max(180.0f, cardW - 440.0f), 26_px } },
		[](const String& txt) { gEditingPath = txt; },
		{}, uiEditorCard, true
	);
	UI::SetTextInputText(pathIn, gEditingPath, "assets://ui/my_layout.nhui");

	String snapLbl = (gSnapPx > 0) ? String(FORMAT, "Snap: ", gSnapPx, "px") : String("Snap: Off");
	UI::CreateButton(
		{ { cardW - pad - 168.0f, 8_px }, { 86_px, 26_px } },
		snapLbl,
		[]() {
		if (gSnapPx == 0) { gSnapPx = 4; }
		else if (gSnapPx == 4) { gSnapPx = 8; }
		else { gSnapPx = 0; }
		uiEditorDirty = true;
	},
		gSnapPx > 0 ? ButtonActive : ButtonIdle,
		uiEditorCard,
		true,
		true
	);

	UI::CreateButton(
		{ { cardW - pad - 76.0f, 8_px }, { 76_px, 26_px } },
		"+ New",
		[]() {
		gEditingPath = "assets://ui/new_layout.nhui";
		BuildStarterLayout();
		uiEditorDirty = true;
	},
		ButtonIdle,
		uiEditorCard,
		true,
		true
	);

	// ---- 3-Pane Body ----
	const F32 leftW = Math::Clamp(cardW * 0.22f, 168.0f, 224.0f);
	const F32 rightW = Math::Clamp(cardW * 0.32f, 236.0f, 340.0f);
	const F32 centerX = pad + leftW + 8.0f;
	const F32 centerW = Math::Max(180.0f, cardW - pad * 2.0f - leftW - rightW - 16.0f);
	const F32 rightX = centerX + centerW + 8.0f;

	// ---- LEFT PANE: Widget Palette + Hierarchy ----
	Entity leftPane = UI::CreatePanel({ { pad, bodyY }, { leftW, bodyH } }, Surface, uiEditorCard);
	UI::SetBorder(leftPane, 1.0f, BorderSubtle, 5.0f);

	F32 ly = 6.0f;
	UI::CreateLabel({ { 8_px, ly }, { leftW - 16.0f, 16_px } }, "ADD WIDGET", 10.5f, TextMuted, leftPane, false, true, true);
	ly += 18.0f;

	struct WidgetDef { const char* lbl; UINodeKind kind; };
	static constexpr WidgetDef kWidgets[] = {
		{ "+ Panel",   UINodeKind::Panel },
		{ "+ Text",    UINodeKind::Text },
		{ "+ Button",  UINodeKind::Button },
		{ "+ Input",   UINodeKind::Input },
		{ "+ Check",   UINodeKind::Checkbox },
		{ "+ Slider",  UINodeKind::Slider },
		{ "+ Color",   UINodeKind::ColorPicker },
		{ "+ Column",  UINodeKind::Column },
		{ "+ Row",     UINodeKind::Row },
		{ "+ Scroll",  UINodeKind::Scroll },
		{ "+ Section", UINodeKind::Section },
		{ "+ Tabs",    UINodeKind::Tabs },
		{ "+ Tab",     UINodeKind::Tab },
	};
	constexpr U32 kWCols = 3;
	const F32 wGap = 4.0f;
	const F32 wBtnW = (leftW - 16.0f - wGap * 2.0f) / 3.0f;
	for (U32 wi = 0; wi < CountOf32(kWidgets); ++wi)
	{
		const U32 c = wi % kWCols;
		const U32 r = wi / kWCols;
		const UINodeKind kind = kWidgets[wi].kind;
		UI::CreateButton(
			{ { 8.0f + (wBtnW + wGap) * (F32)c, ly + (F32)r * 25.0f }, { wBtnW, 22_px } },
			kWidgets[wi].lbl,
			[kind]() {
			AddNewWidget(kind);
			uiEditorDirty = true;
		},
			ButtonIdle,
			leftPane,
			true,
			true
		);
	}
	const U32 wRows = (CountOf32(kWidgets) + kWCols - 1) / kWCols;
	ly += static_cast<F32>(wRows) * 25.0f + 6.0f;

	UI::CreateDivider({ { 8_px, ly }, { leftW - 16.0f, 1_px } }, BorderSubtle, leftPane, true);
	ly += 6.0f;

	UI::CreateLabel({ { 8_px, ly }, { leftW - 16.0f, 18_px } }, "HIERARCHY (Right-Click for actions)", 10.0f, TextMuted, leftPane, false, true, true);
	ly += 22.0f;

	Entity treeHost = UI::CreateContainer({ { 4_px, ly }, { leftW - 8.0f, Math::Max(60.0f, bodyH - ly - 4.0f) } }, leftPane);
	ScrollAreaEntities treeScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, treeHost, true);
	gTreeScrollViewport = treeScroll.viewport;

	Vector<std::pair<I32, U32>> ordered;
	CollectTreeOrder(-1, 0, ordered);
	F32 ty = 2.0f;
	const F32 tRowW = leftW - 24.0f;
	for (U32 ti = 0; ti < static_cast<U32>(ordered.Size()); ++ti)
	{
		const I32 nIdx = ordered[ti].first;
		const U32 depth = ordered[ti].second;
		const EditableUINode& node = gNodes[static_cast<U64>(nIdx)];
		const bool sel = (nIdx == gSelectedIdx);
		const F32 indent = Math::Min(static_cast<F32>(depth) * 12.0f, 48.0f);

		Button row = UI::CreateButton(
			{ { 4.0f + indent, ty }, { Math::Max(60.0f, tRowW - indent), 24_px } },
			"",
			[nIdx]() {
			gSelectedIdx = nIdx;
			uiEditorDirty = true;
		},
			sel ? ButtonActive : SurfaceAlt,
			treeScroll.content,
			true,
			true
		);
		UI::SetBorder(row.entity, sel ? 1.5f : 1.0f, sel ? SelectionGold : BorderSubtle, 3.0f);
		gTreeRowEntities.Push({ nIdx, row.entity });

		String label(FORMAT, "[", KindBadge(node.kind), "] ");
		if (!node.id.Empty()) { label.Append("#", node.id); }
		else if (!node.primaryText.Empty()) { label.Append("\"", node.primaryText, "\""); }
		else { label.Append(KindKeyword(node.kind)); }

		Entity rowTxt = UI::CreateText({ { 6_px, 0_px }, { Math::Max(40.0f, tRowW - indent - 10.0f), 24_px } }, label, 11_px, false, true, TextPrimary, row.entity);
		rowTxt.GetComponent<UIText>().verticalCenter = true;
		rowTxt.AddComponent<UIIgnoreHitTest>();
		ty += 27.0f;
	}
	gTreeDropIndicator = UI::CreatePanel({ { 4_px, 0_px }, { tRowW, 2_px } }, AccentBlue, treeScroll.content);
	gTreeDropIndicator.AddComponent<UIIgnoreHitTest>();
	gTreeDropIndicator.AddComponent<UIHidden>();
	Registry::GetComponent<UIRect>(gTreeDropIndicator.Id()).zIndex = 500;

	UI::CreateContainer({ { 4_px, ty }, { tRowW, 8_px } }, treeScroll.content).AddComponent<UIIgnoreHitTest>();

	// ---- CENTER PANE: Live Interactive Canvas ----
	Entity centerPane = UI::CreatePanel({ { centerX, bodyY }, { centerW, bodyH } }, SurfaceDark, uiEditorCard);
	UI::SetBorder(centerPane, 1.0f, BorderSubtle, 5.0f);

	UI::CreateLabel({ { 8_px, 4_px }, { centerW - 16.0f, 18_px } }, "LIVE CANVAS (Click to select, Drag to move, Drag cyan handles to resize)", 10.5f, TextMuted, centerPane, false, true, true);

	const F32 canvasPad = 10.0f;
	const F32 canvasY = 24.0f;
	const F32 canvasW = Math::Max(160.0f, centerW - canvasPad * 2.0f);
	const F32 canvasH = Math::Max(120.0f, bodyH - canvasY - canvasPad);

	gCanvasFrame = UI::CreatePanel({ { canvasPad, canvasY }, { canvasW, canvasH } }, { 0.06f, 0.07f, 0.09f, 1.0f }, centerPane);
	UI::SetBorder(gCanvasFrame, 1.0f, { 0.25f, 0.30f, 0.40f, 1.0f }, 2.0f);
	gCanvasFrame.AddComponent<UIClipMask>();

	RefreshUIEditorLivePreview();

	// ---- RIGHT PANE: Property Inspector ----
	Entity rightPane = UI::CreatePanel({ { rightX, bodyY }, { rightW, bodyH } }, Surface, uiEditorCard);
	UI::SetBorder(rightPane, 1.0f, BorderSubtle, 5.0f);

	ScrollAreaEntities propScroll = UI::CreateScrollArea({ { 0_px, 0_px }, { 100_pw, 100_ph } }, rightPane, true);
	gPropScrollViewport = propScroll.viewport;

	const F32 pPad = 10.0f;
	const F32 pW = rightW - pPad * 2.0f - 14.0f;
	const F32 lblW = 74.0f;
	const F32 ctrlX = pPad + lblW + 6.0f;
	const F32 ctrlW = Math::Max(140.0f, pW - lblW - 6.0f);
	F32 py = 8.0f;

	if (gSelectedIdx < 0 || gSelectedIdx >= static_cast<I32>(gNodes.Size()))
	{
		Entity emptyTxt = UI::CreateText({ { pPad, py + 8.0f }, { pW, 44_px } }, "Select a widget in the hierarchy or canvas, or Right-Click to add one.", 11_px, true, false, TextMuted, propScroll.content);
		emptyTxt.AddComponent<UIIgnoreHitTest>();
	}
	else
	{
		const I32 selIdx = gSelectedIdx;
		EditableUINode& node = gNodes[static_cast<U64>(selIdx)];

		UIPropertyLayout pl{};
		pl.parent = propScroll.content;
		pl.x = pPad;
		pl.y = py;
		pl.width = pW;
		pl.labelWidth = lblW;
		pl.noSerialization = true;

		pl.SectionHeader(String(FORMAT, "PROPERTIES  [", KindKeyword(node.kind), "]"), SelectionGold);

		// #id
		UI::TextField(pl, "ID (#)", node.id, "UIEd_P_Id",
			[selIdx](const String& txt) {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].id = txt; }
			},
			{}, { .hint = "elementId" });

		// Primary Text
		UI::TextField(pl, "Text", node.primaryText, "UIEd_P_Text",
			[selIdx](const String& txt) {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size()))
				{
					gNodes[static_cast<U64>(selIdx)].primaryText = txt;
					ApplyNodePropertiesLive(selIdx);
				}
			},
			[](const String&) { uiEditorDirty = true; },
			{ .hint = "Label text..." });
		pl.Space(2.0f);

		// Pos X / Y with roomy unit buttons
		const F32 unitW = 28.0f;
		const F32 pairGap = 8.0f;
		const F32 halfValW = (ctrlW - unitW * 2.0f - pairGap - 4.0f) * 0.5f;
		const F32 yColX = ctrlX + halfValW + unitW + pairGap + 2.0f;

		UI::CreateLabel({ { pPad, pl.y }, { lblW, 24_px } }, "Pos X / Y", 11.0f, TextMuted, propScroll.content, false, true, true);
		Entity pxIn = UI::CreateFloatInput({ { ctrlX, pl.y }, { halfValW, 24_px } }, node.rect.pos.x.value, 1, "UIEd_P_PosX", [selIdx](F32 v) {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.pos.x.value = v; ApplyNodePropertiesLive(selIdx); }
		}, propScroll.content, "", 1.0f, true);
		UI::CreateButton(
			{ { ctrlX + halfValW + 2.0f, pl.y }, { UIValue(unitW), 24_px } },
			UnitSuffix(node.rect.pos.x.unit),
			[selIdx]() {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.pos.x.unit = CycleCommonUnit(gNodes[static_cast<U64>(selIdx)].rect.pos.x.unit, 1); uiEditorDirty = true; }
		},
			ButtonIdle,
			propScroll.content,
			true,
			true
		);

		Entity pyIn = UI::CreateFloatInput({ { yColX, pl.y }, { halfValW, 24_px } }, node.rect.pos.y.value, 1, "UIEd_P_PosY", [selIdx](F32 v) {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.pos.y.value = v; ApplyNodePropertiesLive(selIdx); }
		}, propScroll.content, "", 1.0f, true);
		UI::CreateButton(
			{ { yColX + halfValW + 2.0f, pl.y }, { UIValue(unitW), 24_px } },
			UnitSuffix(node.rect.pos.y.unit),
			[selIdx]() {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.pos.y.unit = CycleCommonUnit(gNodes[static_cast<U64>(selIdx)].rect.pos.y.unit, 1); uiEditorDirty = true; }
		},
			ButtonIdle,
			propScroll.content,
			true,
			true
		);
		pl.Advance();

		// Size W / H with roomy unit buttons
		UI::CreateLabel({ { pPad, pl.y }, { lblW, 24_px } }, "Size W / H", 11.0f, TextMuted, propScroll.content, false, true, true);
		Entity swIn = UI::CreateFloatInput({ { ctrlX, pl.y }, { halfValW, 24_px } }, node.rect.size.x.value, 1, "UIEd_P_SizeW", [selIdx](F32 v) {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.size.x.value = Math::Max(1.0f, v); ApplyNodePropertiesLive(selIdx); }
		}, propScroll.content, "", 1.0f, true);
		UI::CreateButton(
			{ { ctrlX + halfValW + 2.0f, pl.y }, { UIValue(unitW), 24_px } },
			UnitSuffix(node.rect.size.x.unit),
			[selIdx]() {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.size.x.unit = CycleCommonUnit(gNodes[static_cast<U64>(selIdx)].rect.size.x.unit, 1); uiEditorDirty = true; }
		},
			ButtonIdle,
			propScroll.content,
			true,
			true
		);

		Entity shIn = UI::CreateFloatInput({ { yColX, pl.y }, { halfValW, 24_px } }, node.rect.size.y.value, 1, "UIEd_P_SizeH", [selIdx](F32 v) {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.size.y.value = Math::Max(1.0f, v); ApplyNodePropertiesLive(selIdx); }
		}, propScroll.content, "", 1.0f, true);
		UI::CreateButton(
			{ { yColX + halfValW + 2.0f, pl.y }, { UIValue(unitW), 24_px } },
			UnitSuffix(node.rect.size.y.unit),
			[selIdx]() {
			if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].rect.size.y.unit = CycleCommonUnit(gNodes[static_cast<U64>(selIdx)].rect.size.y.unit, 1); uiEditorDirty = true; }
		},
			ButtonIdle,
			propScroll.content,
			true,
			true
		);
		pl.Advance();

		// Anchor preset
		Vector<String> anchorNames;
		anchorNames.Reserve(CountOf32(kAnchors));
		for (U32 ai = 0; ai < CountOf32(kAnchors); ++ai) { anchorNames.Push(kAnchors[ai].name); }
		UI::EnumField(pl, "Anchor", static_cast<U32>(FindAnchorPresetIndex(node.rect.anchor)), anchorNames, "UIEd_P_Anc",
			[selIdx](U32 nextIdx) {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size()) && nextIdx < CountOf32(kAnchors))
				{
					gNodes[static_cast<U64>(selIdx)].rect.anchor = kAnchors[nextIdx].val;
					uiEditorDirty = true;
				}
			});

		pl.Divider(2.0f, 7.0f);

		// Background Color RGBA with live swatch
		UI::ColorField(pl, "Bg RGBA", node.bgColor, true, "UIEd_P_Bg",
			[selIdx](const Color& col) {
				if (selIdx < 0 || selIdx >= static_cast<I32>(gNodes.Size())) { return; }
				EditableUINode& nd = gNodes[static_cast<U64>(selIdx)];
				nd.flags |= UINodeFlags::HasBg;
				nd.bgColor = col;
				ApplyNodePropertiesLive(selIdx);
			}, { .dragSpeed = 0.01f });

		// Border thickness & corner radius
		UI::Vec2Field(pl, "Border/Rad", { node.borderThickness, node.cornerRadius }, "UIEd_P_BrdRad",
			[selIdx](const Vector2& v) {
				if (selIdx < 0 || selIdx >= static_cast<I32>(gNodes.Size())) { return; }
				EditableUINode& nd = gNodes[static_cast<U64>(selIdx)];
				nd.borderThickness = Math::Max(0.0f, v.x);
				nd.cornerRadius = Math::Max(0.0f, v.y);
				if (nd.borderThickness > 0.0f) { nd.flags |= UINodeFlags::HasBorder; } else { nd.flags &= ~UINodeFlags::HasBorder; }
				if (nd.cornerRadius > 0.0f) { nd.flags |= UINodeFlags::HasRadius; } else { nd.flags &= ~UINodeFlags::HasRadius; }
				ApplyNodePropertiesLive(selIdx);
			}, { .dragSpeed = 0.15f, .decimals = 1, .axisHints = { "Brd", "Rad", "", "" } });

		// Font size, alignment & text color (for Text / Button)
		if (node.kind == UINodeKind::Text || node.kind == UINodeKind::Button)
		{
			const F32 pairW = (ctrlW - 8.0f) * 0.5f;
			UI::CreateLabel({ { pPad, pl.y }, { lblW, 24_px } }, "Font / Align", 11.0f, TextMuted, propScroll.content, false, true, true);
			UI::CreateFloatInput({ { ctrlX, pl.y }, { pairW, 24_px } }, node.fontSize.value, 1, "UIEd_P_FontSz", [selIdx](F32 v) {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].fontSize = UIValue(Math::Clamp(v, 6.0f, 96.0f)); ApplyNodePropertiesLive(selIdx); }
			}, propScroll.content, "", 0.5f, true);

			const char* alignNames[3] = { "Left", "Center", "Right" };
			const I32 curAlign = static_cast<I32>(node.textAlignment);
			UI::CreateButton(
				{ { ctrlX + pairW + 8.0f, pl.y }, { UIValue(pairW), 24_px } },
				alignNames[curAlign % 3],
				[selIdx]() {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size()))
				{
					EditableUINode& nd = gNodes[static_cast<U64>(selIdx)];
					nd.flags |= UINodeFlags::HasAlignment;
					nd.textAlignment = static_cast<TextAlignment>((static_cast<I32>(nd.textAlignment) + 1) % 3);
					uiEditorDirty = true;
				}
			},
				ButtonIdle,
				propScroll.content,
				true,
				true
			);
			pl.Advance();

			UI::ColorField(pl, "Text RGB", node.textColor, false, "UIEd_P_Tc",
				[selIdx](const Color& col) {
					if (selIdx < 0 || selIdx >= static_cast<I32>(gNodes.Size())) { return; }
					EditableUINode& nd = gNodes[static_cast<U64>(selIdx)];
					nd.flags |= UINodeFlags::HasTextColor;
					nd.textColor = col;
					ApplyNodePropertiesLive(selIdx);
				}, { .dragSpeed = 0.01f });
		}

		// Gap & Padding for layout containers
		if (node.kind == UINodeKind::Column || node.kind == UINodeKind::Row || node.kind == UINodeKind::Scroll || node.kind == UINodeKind::Section)
		{
			UI::Vec2Field(pl, "Gap / Pad", { node.spacing, node.padTop }, "UIEd_P_GapPad",
				[selIdx](const Vector2& v) {
					if (selIdx < 0 || selIdx >= static_cast<I32>(gNodes.Size())) { return; }
					EditableUINode& nd = gNodes[static_cast<U64>(selIdx)];
					nd.spacing = Math::Max(0.0f, v.x);
					nd.padTop = nd.padRight = nd.padBottom = nd.padLeft = Math::Max(0.0f, v.y);
					ApplyNodePropertiesLive(selIdx);
				}, { .dragSpeed = 0.5f, .decimals = 1, .axisHints = { "Gap", "Pad", "", "" } });
		}

		pl.Divider(2.0f, 7.0f);

		// Flags checkboxes (generous spacing)
		auto AddFlagCb = [&](F32 x, F32 y, const char* lbl, U32 flagBit) {
			UI::CreateCheckbox(
				{ { x, y }, { 16_px, 16_px } }, lbl, (node.flags & flagBit) != 0u,
				[selIdx, flagBit](bool checked) {
					if (selIdx < 0 || selIdx >= static_cast<I32>(gNodes.Size())) { return; }
					if (checked) { gNodes[static_cast<U64>(selIdx)].flags |= flagBit; }
					else { gNodes[static_cast<U64>(selIdx)].flags &= ~flagBit; }
					uiEditorDirty = true;
				},
				propScroll.content, true
			);
		};

		const F32 cbColW = pW / 3.0f;
		AddFlagCb(pPad, pl.y, "Hover", UINodeFlags::HoverEffect);
		AddFlagCb(pPad + cbColW, pl.y, "Clip", UINodeFlags::Clip);
		AddFlagCb(pPad + cbColW * 2.0f, pl.y, "Ghost", UINodeFlags::Ghost);
		pl.Space(26.0f);

		// Action binding (onClick / onChange)
		UI::TextField(pl, "onClick", node.onClick, "UIEd_P_OnClick",
			[selIdx](const String& txt) {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].onClick = txt; }
			},
			{}, { .hint = "ActionName" });

		UI::TextField(pl, "onChange", node.onChange, "UIEd_P_OnChange",
			[selIdx](const String& txt) {
				if (selIdx >= 0 && selIdx < static_cast<I32>(gNodes.Size())) { gNodes[static_cast<U64>(selIdx)].onChange = txt; }
			},
			{}, { .hint = "ActionName" });

		py = pl.y + 4.0f;
	}
	UI::CreateContainer({ { pPad, py }, { pW, 12_px } }, propScroll.content).AddComponent<UIIgnoreHitTest>();

	EditorUI::RestoreScrollOffset(treeScroll.viewport, gSavedTreeScrollY);
	EditorUI::RestoreScrollOffset(propScroll.viewport, gSavedPropScrollY);

	// ---- Footer ----
	const F32 footY = cardH - footerH + 6.0f;

	UI::CreateButton(
		{ { pad, footY }, { 124_px, 30_px } },
		"Open Source",
		[]() {
		Path p = FileIO::ResolvePath(gEditingPath);
		if (p.Empty() || !FileSystem::IsFile(p))
		{
			if (!SaveCurrentLayoutToDisk(true))
			{
				SetStatusToast("Save layout first before opening source.", true);
				return;
			}
			assetBrowserDirty = true;
			p = FileIO::ResolvePath(gEditingPath);
		}
		if (!p.Empty() && Platform::OpenPathInExplorer(p))
		{
			SetStatusToast("Opened '" + gEditingPath + "'.", false, 2.5);
		}
		else
		{
			SetStatusToast("Could not open '" + gEditingPath + "' in external editor.", true);
		}
	},
		ButtonIdle,
		uiEditorCard,
		true,
		true
	);

	UI::CreateButton({ { cardW - pad - 228.0f, footY }, { 116_px, 30_px } }, "Save (.nhui)", []() {
		if (SaveCurrentLayoutToDisk())
		{
			assetBrowserDirty = true;
			SetStatusToast("Saved UI layout '" + gEditingPath + "'.");
		}
		else
		{
			SetStatusToast("Failed to save UI layout.", true);
		}
	}, PlayActive, uiEditorCard, true, true);

	UI::CreateButton({ { cardW - pad - 104.0f, footY }, { 104_px, 30_px } }, "Close Tab", []() {
		UI::ClearFocus();
		gCanvasDoc.Destroy();
		UI::SetTabHidden(viewportTabBar.root, kTabUIEditor, true);
	}, ButtonIdle, uiEditorCard, true, true);

	UI::MarkNoSerialization(uiEditorTabContent, true);
	BringContextMenuToFront();
}

void Editor::UpdateUIEditorCanvas()
{
	if (!gCanvasFrame.Valid() || !Registry::IsAlive(gCanvasFrame.Id())) { return; }

	SyncSelectionOverlay();

	const Vector2 mouse = Input::MousePosition();
	const Vector2 canvasPos = UI::GetAbsoluteUIPosition(gCanvasFrame.Id());
	const Vector2 canvasSz = Registry::GetComponent<UIRect>(gCanvasFrame.Id()).resolvedSize;
	const bool inCanvas = UI::PointInRect(mouse, canvasPos, canvasSz);

	// Right-click context menu on Live Canvas or Widget Hierarchy
	if (Input::OnButtonDown(ButtonCode::RightMouse))
	{
		I32 hitNode = -1;
		bool inTree = false;

		if (gTreeScrollViewport.Valid() && Registry::IsAlive(gTreeScrollViewport.Id()) &&
			Registry::HasComponent<UIRect>(gTreeScrollViewport.Id()))
		{
			const Vector2 tp = UI::GetAbsoluteUIPosition(gTreeScrollViewport.Id());
			const Vector2 ts = Registry::GetComponent<UIRect>(gTreeScrollViewport.Id()).resolvedSize;
			if (UI::PointInRect(mouse, tp, ts))
			{
				inTree = true;
				for (U32 i = 0; i < static_cast<U32>(gTreeRowEntities.Size()); ++i)
				{
					Entity rowE = gTreeRowEntities[i].second;
					if (!rowE.Valid() || !Registry::IsAlive(rowE.Id()) || !Registry::HasComponent<UIRect>(rowE.Id())) { continue; }
					const Vector2 rp = UI::GetAbsoluteUIPosition(rowE.Id());
					const Vector2 rs = Registry::GetComponent<UIRect>(rowE.Id()).resolvedSize;
					if (UI::PointInRect(mouse, rp, rs))
					{
						hitNode = gTreeRowEntities[i].first;
						break;
					}
				}
			}
		}

		if (!inTree && inCanvas)
		{
			for (I32 i = static_cast<I32>(gPreviewNodeIds.Size()) - 1; i >= 0; --i)
			{
				Entity e = gCanvasDoc.Get(gPreviewNodeIds[static_cast<U64>(i)].View());
				if (!e.Valid() || !Registry::IsAlive(e.Id()) || !Registry::HasComponent<UIRect>(e.Id())) { continue; }
				const UIRect& r = Registry::GetComponent<UIRect>(e.Id());
				if (r.cascadedHidden) { continue; }
				if (UI::PointInRect(mouse, UI::GetAbsoluteUIPosition(e.Id()), r.resolvedSize))
				{
					hitNode = i;
					break;
				}
			}
		}

		if (inTree || inCanvas)
		{
			Vector<ContextMenuItem> items;
			if (hitNode >= 0 && hitNode < static_cast<I32>(gNodes.Size()))
			{
				if (hitNode != gSelectedIdx)
				{
					gSelectedIdx = hitNode;
					uiEditorDirty = true;
				}
				items.Push({ "+ Add Child Panel",  "", []() { AddNewWidget(UINodeKind::Panel); uiEditorDirty = true; } });
				items.Push({ "+ Add Child Text",   "", []() { AddNewWidget(UINodeKind::Text); uiEditorDirty = true; } });
				items.Push({ "+ Add Child Button", "", []() { AddNewWidget(UINodeKind::Button); uiEditorDirty = true; } });
				items.Push({ "+ Add Child Column", "", []() { AddNewWidget(UINodeKind::Column); uiEditorDirty = true; } });
				items.Push({ "+ Add Child Row",    "", []() { AddNewWidget(UINodeKind::Row); uiEditorDirty = true; } });
				items.Push(ContextMenuItem::Separator());
				items.Push({ "Move Up",   "", [hitNode]() { MoveNodeAmongSiblings(hitNode, -1); uiEditorDirty = true; } });
				items.Push({ "Move Down", "", [hitNode]() { MoveNodeAmongSiblings(hitNode,  1); uiEditorDirty = true; } });
				items.Push({ "Duplicate", "", []() { DuplicateSelectedNode(); uiEditorDirty = true; } });
				items.Push(ContextMenuItem::Separator());
				items.Push({ "Delete Widget", "Del", [hitNode]() { DeleteNodeSubtree(hitNode); uiEditorDirty = true; }, false, true, false });
			}
			else
			{
				gSelectedIdx = -1;
				items.Push({ "+ Add Panel",  "", []() { AddNewWidget(UINodeKind::Panel); uiEditorDirty = true; } });
				items.Push({ "+ Add Text",   "", []() { AddNewWidget(UINodeKind::Text); uiEditorDirty = true; } });
				items.Push({ "+ Add Button", "", []() { AddNewWidget(UINodeKind::Button); uiEditorDirty = true; } });
				items.Push({ "+ Add Column", "", []() { AddNewWidget(UINodeKind::Column); uiEditorDirty = true; } });
				items.Push({ "+ Add Row",    "", []() { AddNewWidget(UINodeKind::Row); uiEditorDirty = true; } });
				items.Push(ContextMenuItem::Separator());
				items.Push({ "Save (.nhui)", "", []() {
					if (SaveCurrentLayoutToDisk()) { assetBrowserDirty = true; SetStatusToast("Saved '" + gEditingPath + "'."); }
					else { SetStatusToast("Failed to save UI layout.", true); }
				} });
			}
			OpenContextMenu(mouse, Move(items));
			return;
		}
	}

	if (IsContextMenuOpen()) { return; }

	// ---- Widget Hierarchy Drag-and-Drop (Reorder / Reparent / Unparent) ----
	{
		enum : U8 { DropNone = 0, DropBefore = 1, DropInto = 2, DropAfter = 3, DropRootEnd = 4 };

		auto HideInd = []() {
			if (gTreeDropIndicator.Valid() && Registry::IsAlive(gTreeDropIndicator.Id()))
			{
				UI::SetHidden(gTreeDropIndicator, true);
			}
		};

		auto InTreeViewport = [&](const Vector2& pt) -> bool {
			if (!gTreeScrollViewport.Valid() || !Registry::IsAlive(gTreeScrollViewport.Id()) ||
				!Registry::HasComponent<UIRect>(gTreeScrollViewport.Id())) { return false; }
			const Vector2 vp = UI::GetAbsoluteUIPosition(gTreeScrollViewport.Id());
			const Vector2 vs = Registry::GetComponent<UIRect>(gTreeScrollViewport.Id()).resolvedSize;
			return UI::PointInRect(pt, vp, vs);
		};

		if (Input::OnButtonDown(ButtonCode::LeftMouse) && InTreeViewport(mouse))
		{
			gTreeDragIdx = -1;
			gTreeDropTargetIdx = -1;
			gTreeDropMode = DropNone;
			gTreeDraggingActive = false;
			HideInd();

			for (U32 i = 0; i < static_cast<U32>(gTreeRowEntities.Size()); ++i)
			{
				Entity rowE = gTreeRowEntities[i].second;
				if (!rowE.Valid() || !Registry::IsAlive(rowE.Id()) || !Registry::HasComponent<UIRect>(rowE.Id())) { continue; }
				const Vector2 rp = UI::GetAbsoluteUIPosition(rowE.Id());
				const Vector2 rs = Registry::GetComponent<UIRect>(rowE.Id()).resolvedSize;
				if (UI::PointInRect(mouse, rp, rs))
				{
					gTreeDragIdx = gTreeRowEntities[i].first;
					gTreeDragStartPos = mouse;
					break;
				}
			}
		}

		if (gTreeDragIdx >= 0 && Input::ButtonDown(ButtonCode::LeftMouse))
		{
			if (!gTreeDraggingActive && mouse.Distance(gTreeDragStartPos) > 5.0f)
			{
				gTreeDraggingActive = true;
			}

			if (gTreeDraggingActive)
			{
				gTreeDropTargetIdx = -1;
				gTreeDropMode = DropNone;
				Entity hitRowE{};

				if (InTreeViewport(mouse))
				{
					constexpr F32 HalfGap = 2.0f;
					F32 lastBottom = -1e9f;
					for (U32 i = 0; i < static_cast<U32>(gTreeRowEntities.Size()); ++i)
					{
						Entity rowE = gTreeRowEntities[i].second;
						if (!rowE.Valid() || !Registry::IsAlive(rowE.Id()) || !Registry::HasComponent<UIRect>(rowE.Id())) { continue; }
						const Vector2 rp = UI::GetAbsoluteUIPosition(rowE.Id());
						const F32 rh = Math::Max(1.0f, Registry::GetComponent<UIRect>(rowE.Id()).resolvedSize.y);
						lastBottom = Math::Max(lastBottom, rp.y + rh);

						if (mouse.y >= (rp.y - HalfGap) && mouse.y <= (rp.y + rh + HalfGap))
						{
							const I32 cand = gTreeRowEntities[i].first;
							if (cand == gTreeDragIdx || IsNodeDescendantOf(cand, gTreeDragIdx)) { continue; }
							const F32 relY = (mouse.y - rp.y) / rh;
							gTreeDropTargetIdx = cand;
							hitRowE = rowE;
							if (relY < 0.25f)      { gTreeDropMode = DropBefore; }
							else if (relY > 0.75f) { gTreeDropMode = DropAfter; }
							else                   { gTreeDropMode = DropInto; }
							break;
						}
					}
					if (gTreeDropMode == DropNone && (gTreeRowEntities.Empty() || mouse.y > (lastBottom + HalfGap)))
					{
						gTreeDropMode = DropRootEnd;
					}
				}

				if (gTreeDropIndicator.Valid() && Registry::IsAlive(gTreeDropIndicator.Id()))
				{
					if ((gTreeDropMode == DropBefore || gTreeDropMode == DropAfter) && hitRowE.Valid() && Registry::IsAlive(hitRowE.Id()))
					{
						const UIRect& tr = Registry::GetComponent<UIRect>(hitRowE.Id());
						UIRect& ir = Registry::GetComponent<UIRect>(gTreeDropIndicator.Id());
						ir.pos.x = UIValue(tr.resolvedPos.x);
						ir.pos.y = UIValue((gTreeDropMode == DropBefore) ? (tr.resolvedPos.y - 2.0f) : (tr.resolvedPos.y + tr.resolvedSize.y + 1.0f));
						ir.size.x = UIValue(tr.resolvedSize.x);
						UI::SetHidden(gTreeDropIndicator, false);
					}
					else if (gTreeDropMode == DropRootEnd)
					{
						F32 endY = 4.0f, endW = 160.0f;
						if (!gTreeRowEntities.Empty())
						{
							Entity lastR = gTreeRowEntities.Back().second;
							if (lastR.Valid() && Registry::IsAlive(lastR.Id()))
							{
								const UIRect& lr = Registry::GetComponent<UIRect>(lastR.Id());
								endY = lr.resolvedPos.y + lr.resolvedSize.y + 2.0f;
								endW = Math::Max(80.0f, lr.resolvedPos.x + lr.resolvedSize.x - 4.0f);
							}
						}
						UIRect& ir = Registry::GetComponent<UIRect>(gTreeDropIndicator.Id());
						ir.pos.x = 4_px;
						ir.pos.y = UIValue(endY);
						ir.size.x = UIValue(endW);
						UI::SetHidden(gTreeDropIndicator, false);
					}
					else
					{
						HideInd();
					}
				}

				for (U32 i = 0; i < static_cast<U32>(gTreeRowEntities.Size()); ++i)
				{
					const I32 nid = gTreeRowEntities[i].first;
					const Entity re = gTreeRowEntities[i].second;
					if (gTreeDropMode == DropInto && nid == gTreeDropTargetIdx)
					{
						UI::SetBorder(re, 2.0f, AccentBlue, 3.0f);
					}
					else if (nid == gTreeDragIdx)
					{
						UI::SetBorder(re, 1.5f, SelectionGold, 3.0f);
					}
					else
					{
						const bool isSel = (nid == gSelectedIdx);
						UI::SetBorder(re, isSel ? 1.5f : 1.0f, isSel ? SelectionGold : BorderSubtle, 3.0f);
					}
				}
			}
		}

		if (gTreeDragIdx >= 0 && !Input::ButtonDown(ButtonCode::LeftMouse))
		{
			HideInd();
			if (gTreeDraggingActive && gTreeDropMode != DropNone)
			{
				if (gTreeDropMode == DropInto && gTreeDropTargetIdx >= 0)
				{
					ReorderUINode(gTreeDragIdx, gTreeDropTargetIdx, -1, true);
					uiEditorDirty = true;
				}
				else if (gTreeDropMode == DropRootEnd)
				{
					ReorderUINode(gTreeDragIdx, -1, -1, true);
					uiEditorDirty = true;
				}
				else if ((gTreeDropMode == DropBefore || gTreeDropMode == DropAfter) && gTreeDropTargetIdx >= 0)
				{
					const I32 targetParent = gNodes[static_cast<U64>(gTreeDropTargetIdx)].parentIndex;
					ReorderUINode(gTreeDragIdx, targetParent, gTreeDropTargetIdx, gTreeDropMode == DropAfter);
					uiEditorDirty = true;
				}
			}
			gTreeDragIdx = -1;
			gTreeDropTargetIdx = -1;
			gTreeDropMode = DropNone;
			gTreeDraggingActive = false;
		}
	}

	if (Input::OnButtonDown(ButtonCode::LeftMouse) && inCanvas)
	{
		UI::ClearFocus();

		// 1. Check resize handles on currently selected widget
		auto HitHandle = [&](Entity h) -> bool {
			if (!h.Valid() || !Registry::IsAlive(h.Id()) || Registry::HasComponent<UIHidden>(h.Id())) { return false; }
			const Vector2 p = UI::GetAbsoluteUIPosition(h.Id());
			const Vector2 s = Registry::GetComponent<UIRect>(h.Id()).resolvedSize;
			return UI::PointInRect(mouse, p - Vector2(3.0f, 3.0f), s + Vector2(6.0f, 6.0f));
		};

		CanvasDragMode hitMode = CanvasDragMode::None;
		if (gSelectedIdx >= 0 && gSelectedIdx < static_cast<I32>(gNodes.Size()))
		{
			if (HitHandle(gHandleBR))     { hitMode = CanvasDragMode::ResizeBR; }
			else if (HitHandle(gHandleR)) { hitMode = CanvasDragMode::ResizeR; }
			else if (HitHandle(gHandleB)) { hitMode = CanvasDragMode::ResizeB; }
		}

		// 2. Otherwise pick deepest widget under cursor
		if (hitMode == CanvasDragMode::None)
		{
			I32 hitIdx = -1;
			for (I32 i = static_cast<I32>(gPreviewNodeIds.Size()) - 1; i >= 0; --i)
			{
				Entity e = gCanvasDoc.Get(gPreviewNodeIds[static_cast<U64>(i)].View());
				if (!e.Valid() || !Registry::IsAlive(e.Id()) || !Registry::HasComponent<UIRect>(e.Id())) { continue; }
				const UIRect& r = Registry::GetComponent<UIRect>(e.Id());
				if (r.cascadedHidden) { continue; }
				const Vector2 p = UI::GetAbsoluteUIPosition(e.Id());
				if (UI::PointInRect(mouse, p, r.resolvedSize))
				{
					hitIdx = i;
					break;
				}
			}

			if (hitIdx != -1)
			{
				const bool changedSel = (hitIdx != gSelectedIdx);
				gSelectedIdx = hitIdx;
				hitMode = CanvasDragMode::Move;
				if (changedSel) { SyncSelectionOverlay(); }
			}
			else
			{
				gSelectedIdx = -1;
				uiEditorDirty = true;
				return;
			}
		}

		if (hitMode != CanvasDragMode::None && gSelectedIdx >= 0 && gSelectedIdx < static_cast<I32>(gNodes.Size()))
		{
			gDragMode = hitMode;
			gDragStartMouse = mouse;
			gDragStartRect = gNodes[static_cast<U64>(gSelectedIdx)].rect;
			gDragStartParentSize = canvasSz;
			const I32 pIdx = gNodes[static_cast<U64>(gSelectedIdx)].parentIndex;
			if (pIdx >= 0 && pIdx < static_cast<I32>(gPreviewNodeIds.Size()))
			{
				Entity pe = gCanvasDoc.Get(gPreviewNodeIds[static_cast<U64>(pIdx)].View());
				if (pe.Valid() && Registry::IsAlive(pe.Id()) && Registry::HasComponent<UIRect>(pe.Id()))
				{
					gDragStartParentSize = Registry::GetComponent<UIRect>(pe.Id()).resolvedSize;
				}
			}
		}
	}

	if (gDragMode != CanvasDragMode::None && Input::ButtonDown(ButtonCode::LeftMouse) &&
		gSelectedIdx >= 0 && gSelectedIdx < static_cast<I32>(gNodes.Size()))
	{
		const Vector2 d = mouse - gDragStartMouse;
		EditableUINode& node = gNodes[static_cast<U64>(gSelectedIdx)];

		auto SnapF = [](F32 v) -> F32 {
			if (gSnapPx <= 0) { return std::round(v); }
			return std::round(v / static_cast<F32>(gSnapPx)) * static_cast<F32>(gSnapPx);
		};

		auto DeltaForUnit = [&](F32 dPx, UIUnit u, bool isX) -> F32 {
			if (u == UIUnit::Pixel) { return dPx; }
			const F32 ref = Math::Max(1.0f, isX ? gDragStartParentSize.x : gDragStartParentSize.y);
			return (dPx / ref) * 100.0f;
		};

		if (gDragMode == CanvasDragMode::Move)
		{
			node.rect.pos.x.value = SnapF(gDragStartRect.pos.x.value + DeltaForUnit(d.x, node.rect.pos.x.unit, true));
			node.rect.pos.y.value = SnapF(gDragStartRect.pos.y.value + DeltaForUnit(d.y, node.rect.pos.y.unit, false));
		}
		else
		{
			if (gDragMode == CanvasDragMode::ResizeR || gDragMode == CanvasDragMode::ResizeBR)
			{
				node.rect.size.x.value = Math::Max(8.0f, SnapF(gDragStartRect.size.x.value + DeltaForUnit(d.x, node.rect.size.x.unit, true)));
			}
			if (gDragMode == CanvasDragMode::ResizeB || gDragMode == CanvasDragMode::ResizeBR)
			{
				node.rect.size.y.value = Math::Max(8.0f, SnapF(gDragStartRect.size.y.value + DeltaForUnit(d.y, node.rect.size.y.unit, false)));
			}
		}

		// Live-update preview entity rect smoothly without full modal rebuild during drag
		Entity target = gCanvasDoc.Get(gPreviewNodeIds[static_cast<U64>(gSelectedIdx)].View());
		if (target.Valid() && Registry::IsAlive(target.Id()) && Registry::HasComponent<UIRect>(target.Id()))
		{
			UIRect& r = Registry::GetComponent<UIRect>(target.Id());
			r.pos = node.rect.pos;
			r.size = node.rect.size;
		}
	}

	if (gDragMode != CanvasDragMode::None && !Input::ButtonDown(ButtonCode::LeftMouse))
	{
		gDragMode = CanvasDragMode::None;
		uiEditorDirty = true;
	}
}

