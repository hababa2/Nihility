#include "UILanguage.hpp"

#include "Core/File.hpp"
#include "Core/Logger.hpp"
#include "Core/DataWriter.hpp"
#include "Core/DataReader.hpp"
#include "Resources/AssetRegistry.hpp"
#include "Projects/ProjectManager.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

static constexpr U32 kUIBinaryMagic = 0x4955484Eu; // "NHUI"
static constexpr U32 kUIBinaryVersion = 1;

static String TrimSV(StringView sv)
{
	U64 s = 0;
	while (s < sv.Size() && (sv[s] == ' ' || sv[s] == '\t' || sv[s] == '\r' || sv[s] == '\n')) { ++s; }
	U64 e = sv.Size();
	while (e > s && (sv[e - 1] == ' ' || sv[e - 1] == '\t' || sv[e - 1] == '\r' || sv[e - 1] == '\n')) { --e; }
	return String(sv.SubString(s, e - s));
}

static String ToLowerStr(StringView sv)
{
	String out(sv);
	out.ToLower();
	return out;
}

static String StripComments(StringView source)
{
	String out;
	out.Reserve(source.Size());
	bool inQuote = false;
	bool inBlock = false;
	for (U64 i = 0; i < source.Size(); ++i)
	{
		const C c = source[i];
		const C next = (i + 1 < source.Size()) ? source[i + 1] : '\0';

		if (inBlock)
		{
			if (c == '*' && next == '/')
			{
				inBlock = false;
				++i;
			}
			else if (c == '\n')
			{
				out.Push('\n');
			}
			continue;
		}

		if (inQuote)
		{
			out.Push(c);
			if (c == '\\' && i + 1 < source.Size())
			{
				out.Push(source[++i]);
			}
			else if (c == '"')
			{
				inQuote = false;
			}
			continue;
		}

		if (c == '"')
		{
			inQuote = true;
			out.Push(c);
		}
		else if (c == '/' && next == '/')
		{
			while (i < source.Size() && source[i] != '\n') { ++i; }
			if (i < source.Size() && source[i] == '\n') { out.Push('\n'); }
		}
		else if (c == '/' && next == '*')
		{
			inBlock = true;
			++i;
		}
		else
		{
			out.Push(c);
		}
	}
	return out;
}

struct LogicalLine
{
	I32 indent = 0;
	U32 lineNumber = 0;
	String text;
};

static Vector<LogicalLine> SplitLogicalLines(StringView cleaned)
{
	Vector<LogicalLine> lines;
	U32 lineNum = 0;
	U64 pos = 0;

	while (pos < cleaned.Size())
	{
		++lineNum;
		U64 nl = pos;
		while (nl < cleaned.Size() && cleaned[nl] != '\n') { ++nl; }

		StringView rawLine = cleaned.SubString(pos, nl - pos);
		pos = (nl < cleaned.Size()) ? (nl + 1) : nl;

		I32 indent = 0;
		U64 i = 0;
		while (i < rawLine.Size())
		{
			if (rawLine[i] == ' ') { ++indent; ++i; }
			else if (rawLine[i] == '\t') { indent += 4; ++i; }
			else { break; }
		}

		String trimmed = TrimSV(rawLine.SubString(i, rawLine.Size() - i));
		if (trimmed.Empty()) { continue; }

		// Pipe continuation: previous line ended with '|' OR this line starts with '|'
		if (!lines.Empty())
		{
			const bool prevTrailingPipe = !lines.Back().text.Empty() && lines.Back().text.Back() == '|';
			const bool curLeadingPipe = (trimmed[0] == '|');
			if (prevTrailingPipe)
			{
				lines.Back().text += " ";
				lines.Back().text += trimmed;
				continue;
			}
			if (curLeadingPipe)
			{
				lines.Back().text += " ";
				lines.Back().text += trimmed;
				continue;
			}
		}

		lines.Push({ indent, lineNum, Move(trimmed) });
	}

	return lines;
}

static Vector<String> SplitPipeSegments(StringView line)
{
	Vector<String> segments;
	bool inQuote = false;
	I32 parenDepth = 0;
	U64 start = 0;

	for (U64 i = 0; i < line.Size(); ++i)
	{
		const C c = line[i];
		if (inQuote)
		{
			if (c == '\\' && i + 1 < line.Size()) { ++i; }
			else if (c == '"') { inQuote = false; }
			continue;
		}
		if (c == '"') { inQuote = true; }
		else if (c == '(') { ++parenDepth; }
		else if (c == ')' && parenDepth > 0) { --parenDepth; }
		else if (c == '|' && parenDepth == 0)
		{
			String seg = TrimSV(line.SubString(start, i - start));
			if (!seg.Empty()) { segments.Push(Move(seg)); }
			start = i + 1;
		}
	}

	String tail = TrimSV(line.SubString(start, line.Size() - start));
	if (!tail.Empty()) { segments.Push(Move(tail)); }
	return segments;
}

struct Token
{
	String text;
	bool isQuoted = false;
};

static Vector<Token> TokenizeSegment(StringView seg)
{
	Vector<Token> tokens;
	U64 i = 0;
	while (i < seg.Size())
	{
		while (i < seg.Size() && (seg[i] == ' ' || seg[i] == '\t' || seg[i] == ',')) { ++i; }
		if (i >= seg.Size()) { break; }

		if (seg[i] == '"')
		{
			++i;
			String val;
			while (i < seg.Size() && seg[i] != '"')
			{
				if (seg[i] == '\\' && i + 1 < seg.Size())
				{
					++i;
					switch (seg[i])
					{
					case 'n': val.Push('\n'); break;
					case 't': val.Push('\t'); break;
					case '"': val.Push('"'); break;
					case '\\': val.Push('\\'); break;
					default: val.Push(seg[i]); break;
					}
				}
				else
				{
					val.Push(seg[i]);
				}
				++i;
			}
			if (i < seg.Size() && seg[i] == '"') { ++i; }
			tokens.Push({ Move(val), true });
		}
		else if (seg[i] == '-' && i + 1 < seg.Size() && seg[i + 1] == '>')
		{
			tokens.Push({ String("->"), false });
			i += 2;
		}
		else if (seg[i] == '=')
		{
			tokens.Push({ String("="), false });
			++i;
		}
		else
		{
			U64 start = i;
			I32 parenDepth = 0;
			while (i < seg.Size())
			{
				const C c = seg[i];
				if (c == '(') { ++parenDepth; ++i; continue; }
				if (c == ')' && parenDepth > 0) { --parenDepth; ++i; continue; }
				if (parenDepth == 0 && (c == ' ' || c == '\t' || c == ',' || c == '=' ||
					(c == '-' && i + 1 < seg.Size() && seg[i + 1] == '>')))
				{
					break;
				}
				++i;
			}
			if (i > start)
			{
				tokens.Push({ String(seg.SubString(start, i - start)), false });
			}
		}
	}
	return tokens;
}

static bool TryParseFloatStrict(StringView sv, F32& outVal)
{
	if (sv.Empty()) { return false; }
	String s(sv);
	char* endPtr = nullptr;
	F32 v = std::strtof(s.CStr(), &endPtr);
	if (!endPtr || endPtr == s.CStr() || *endPtr != '\0') { return false; }
	outVal = v;
	return true;
}

static bool TryParseUIValue(StringView raw, UIValue& outVal)
{
	if (raw.Empty()) { return false; }
	String s(raw);
	char* endPtr = nullptr;
	F32 num = std::strtof(s.CStr(), &endPtr);
	if (!endPtr || endPtr == s.CStr()) { return false; }

	StringView unitStr(endPtr, static_cast<U64>((s.CStr() + s.Length()) - endPtr));
	UIUnit unit = UIUnit::Pixel;
	switch (HashCI(unitStr))
	{
	case ""_HashCI:
	case "px"_HashCI:   unit = UIUnit::Pixel; break;
	case "%"_HashCI:
	case "per"_HashCI:  unit = UIUnit::Percent; break;
	case "pw"_HashCI:   unit = UIUnit::ParentWidth; break;
	case "ph"_HashCI:   unit = UIUnit::ParentHeight; break;
	case "pmin"_HashCI: unit = UIUnit::ParentMin; break;
	case "pmax"_HashCI: unit = UIUnit::ParentMax; break;
	case "vw"_HashCI:   unit = UIUnit::ViewportWidth; break;
	case "vh"_HashCI:   unit = UIUnit::ViewportHeight; break;
	case "vmin"_HashCI: unit = UIUnit::ViewportMin; break;
	case "vmax"_HashCI: unit = UIUnit::ViewportMax; break;
	case "in"_HashCI:   unit = UIUnit::Inch; break;
	case "cm"_HashCI:   unit = UIUnit::Centimeters; break;
	case "mm"_HashCI:   unit = UIUnit::Millimeters; break;
	case "em"_HashCI:   unit = UIUnit::Em; break;
	case "rem"_HashCI:  unit = UIUnit::Rem; break;
	default: return false;
	}

	outVal = UIValue(num, unit);
	return true;
}

static I32 HexDigit(C c)
{
	if (c >= '0' && c <= '9') { return c - '0'; }
	if (c >= 'a' && c <= 'f') { return 10 + (c - 'a'); }
	if (c >= 'A' && c <= 'F') { return 10 + (c - 'A'); }
	return -1;
}

static bool TryParseColor(StringView raw, Color& outColor)
{
	if (raw.Empty()) { return false; }

	switch (HashCI(raw))
	{
	case "transparent"_HashCI: outColor = { 0.0f, 0.0f, 0.0f, 0.0f }; return true;
	case "white"_HashCI:       outColor = { 1.0f, 1.0f, 1.0f, 1.0f }; return true;
	case "black"_HashCI:       outColor = { 0.0f, 0.0f, 0.0f, 1.0f }; return true;
	case "red"_HashCI:         outColor = { 0.90f, 0.25f, 0.25f, 1.0f }; return true;
	case "green"_HashCI:       outColor = { 0.25f, 0.80f, 0.40f, 1.0f }; return true;
	case "blue"_HashCI:        outColor = { 0.28f, 0.56f, 0.90f, 1.0f }; return true;
	case "yellow"_HashCI:
	case "gold"_HashCI:        outColor = { 0.96f, 0.78f, 0.28f, 1.0f }; return true;
	case "gray"_HashCI:
	case "grey"_HashCI:        outColor = { 0.50f, 0.50f, 0.55f, 1.0f }; return true;
	default: break;
	}

	String low = ToLowerStr(raw);

	if (low[0] == '#')
	{
		StringView hex = low.View().SubString(1, low.Length() - 1);
		if (hex.Size() == 3 || hex.Size() == 4)
		{
			I32 r = HexDigit(hex[0]), g = HexDigit(hex[1]), b = HexDigit(hex[2]);
			I32 a = (hex.Size() == 4) ? HexDigit(hex[3]) : 15;
			if (r < 0 || g < 0 || b < 0 || a < 0) { return false; }
			outColor = { (F32)(r * 17) / 255.0f, (F32)(g * 17) / 255.0f, (F32)(b * 17) / 255.0f, (F32)(a * 17) / 255.0f };
			return true;
		}
		if (hex.Size() == 6 || hex.Size() == 8)
		{
			I32 r0 = HexDigit(hex[0]), r1 = HexDigit(hex[1]);
			I32 g0 = HexDigit(hex[2]), g1 = HexDigit(hex[3]);
			I32 b0 = HexDigit(hex[4]), b1 = HexDigit(hex[5]);
			I32 a0 = (hex.Size() == 8) ? HexDigit(hex[6]) : 15;
			I32 a1 = (hex.Size() == 8) ? HexDigit(hex[7]) : 15;
			if (r0 < 0 || r1 < 0 || g0 < 0 || g1 < 0 || b0 < 0 || b1 < 0 || a0 < 0 || a1 < 0) { return false; }
			outColor = {
				(F32)((r0 << 4) | r1) / 255.0f,
				(F32)((g0 << 4) | g1) / 255.0f,
				(F32)((b0 << 4) | b1) / 255.0f,
				(F32)((a0 << 4) | a1) / 255.0f
			};
			return true;
		}
		return false;
	}

	if ((low.StartsWith("rgb(") || low.StartsWith("rgba(")) && low.Back() == ')')
	{
		U64 openP = low.Find('(');
		String inner = TrimSV(low.View().SubString(openP + 1, low.Length() - openP - 2));
		F32 vals[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		U32 count = 0;
		const char* ptr = inner.CStr();
		while (count < 4 && ptr && *ptr)
		{
			char* endPtr = nullptr;
			vals[count] = std::strtof(ptr, &endPtr);
			if (endPtr == ptr) { break; }
			++count;
			ptr = endPtr;
			while (*ptr == ' ' || *ptr == ',' || *ptr == '\t') { ++ptr; }
		}
		if (count < 3) { return false; }
		const bool is255 = (vals[0] > 1.0f || vals[1] > 1.0f || vals[2] > 1.0f);
		if (is255)
		{
			vals[0] /= 255.0f;
			vals[1] /= 255.0f;
			vals[2] /= 255.0f;
			if (count == 4 && vals[3] > 1.0f) { vals[3] /= 255.0f; }
		}
		outColor = { vals[0], vals[1], vals[2], vals[3] };
		return true;
	}

	return false;
}

static bool TryParseAnchorName(StringView name, Vector2& outAnchor)
{
	switch (HashCI(name))
	{
	case "top-left"_HashCI:
	case "topleft"_HashCI:       outAnchor = { 0.0f, 0.0f }; return true;
	case "top-center"_HashCI:
	case "topcenter"_HashCI:
	case "top"_HashCI:           outAnchor = { 0.5f, 0.0f }; return true;
	case "top-right"_HashCI:
	case "topright"_HashCI:      outAnchor = { 1.0f, 0.0f }; return true;
	case "center-left"_HashCI:
	case "centerleft"_HashCI:
	case "left"_HashCI:          outAnchor = { 0.0f, 0.5f }; return true;
	case "center"_HashCI:
	case "middle"_HashCI:        outAnchor = { 0.5f, 0.5f }; return true;
	case "center-right"_HashCI:
	case "centerright"_HashCI:
	case "right"_HashCI:         outAnchor = { 1.0f, 0.5f }; return true;
	case "bottom-left"_HashCI:
	case "bottomleft"_HashCI:    outAnchor = { 0.0f, 1.0f }; return true;
	case "bottom-center"_HashCI:
	case "bottomcenter"_HashCI:
	case "bottom"_HashCI:        outAnchor = { 0.5f, 1.0f }; return true;
	case "bottom-right"_HashCI:
	case "bottomright"_HashCI:   outAnchor = { 1.0f, 1.0f }; return true;
	default: return false;
	}
}

static bool TryParseNodeKind(StringView name, UINodeKind& outKind)
{
	switch (HashCI(name))
	{
	case "container"_HashCI:
	case "box"_HashCI:         outKind = UINodeKind::Container; return true;
	case "panel"_HashCI:       outKind = UINodeKind::Panel; return true;
	case "text"_HashCI:
	case "label"_HashCI:       outKind = UINodeKind::Text; return true;
	case "button"_HashCI:
	case "btn"_HashCI:         outKind = UINodeKind::Button; return true;
	case "input"_HashCI:
	case "textinput"_HashCI:   outKind = UINodeKind::Input; return true;
	case "checkbox"_HashCI:
	case "check"_HashCI:       outKind = UINodeKind::Checkbox; return true;
	case "slider"_HashCI:      outKind = UINodeKind::Slider; return true;
	case "color_picker"_HashCI:
	case "colorpicker"_HashCI: outKind = UINodeKind::ColorPicker; return true;
	case "scroll"_HashCI:
	case "scrollarea"_HashCI:  outKind = UINodeKind::Scroll; return true;
	case "window"_HashCI:      outKind = UINodeKind::Window; return true;
	case "section"_HashCI:
	case "collapsible"_HashCI: outKind = UINodeKind::Section; return true;
	case "tabs"_HashCI:
	case "tabbar"_HashCI:      outKind = UINodeKind::Tabs; return true;
	case "tab"_HashCI:         outKind = UINodeKind::Tab; return true;
	case "column"_HashCI:
	case "col"_HashCI:
	case "vstack"_HashCI:      outKind = UINodeKind::Column; return true;
	case "row"_HashCI:
	case "hstack"_HashCI:      outKind = UINodeKind::Row; return true;
	default: return false;
	}
}

struct ASTNode
{
	U32 lineNumber = 0;
	bool isSlot = false;
	bool isDefCall = false;
	String headRaw;
	Vector<String> pipeModifiers;
	Vector<U32> children;
};

struct DefParam
{
	String name;
	String defaultValue;
	bool hasDefault = false;
};

struct WidgetDef
{
	String name;
	Vector<DefParam> params;
	Vector<U32> body;
};

struct CompilerContext
{
	Vector<ASTNode> astPool;
	Hashmap<String, String> variables;
	Hashmap<String, Vector<String>> styles;
	Hashmap<String, WidgetDef> defs;
	Hashset<String> loadedImports;
	Vector<Path> dependencies;

	Hashmap<String, U32> stringLookup;
	CompiledUILayout* outLayout = nullptr;
	String error;

	U32 AllocAST(ASTNode&& node)
	{
		U32 idx = static_cast<U32>(astPool.Size());
		astPool.Push(Move(node));
		return idx;
	}

	U32 InternString(StringView sv)
	{
		if (sv.Empty()) { return U32_MAX; }
		String key(sv);
		if (U32* existing = stringLookup.Get(key))
		{
			return *existing;
		}
		U32 idx = static_cast<U32>(outLayout->stringTable.Size());
		outLayout->stringTable.Push(key);
		stringLookup[Move(key)] = idx;
		return idx;
	}
};

static String ResolveVar(const String& raw, bool isQuoted, const CompilerContext& ctx, const Hashmap<String, String>* localScope)
{
	if (isQuoted || raw.Empty()) { return raw; }
	if (raw[0] == '$')
	{
		String varName(raw.View().SubString(1, raw.Length() - 1));
		if (localScope)
		{
			if (const String* lv = localScope->Get(varName)) { return *lv; }
		}
		if (const String* gv = ctx.variables.Get(varName)) { return *gv; }
	}
	return raw;
}

static String UnquoteIfQuoted(const String& val)
{
	if (val.Length() >= 2 && val.Front() == '"' && val.Back() == '"')
	{
		return String(val.View().SubString(1, val.Length() - 2));
	}
	return val;
}

static bool ParseDefSignature(StringView sig, String& outName, Vector<DefParam>& outParams)
{
	U64 openP = sig.Find('(');
	if (openP == U64_MAX)
	{
		outName = TrimSV(sig);
		return !outName.Empty();
	}
	U64 closeP = sig.Find(')', openP);
	if (closeP == U64_MAX) { return false; }

	outName = TrimSV(sig.SubString(0, openP));
	StringView paramList = sig.SubString(openP + 1, closeP - openP - 1);

	bool inQuote = false;
	I32 depth = 0;
	U64 start = 0;
	auto PushParam = [&](StringView rawParam)
	{
		String p = TrimSV(rawParam);
		if (p.Empty()) { return; }
		DefParam dp{};
		U64 eq = p.Find('=');
		if (eq != U64_MAX)
		{
			dp.name = TrimSV(p.View().SubString(0, eq));
			dp.defaultValue = TrimSV(p.View().SubString(eq + 1, p.Length() - eq - 1));
			dp.hasDefault = true;
		}
		else
		{
			dp.name = p;
		}
		if (!dp.name.Empty() && dp.name[0] == '$')
		{
			dp.name = String(dp.name.View().SubString(1, dp.name.Length() - 1));
		}
		outParams.Push(Move(dp));
	};

	for (U64 i = 0; i < paramList.Size(); ++i)
	{
		const C c = paramList[i];
		if (inQuote)
		{
			if (c == '\\' && i + 1 < paramList.Size()) { ++i; }
			else if (c == '"') { inQuote = false; }
			continue;
		}
		if (c == '"') { inQuote = true; }
		else if (c == '(') { ++depth; }
		else if (c == ')' && depth > 0) { --depth; }
		else if (c == ',' && depth == 0)
		{
			PushParam(paramList.SubString(start, i - start));
			start = i + 1;
		}
	}
	PushParam(paramList.SubString(start, paramList.Size() - start));
	return !outName.Empty();
}

static bool ParseCallArgs(StringView head, String& outCallName, String& outCallId, Vector<String>& outArgs)
{
	outCallId.Clear();
	U64 openP = head.Find('(');
	if (openP == U64_MAX) { return false; }

	// Find matching closing ')' respecting nested parentheses and quoted strings
	bool inQuote = false;
	I32 depth = 0;
	U64 closeP = U64_MAX;
	for (U64 i = openP; i < head.Size(); ++i)
	{
		const C c = head[i];
		if (inQuote)
		{
			if (c == '\\' && i + 1 < head.Size()) { ++i; }
			else if (c == '"') { inQuote = false; }
			continue;
		}
		if (c == '"') { inQuote = true; }
		else if (c == '(') { ++depth; }
		else if (c == ')')
		{
			--depth;
			if (depth == 0) { closeP = i; break; }
		}
	}
	if (closeP == U64_MAX) { return false; }

	// Optional trailing #id after ')'
	String trailing = TrimSV(head.SubString(closeP + 1, head.Size() - closeP - 1));
	if (!trailing.Empty())
	{
		if (trailing[0] == '#' && trailing.Find(' ') == U64_MAX)
		{
			outCallId = String(trailing.View().SubString(1, trailing.Length() - 1));
		}
		else
		{
			return false;
		}
	}

	// Parse prefix before '(' â€” allow "Name" or "Name #id"
	String prefix = TrimSV(head.SubString(0, openP));
	Vector<Token> prefixToks = TokenizeSegment(prefix.View());
	if (prefixToks.Empty() || prefixToks.Size() > 2) { return false; }
	outCallName = prefixToks[0].text;
	if (prefixToks.Size() == 2)
	{
		if (prefixToks[1].isQuoted || prefixToks[1].text.Empty() || prefixToks[1].text[0] != '#') { return false; }
		outCallId = String(prefixToks[1].text.View().SubString(1, prefixToks[1].text.Length() - 1));
	}
	if (outCallName.Empty()) { return false; }

	StringView argList = head.SubString(openP + 1, closeP - openP - 1);
	inQuote = false;
	depth = 0;
	U64 start = 0;
	for (U64 i = 0; i < argList.Size(); ++i)
	{
		const C c = argList[i];
		if (inQuote)
		{
			if (c == '\\' && i + 1 < argList.Size()) { ++i; }
			else if (c == '"') { inQuote = false; }
			continue;
		}
		if (c == '"') { inQuote = true; }
		else if (c == '(') { ++depth; }
		else if (c == ')' && depth > 0) { --depth; }
		else if (c == ',' && depth == 0)
		{
			String a = TrimSV(argList.SubString(start, i - start));
			if (!a.Empty()) { outArgs.Push(Move(a)); }
			start = i + 1;
		}
	}
	String lastArg = TrimSV(argList.SubString(start, argList.Size() - start));
	if (!lastArg.Empty()) { outArgs.Push(Move(lastArg)); }
	return true;
}

static Path ResolveImportPath(StringView importStr, const Path& currentFilePath)
{
	if (importStr.Contains("://"))
	{
		return FileIO::ResolvePath(importStr);
	}
	if (!currentFilePath.Empty() && currentFilePath.HasParentPath())
	{
		Path rel = currentFilePath.ParentPath() / importStr;
		if (FileSystem::IsFile(rel)) { return rel; }
	}
	if (ProjectManager::HasActiveProject())
	{
		Path assetTry = FileIO::ResolvePath("assets://ui/" + String(importStr));
		if (!assetTry.Empty() && FileSystem::IsFile(assetTry)) { return assetTry; }
		Path assetRoot = FileIO::ResolvePath("assets://" + String(importStr));
		if (!assetRoot.Empty() && FileSystem::IsFile(assetRoot)) { return assetRoot; }
	}
	Path engineTry = FileIO::ResolvePath("engine://ui/" + String(importStr));
	if (!engineTry.Empty() && FileSystem::IsFile(engineTry)) { return engineTry; }
	return {};
}

static bool ParseFileIntoContext(StringView source, const Path& sourcePath, CompilerContext& ctx, Vector<U32>& outRoots, bool importsOnly);

static U64 ParseBlockChildren(const Vector<LogicalLine>& lines, U64 startIdx, I32 parentIndent, CompilerContext& ctx, Vector<U32>& outChildren)
{
	U64 i = startIdx;
	while (i < lines.Size() && lines[i].indent > parentIndent)
	{
		const LogicalLine& ln = lines[i];
		Vector<String> segs = SplitPipeSegments(ln.text.View());
		ASTNode node{};
		node.lineNumber = ln.lineNumber;
		if (!segs.Empty())
		{
			node.headRaw = segs[0];
			if (node.headRaw == "@slot") { node.isSlot = true; }
			for (U64 s = 1; s < segs.Size(); ++s)
			{
				node.pipeModifiers.Push(segs[s]);
			}
		}

		++i;
		if (i < lines.Size() && lines[i].indent > ln.indent)
		{
			i = ParseBlockChildren(lines, i, ln.indent, ctx, node.children);
		}
		outChildren.Push(ctx.AllocAST(Move(node)));
	}
	return i;
}

static bool ParseFileIntoContext(StringView source, const Path& sourcePath, CompilerContext& ctx, Vector<U32>& outRoots, bool importsOnly)
{
	String cleaned = StripComments(source);
	Vector<LogicalLine> lines = SplitLogicalLines(cleaned.View());

	U64 i = 0;
	while (i < lines.Size())
	{
		const LogicalLine& ln = lines[i];
		const String& text = ln.text;

		// @use "path.nhui"
		if (text.StartsWith("@use "))
		{
			Vector<Token> toks = TokenizeSegment(text.View().SubString(5, text.Length() - 5));
			if (toks.Empty())
			{
				ctx.error.FormatAssign("Line {}: @use expects a file path.", ln.lineNumber);
				return false;
			}
			Path impPath = ResolveImportPath(toks[0].text.View(), sourcePath);
			if (impPath.Empty() || !FileSystem::IsFile(impPath))
			{
				ctx.error.FormatAssign("Line {}: failed to resolve @use '{}'.", ln.lineNumber, toks[0].text);
				return false;
			}
			String canonical = impPath.Str();
			if (!ctx.loadedImports.Contains(canonical))
			{
				ctx.loadedImports.Insert(canonical);
				ctx.dependencies.Push(impPath);

				FileData impData = FileIO::ReadFileSync(impPath.View());
				if (!impData.buffer || impData.dataSize == 0)
				{
					FileIO::FreeData(impData);
					ctx.error.FormatAssign("Line {}: failed to read @use '{}'.", ln.lineNumber, impPath);
					return false;
				}
				String impSrc(impData.buffer, impData.dataSize);
				FileIO::FreeData(impData);

				Vector<U32> ignoredRoots;
				if (!ParseFileIntoContext(impSrc.View(), impPath, ctx, ignoredRoots, true))
				{
					return false;
				}
			}
			++i;
			continue;
		}

		// $variable = value
		if (text[0] == '$')
		{
			U64 eq = text.Find('=');
			if (eq == U64_MAX)
			{
				ctx.error.FormatAssign("Line {}: expected '=' in variable definition.", ln.lineNumber);
				return false;
			}
			String varName = TrimSV(text.View().SubString(1, eq - 1));
			String varVal = TrimSV(text.View().SubString(eq + 1, text.Length() - eq - 1));
			if (varName.Empty())
			{
				ctx.error.FormatAssign("Line {}: empty variable name.", ln.lineNumber);
				return false;
			}
			ctx.variables[Move(varName)] = Move(varVal);
			++i;
			continue;
		}

		// @style Name | mod1 | mod2 ...
		if (text.StartsWith("@style "))
		{
			Vector<String> segs = SplitPipeSegments(text.View().SubString(7, text.Length() - 7));
			if (segs.Empty())
			{
				ctx.error.FormatAssign("Line {}: @style requires a name.", ln.lineNumber);
				return false;
			}
			String styleName = TrimSV(segs[0].View());
			Vector<String> mods;
			for (U64 s = 1; s < segs.Size(); ++s) { mods.Push(segs[s]); }
			ctx.styles[Move(styleName)] = Move(mods);
			++i;
			continue;
		}

		// @def WidgetName(a, b = default)
		if (text.StartsWith("@def "))
		{
			WidgetDef def{};
			if (!ParseDefSignature(text.View().SubString(5, text.Length() - 5), def.name, def.params))
			{
				ctx.error.FormatAssign("Line {}: invalid @def signature.", ln.lineNumber);
				return false;
			}
			const I32 defIndent = ln.indent;
			++i;
			if (i < lines.Size() && lines[i].indent > defIndent)
			{
				i = ParseBlockChildren(lines, i, defIndent, ctx, def.body);
			}
			ctx.defs[def.name] = Move(def);
			continue;
		}

		// Regular root UI node
		Vector<String> segs = SplitPipeSegments(text.View());
		ASTNode node{};
		node.lineNumber = ln.lineNumber;
		if (!segs.Empty())
		{
			node.headRaw = segs[0];
			for (U64 s = 1; s < segs.Size(); ++s) { node.pipeModifiers.Push(segs[s]); }
		}
		const I32 nodeIndent = ln.indent;
		++i;
		if (i < lines.Size() && lines[i].indent > nodeIndent)
		{
			i = ParseBlockChildren(lines, i, nodeIndent, ctx, node.children);
		}
		if (!importsOnly)
		{
			outRoots.Push(ctx.AllocAST(Move(node)));
		}
	}

	return true;
}

static bool ApplyPipeModifier(
	CompiledUINode& node,
	StringView modifier,
	U32 lineNum,
	CompilerContext& ctx,
	const Hashmap<String, String>* localScope,
	U32 styleDepth = 0)
{
	Vector<Token> toks = TokenizeSegment(modifier);
	if (toks.Empty()) { return true; }

	auto Arg = [&](U64 idx) -> String
	{
		if (idx >= toks.Size()) { return {}; }
		return ResolveVar(toks[idx].text, toks[idx].isQuoted, ctx, localScope);
	};

	auto ArgText = [&](U64 idx) -> String
	{
		if (idx >= toks.Size()) { return {}; }
		if (toks[idx].isQuoted) { return toks[idx].text; }
		return UnquoteIfQuoted(ResolveVar(toks[idx].text, false, ctx, localScope));
	};

	auto ExtractActionName = [&]() -> String
	{
		if (toks.Size() >= 3 && toks[1].text == "->") { return ArgText(2); }
		if (toks.Size() >= 2) { return ArgText(1); }
		return {};
	};

	switch (HashCI(toks[0].text))
	{
	case "use"_HashCI:
		if (toks.Size() >= 2)
		{
			if (styleDepth >= 16) { return true; }
			String styleName = ArgText(1);
			if (const Vector<String>* preset = ctx.styles.Get(styleName))
			{
				for (const String& m : *preset)
				{
					if (!ApplyPipeModifier(node, m.View(), lineNum, ctx, localScope, styleDepth + 1)) { return false; }
				}
			}
			else
			{
				ctx.error.FormatAssign("Line {}: unknown @style '{}'.", lineNum, styleName);
				return false;
			}
			return true;
		}
		break;

	// Geometry
	case "at"_HashCI:
	case "pos"_HashCI:
		if (toks.Size() >= 3)
		{
			TryParseUIValue(Arg(1).View(), node.rect.pos.x);
			TryParseUIValue(Arg(2).View(), node.rect.pos.y);
			return true;
		}
		break;

	case "size"_HashCI:
		if (toks.Size() >= 3)
		{
			String w = Arg(1), h = Arg(2);
			if (HashCI(w) == "fit"_HashCI) { node.flags |= UINodeFlags::ResizeToFit; }
			else { TryParseUIValue(w.View(), node.rect.size.x); }
			if (HashCI(h) == "fit"_HashCI) { node.flags |= UINodeFlags::ResizeToFit; }
			else { TryParseUIValue(h.View(), node.rect.size.y); }
			return true;
		}
		break;

	case "width"_HashCI:
	case "w"_HashCI:
		if (toks.Size() >= 2)
		{
			String w = Arg(1);
			if (HashCI(w) == "fit"_HashCI) { node.flags |= UINodeFlags::ResizeToFit; }
			else { TryParseUIValue(w.View(), node.rect.size.x); }
			return true;
		}
		break;

	case "height"_HashCI:
	case "h"_HashCI:
		if (toks.Size() >= 2)
		{
			String h = Arg(1);
			if (HashCI(h) == "fit"_HashCI) { node.flags |= UINodeFlags::ResizeToFit; }
			else { TryParseUIValue(h.View(), node.rect.size.y); }
			return true;
		}
		break;

	case "rect"_HashCI:
		if (toks.Size() >= 5)
		{
			TryParseUIValue(Arg(1).View(), node.rect.pos.x);
			TryParseUIValue(Arg(2).View(), node.rect.pos.y);
			TryParseUIValue(Arg(3).View(), node.rect.size.x);
			TryParseUIValue(Arg(4).View(), node.rect.size.y);
			return true;
		}
		break;

	case "fill"_HashCI:
	{
		const U64 modeHash = (toks.Size() >= 2) ? HashCI(Arg(1)) : "parent"_HashCI;
		node.rect.pos = { 0_px, 0_px };
		if (modeHash == "viewport"_HashCI || modeHash == "screen"_HashCI)
		{
			node.rect.size = { 100_vw, 100_vh };
		}
		else
		{
			node.rect.size = { 100_pw, 100_ph };
		}
		return true;
	}

	case "anchor"_HashCI:
		if (toks.Size() >= 2)
		{
			Vector2 a{ 0.0f, 0.0f };
			if (TryParseAnchorName(Arg(1).View(), a))
			{
				node.rect.anchor = a;
			}
			else if (toks.Size() >= 3)
			{
				F32 ax = 0.0f, ay = 0.0f;
				if (TryParseFloatStrict(Arg(1).View(), ax) && TryParseFloatStrict(Arg(2).View(), ay))
				{
					node.rect.anchor = { ax, ay };
				}
			}
			return true;
		}
		break;

	case "margin"_HashCI:
		if (toks.Size() >= 2)
		{
			UIValue v0{}, v1{}, v2{}, v3{};
			if (toks.Size() == 2 && TryParseUIValue(Arg(1).View(), v0))
			{
				node.rect.marginTop = node.rect.marginRight = node.rect.marginBottom = node.rect.marginLeft = v0;
			}
			else if (toks.Size() == 3 && TryParseUIValue(Arg(1).View(), v0) && TryParseUIValue(Arg(2).View(), v1))
			{
				node.rect.marginTop = node.rect.marginBottom = v0;
				node.rect.marginLeft = node.rect.marginRight = v1;
			}
			else if (toks.Size() >= 5 &&
				TryParseUIValue(Arg(1).View(), v0) && TryParseUIValue(Arg(2).View(), v1) &&
				TryParseUIValue(Arg(3).View(), v2) && TryParseUIValue(Arg(4).View(), v3))
			{
				node.rect.marginTop = v0;
				node.rect.marginRight = v1;
				node.rect.marginBottom = v2;
				node.rect.marginLeft = v3;
			}
			return true;
		}
		break;

	case "z"_HashCI:
	case "zindex"_HashCI:
		if (toks.Size() >= 2)
		{
			node.zIndex = static_cast<U32>(std::strtoul(Arg(1).CStr(), nullptr, 10));
			node.flags |= UINodeFlags::HasZIndex;
			return true;
		}
		break;

	// Layout Group / Padding / Spacing
	case "gap"_HashCI:
	case "spacing"_HashCI:
		if (toks.Size() >= 2)
		{
			UIValue v{};
			if (TryParseUIValue(Arg(1).View(), v)) { node.spacing = v.value; }
			return true;
		}
		break;

	case "pad"_HashCI:
	case "padding"_HashCI:
		if (toks.Size() >= 2)
		{
			UIValue v0{}, v1{}, v2{}, v3{};
			if (toks.Size() == 2 && TryParseUIValue(Arg(1).View(), v0))
			{
				node.padTop = node.padRight = node.padBottom = node.padLeft = v0.value;
			}
			else if (toks.Size() == 3 && TryParseUIValue(Arg(1).View(), v0) && TryParseUIValue(Arg(2).View(), v1))
			{
				node.padTop = node.padBottom = v0.value;
				node.padLeft = node.padRight = v1.value;
			}
			else if (toks.Size() >= 5 &&
				TryParseUIValue(Arg(1).View(), v0) && TryParseUIValue(Arg(2).View(), v1) &&
				TryParseUIValue(Arg(3).View(), v2) && TryParseUIValue(Arg(4).View(), v3))
			{
				node.padTop = v0.value;
				node.padRight = v1.value;
				node.padBottom = v2.value;
				node.padLeft = v3.value;
			}
			return true;
		}
		break;

	case "fit"_HashCI:        node.flags |= UINodeFlags::ResizeToFit; return true;
	case "stretch"_HashCI:    node.flags |= UINodeFlags::StretchCross; return true;
	case "nostretch"_HashCI:  node.flags &= ~UINodeFlags::StretchCross; return true;
	case "auto"_HashCI:
	case "autolayout"_HashCI: node.flags |= UINodeFlags::AutoLayout; return true;

	// Visuals
	case "bg"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.bgColor)) { node.flags |= UINodeFlags::HasBg; }
			return true;
		}
		break;

	case "border"_HashCI:
		if (toks.Size() >= 3)
		{
			UIValue thick{};
			Color col{};
			if (TryParseUIValue(Arg(1).View(), thick) && TryParseColor(Arg(2).View(), col))
			{
				node.borderThickness = thick.value;
				node.borderColor = col;
				node.flags |= UINodeFlags::HasBorder;
			}
			return true;
		}
		break;

	case "radius"_HashCI:
		if (toks.Size() >= 2)
		{
			UIValue r{};
			if (TryParseUIValue(Arg(1).View(), r))
			{
				node.cornerRadius = r.value;
				node.flags |= UINodeFlags::HasRadius;
			}
			return true;
		}
		break;

	case "texture"_HashCI:
		if (toks.Size() >= 2)
		{
			String texPath = ArgText(1);
			node.texturePathStr = ctx.InternString(texPath.View());
			node.uvMin = { 0.0f, 0.0f };
			node.uvMax = { 1.0f, 1.0f };
			if (toks.Size() >= 6)
			{
				TryParseFloatStrict(Arg(2).View(), node.uvMin.x);
				TryParseFloatStrict(Arg(3).View(), node.uvMin.y);
				TryParseFloatStrict(Arg(4).View(), node.uvMax.x);
				TryParseFloatStrict(Arg(5).View(), node.uvMax.y);
			}
			node.flags |= UINodeFlags::HasTexture;
			return true;
		}
		break;

	// Text / Font shorthand: | font 18px #ffffff center vcenter wrap autofit bold 0.6
	case "font"_HashCI:
	{
		for (U64 t = 1; t < toks.Size(); ++t)
		{
			String a = Arg(t);
			UIValue uv{};
			Color col{};
			switch (HashCI(a))
			{
			case "left"_HashCI:    node.textAlignment = TextAlignment::Left; node.flags |= UINodeFlags::HasAlignment; break;
			case "center"_HashCI:  node.textAlignment = TextAlignment::Center; node.flags |= UINodeFlags::HasAlignment; break;
			case "right"_HashCI:   node.textAlignment = TextAlignment::Right; node.flags |= UINodeFlags::HasAlignment; break;
			case "vcenter"_HashCI: node.flags |= UINodeFlags::VerticalCenter; break;
			case "wrap"_HashCI:    node.flags |= UINodeFlags::WrapText; break;
			case "autofit"_HashCI: node.flags |= UINodeFlags::AutoFitText; break;
			case "bold"_HashCI:
				if (t + 1 < toks.Size()) { TryParseFloatStrict(Arg(++t).View(), node.boldness); }
				break;
			default:
				if (TryParseColor(a.View(), col)) { node.textColor = col; node.flags |= UINodeFlags::HasTextColor; }
				else if (TryParseUIValue(a.View(), uv)) { node.fontSize = uv; }
				break;
			}
		}
		return true;
	}

	case "fontsize"_HashCI:
		if (toks.Size() >= 2) { TryParseUIValue(Arg(1).View(), node.fontSize); return true; }
		break;

	case "color"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.textColor)) { node.flags |= UINodeFlags::HasTextColor; }
			return true;
		}
		break;

	case "align"_HashCI:
		if (toks.Size() >= 2)
		{
			switch (HashCI(Arg(1)))
			{
			case "left"_HashCI:   node.textAlignment = TextAlignment::Left; node.flags |= UINodeFlags::HasAlignment; break;
			case "center"_HashCI: node.textAlignment = TextAlignment::Center; node.flags |= UINodeFlags::HasAlignment; break;
			case "right"_HashCI:  node.textAlignment = TextAlignment::Right; node.flags |= UINodeFlags::HasAlignment; break;
			default: break;
			}
			return true;
		}
		break;

	case "vcenter"_HashCI: node.flags |= UINodeFlags::VerticalCenter; return true;
	case "wrap"_HashCI:    node.flags |= UINodeFlags::WrapText; return true;
	case "autofit"_HashCI: node.flags |= UINodeFlags::AutoFitText; return true;

	case "minfit"_HashCI:
		if (toks.Size() >= 2) { TryParseFloatStrict(Arg(1).View(), node.minAutoFitSize); return true; }
		break;

	case "bold"_HashCI:
		if (toks.Size() >= 2) { TryParseFloatStrict(Arg(1).View(), node.boldness); return true; }
		break;

	case "fontasset"_HashCI:
		if (toks.Size() >= 2) { node.fontPathStr = ctx.InternString(ArgText(1).View()); return true; }
		break;

	// Widget-specific properties
	case "hover"_HashCI:   node.flags |= UINodeFlags::HoverEffect; return true;
	case "nohover"_HashCI: node.flags &= ~UINodeFlags::HoverEffect; return true;

	case "hint"_HashCI:
		if (toks.Size() >= 2) { node.hintTextStr = ctx.InternString(ArgText(1).View()); return true; }
		break;

	case "type"_HashCI:
		if (toks.Size() >= 2)
		{
			switch (HashCI(Arg(1)))
			{
			case "int"_HashCI:
			case "integer"_HashCI: node.inputType = 1; break;
			case "float"_HashCI:
			case "number"_HashCI:  node.inputType = 2; break;
			default:               node.inputType = 0; break;
			}
			return true;
		}
		break;

	case "int"_HashCI:
	case "integer"_HashCI: node.inputType = 1; return true;
	case "float"_HashCI:   node.inputType = 2; return true;

	case "dragspeed"_HashCI:
		if (toks.Size() >= 2) { TryParseFloatStrict(Arg(1).View(), node.dragSpeed); return true; }
		break;

	case "checked"_HashCI:
	{
		bool v = true;
		if (toks.Size() >= 2) { v = (HashCI(Arg(1)) != "false"_HashCI && Arg(1) != "0"); }
		if (v) { node.flags |= UINodeFlags::Checked; }
		else { node.flags &= ~UINodeFlags::Checked; }
		return true;
	}

	case "checkedcolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorB)) { node.flags |= UINodeFlags::HasCheckedColor; }
			return true;
		}
		break;

	case "uncheckedcolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorA)) { node.flags |= UINodeFlags::HasUnchkColor; }
			return true;
		}
		break;

	// Slider: | range 0..1 = 0.8  OR  | range 0 100 = 50
	case "range"_HashCI:
		if (toks.Size() >= 2)
		{
			String rTok = Arg(1);
			U64 dots = rTok.Find("..");
			U64 nextIdx = 2;
			if (dots != U64_MAX)
			{
				TryParseFloatStrict(rTok.View().SubString(0, dots), node.sliderMin);
				TryParseFloatStrict(rTok.View().SubString(dots + 2, rTok.Length() - dots - 2), node.sliderMax);
			}
			else if (toks.Size() >= 3)
			{
				TryParseFloatStrict(rTok.View(), node.sliderMin);
				TryParseFloatStrict(Arg(2).View(), node.sliderMax);
				nextIdx = 3;
			}
			if (nextIdx + 1 < toks.Size() && toks[nextIdx].text == "=")
			{
				TryParseFloatStrict(Arg(nextIdx + 1).View(), node.sliderValue);
			}
			else if (nextIdx < toks.Size())
			{
				TryParseFloatStrict(Arg(nextIdx).View(), node.sliderValue);
			}
			return true;
		}
		break;

	case "value"_HashCI:
		if (toks.Size() >= 2) { TryParseFloatStrict(Arg(1).View(), node.sliderValue); return true; }
		break;

	case "trackcolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorA)) { node.flags |= UINodeFlags::HasTrackColor; }
			return true;
		}
		break;

	case "fillcolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorB)) { node.flags |= UINodeFlags::HasFillColor; }
			return true;
		}
		break;

	case "knobcolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorC)) { node.flags |= UINodeFlags::HasKnobColor; }
			return true;
		}
		break;

	case "scrollspeed"_HashCI:
		if (toks.Size() >= 2) { TryParseFloatStrict(Arg(1).View(), node.scrollSpeed); return true; }
		break;

	case "noscrollbar"_HashCI: node.flags &= ~UINodeFlags::ShowScrollbar; return true;

	case "scrollbar"_HashCI:
		if (toks.Size() >= 2)
		{
			bool show = (HashCI(Arg(1)) != "false"_HashCI && Arg(1) != "0");
			if (show) { node.flags |= UINodeFlags::ShowScrollbar; }
			else { node.flags &= ~UINodeFlags::ShowScrollbar; }
			return true;
		}
		break;

	case "resizable"_HashCI: node.flags |= UINodeFlags::Resizable; return true;
	case "fixed"_HashCI:     node.flags &= ~UINodeFlags::Resizable; return true;

	case "minsize"_HashCI:
		if (toks.Size() >= 3)
		{
			UIValue w{}, h{};
			if (TryParseUIValue(Arg(1).View(), w) && TryParseUIValue(Arg(2).View(), h))
			{
				node.minSize = { w.value, h.value };
				node.flags |= UINodeFlags::HasMinMaxSize;
			}
			return true;
		}
		break;

	case "maxsize"_HashCI:
		if (toks.Size() >= 3)
		{
			UIValue w{}, h{};
			if (TryParseUIValue(Arg(1).View(), w) && TryParseUIValue(Arg(2).View(), h))
			{
				node.maxSize = { w.value, h.value };
				node.flags |= UINodeFlags::HasMinMaxSize;
			}
			return true;
		}
		break;

	case "titleheight"_HashCI:
	case "tabheight"_HashCI:
		if (toks.Size() >= 2)
		{
			UIValue h{};
			if (TryParseUIValue(Arg(1).View(), h)) { node.titleOrTabHeight = h.value; }
			return true;
		}
		break;

	case "collapsed"_HashCI: node.flags |= UINodeFlags::Collapsed; return true;
	case "expanded"_HashCI:  node.flags &= ~UINodeFlags::Collapsed; return true;

	case "accent"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.accentColor)) { node.flags |= UINodeFlags::HasAccentColor; }
			return true;
		}
		break;

	case "active"_HashCI:
		if (toks.Size() >= 2)
		{
			node.activeTab = std::atoi(Arg(1).CStr());
			return true;
		}
		break;

	case "activecolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorB)) { node.flags |= UINodeFlags::HasTabColors; }
			return true;
		}
		break;

	case "inactivecolor"_HashCI:
		if (toks.Size() >= 2)
		{
			if (TryParseColor(Arg(1).View(), node.secondaryColorA)) { node.flags |= UINodeFlags::HasTabColors; }
			return true;
		}
		break;

	// Flags
	case "hidden"_HashCI:      node.flags |= UINodeFlags::Hidden; return true;
	case "ghost"_HashCI:
	case "ignorehit"_HashCI:   node.flags |= UINodeFlags::Ghost; return true;
	case "clip"_HashCI:        node.flags |= UINodeFlags::Clip; return true;
	case "transient"_HashCI:
	case "noserialize"_HashCI: node.flags |= UINodeFlags::Transient; return true;

	// Actions: | onClick -> ActionName  OR  | onClick ActionName
	case "onclick"_HashCI:      node.onClickStr = ctx.InternString(ExtractActionName().View()); return true;
	case "onhoverenter"_HashCI: node.onHoverEnterStr = ctx.InternString(ExtractActionName().View()); return true;
	case "onhoverexit"_HashCI:  node.onHoverExitStr = ctx.InternString(ExtractActionName().View()); return true;
	case "onchange"_HashCI:     node.onChangeStr = ctx.InternString(ExtractActionName().View()); return true;
	case "onsubmit"_HashCI:     node.onSubmitStr = ctx.InternString(ExtractActionName().View()); return true;
	case "ontoggle"_HashCI:     node.onToggleStr = ctx.InternString(ExtractActionName().View()); return true;

	default:
		break;
	}

	ctx.error.FormatAssign("Line {}: unknown modifier '{}'.", lineNum, toks[0].text);
	return false;
}

static bool EmitASTNode(
	U32 astIdx,
	I32 parentIndex,
	CompilerContext& ctx,
	const Hashmap<String, String>* localScope,
	const Vector<U32>* slotChildren,
	const Hashmap<String, String>* slotScope,
	U32 defDepth)
{
	const ASTNode& ast = ctx.astPool[astIdx];
	if (ast.isSlot)
	{
		if (slotChildren)
		{
			for (U32 scIdx : *slotChildren)
			{
				if (!EmitASTNode(scIdx, parentIndex, ctx, slotScope, nullptr, nullptr, defDepth)) { return false; }
			}
		}
		return true;
	}

	// Check if invoking a @def widget: Name [#id] (arg1, arg2, ...) [#id]
	String callName;
	String callId;
	Vector<String> callArgs;
	if (ParseCallArgs(ast.headRaw.View(), callName, callId, callArgs))
	{
		const WidgetDef* def = ctx.defs.Get(callName);
		if (!def)
		{
			ctx.error.FormatAssign("Line {}: unknown widget @def '{}'.", ast.lineNumber, callName);
			return false;
		}
		if (defDepth >= 32)
		{
			ctx.error.FormatAssign("Line {}: max @def recursion depth exceeded for '{}'.", ast.lineNumber, callName);
			return false;
		}

		Hashmap<String, String> childScope;
		for (U64 pi = 0; pi < def->params.Size(); ++pi)
		{
			if (pi < callArgs.Size())
			{
				String rawArg = callArgs[pi];
				bool quoted = (rawArg.Length() >= 2 && rawArg.Front() == '"' && rawArg.Back() == '"');
				childScope[def->params[pi].name] = quoted ? rawArg : ResolveVar(rawArg, false, ctx, localScope);
			}
			else if (def->params[pi].hasDefault)
			{
				String defVal = def->params[pi].defaultValue;
				bool quoted = (defVal.Length() >= 2 && defVal.Front() == '"' && defVal.Back() == '"');
				childScope[def->params[pi].name] = quoted ? defVal : ResolveVar(defVal, false, ctx, localScope);
			}
		}

		const U64 firstEmittedIdx = ctx.outLayout->nodes.Size();
		const Vector<U32> bodyCopy = def->body;
		const Vector<U32> callerChildren = ast.children;
		for (U32 bodyIdx : bodyCopy)
		{
			if (!EmitASTNode(bodyIdx, parentIndex, ctx, &childScope, &callerChildren, localScope, defDepth + 1))
			{
				return false;
			}
		}

		// Apply optional #id and trailing pipe modifiers on the call site to the first emitted root node
		const Vector<String> callMods = ctx.astPool[astIdx].pipeModifiers;
		const U32 callLine = ctx.astPool[astIdx].lineNumber;
		if (firstEmittedIdx < ctx.outLayout->nodes.Size())
		{
			CompiledUINode& rootTarget = ctx.outLayout->nodes[firstEmittedIdx];
			if (!callId.Empty())
			{
				rootTarget.idStr = ctx.InternString(callId.View());
			}
			for (const String& mod : callMods)
			{
				if (!ApplyPipeModifier(rootTarget, mod.View(), callLine, ctx, localScope))
				{
					return false;
				}
			}
		}
		return true;
	}

	// Built-in node head: <kind> [#id] ["primary text" | $var]
	Vector<Token> headToks = TokenizeSegment(ast.headRaw.View());
	if (headToks.Empty()) { return true; }

	UINodeKind kind = UINodeKind::Container;
	if (!TryParseNodeKind(headToks[0].text.View(), kind))
	{
		ctx.error.FormatAssign("Line {}: unknown UI node kind '{}'.", ast.lineNumber, headToks[0].text);
		return false;
	}

	CompiledUINode node{};
	node.kind = kind;
	node.parentIndex = parentIndex;

	// Sensible per-kind defaults
	if (kind == UINodeKind::Scroll) { node.flags |= UINodeFlags::ShowScrollbar; node.rect.size = { 100_pw, 100_ph }; }
	if (kind == UINodeKind::Button) { node.flags |= UINodeFlags::HoverEffect; node.rect.size = { 120_px, 30_px }; node.bgColor = { 0.22f, 0.24f, 0.30f, 1.0f }; }
	if (kind == UINodeKind::Checkbox) { node.rect.size = { 18_px, 18_px }; }
	if (kind == UINodeKind::Slider) { node.rect.size = { 100_pw, 14_px }; }
	if (kind == UINodeKind::ColorPicker) { node.rect.size = { 120_px, 26_px }; node.bgColor = { 1.0f, 1.0f, 1.0f, 1.0f }; }
	if (kind == UINodeKind::Input) { node.rect.size = { 100_pw, 28_px }; }
	if (kind == UINodeKind::Window) { node.flags |= UINodeFlags::Resizable; node.rect.size = { 300_px, 240_px }; node.titleOrTabHeight = 28.0f; }
	if (kind == UINodeKind::Section) { node.flags |= UINodeFlags::AutoLayout; node.rect.size = { 100_pw, 26_px }; }
	if (kind == UINodeKind::Tabs) { node.rect.size = { 100_pw, 100_ph }; node.titleOrTabHeight = 28.0f; }
	if (kind == UINodeKind::Column || kind == UINodeKind::Row)
	{
		node.flags |= UINodeFlags::StretchCross;
		node.rect.size = { 100_pw, 100_ph };
	}

	for (U64 t = 1; t < headToks.Size(); ++t)
	{
		if (!headToks[t].isQuoted && !headToks[t].text.Empty() && headToks[t].text[0] == '#')
		{
			String idName(headToks[t].text.View().SubString(1, headToks[t].text.Length() - 1));
			node.idStr = ctx.InternString(idName.View());
		}
		else
		{
			String resolved = headToks[t].isQuoted
				? headToks[t].text
				: UnquoteIfQuoted(ResolveVar(headToks[t].text, false, ctx, localScope));
			node.primaryTextStr = ctx.InternString(resolved.View());
		}
	}

	for (const String& mod : ast.pipeModifiers)
	{
		if (!ApplyPipeModifier(node, mod.View(), ast.lineNumber, ctx, localScope))
		{
			return false;
		}
	}

	const I32 myIndex = static_cast<I32>(ctx.outLayout->nodes.Size());
	ctx.outLayout->nodes.Push(Move(node));

	const Vector<U32> childIndices = ctx.astPool[astIdx].children;
	for (U32 childIdx : childIndices)
	{
		if (!EmitASTNode(childIdx, myIndex, ctx, localScope, slotChildren, slotScope, defDepth))
		{
			return false;
		}
	}

	return true;
}

bool UILayout::CompileSource(
	StringView source,
	const Path& sourcePath,
	CompiledUILayout& outLayout,
	Vector<Path>* outDependencies,
	String* outError)
{
	outLayout = {};

	CompilerContext ctx{};
	ctx.outLayout = &outLayout;
	if (!sourcePath.Empty())
	{
		ctx.loadedImports.Insert(sourcePath.Str());
	}

	Vector<U32> roots;
	if (!ParseFileIntoContext(source, sourcePath, ctx, roots, false))
	{
		if (outError) { *outError = ctx.error; }
		Logger::Error("UILayout::CompileSource: ", ctx.error);
		return false;
	}

	for (U32 rootIdx : roots)
	{
		if (!EmitASTNode(rootIdx, -1, ctx, nullptr, nullptr, nullptr, 0))
		{
			if (outError) { *outError = ctx.error; }
			Logger::Error("UILayout::CompileSource: ", ctx.error);
			return false;
		}
	}

	Hashing::XXHash64Stream hasher;
	hasher.Update(source.Data(), source.Size());
	for (const Path& dep : ctx.dependencies)
	{
		hasher.UpdateValue(FileSystem::LastWriteTime(dep));
	}
	outLayout.sourceHash = hasher.Digest();

	if (outDependencies) { *outDependencies = Move(ctx.dependencies); }
	return true;
}

bool UILayout::CompileFile(
	const Path& sourcePath,
	CompiledUILayout& outLayout,
	Vector<Path>* outDependencies,
	String* outError)
{
	if (sourcePath.Empty() || !FileSystem::IsFile(sourcePath))
	{
		if (outError) { outError->FormatAssign("UI file not found: '{}'", sourcePath); }
		return false;
	}

	FileData data = FileIO::ReadFileSync(sourcePath.View());
	if (!data.buffer || data.dataSize == 0)
	{
		FileIO::FreeData(data);
		if (outError) { outError->FormatAssign("Failed to read UI file: '{}'", sourcePath); }
		return false;
	}

	String src(data.buffer, data.dataSize);
	FileIO::FreeData(data);

	return CompileSource(src.View(), sourcePath, outLayout, outDependencies, outError);
}

bool UILayout::SaveBinary(const Path& outputPath, const CompiledUILayout& layout)
{
	DataWriter writer;
	writer.Write(kUIBinaryMagic);
	writer.Write(kUIBinaryVersion);
	writer.Write(layout.sourceHash);

	const U32 strCount = static_cast<U32>(layout.stringTable.Size());
	writer.Write(strCount);
	for (const String& s : layout.stringTable)
	{
		writer.Write(s);
	}

	const U32 nodeCount = static_cast<U32>(layout.nodes.Size());
	writer.Write(nodeCount);
	if (nodeCount > 0)
	{
		writer.Write(layout.nodes.Data(), nodeCount * sizeof(CompiledUINode));
	}

	if (outputPath.HasParentPath())
	{
		FileSystem::CreateDirectories(outputPath.ParentPath());
	}

	return FileIO::WriteFileSync(outputPath.View(), writer.Data(), writer.Size());
}

bool UILayout::LoadBinary(const Path& binaryPath, CompiledUILayout& outLayout, U64* outSourceHash)
{
	FileData data = FileIO::ReadFileSync(binaryPath.View());
	if (!data.buffer || data.dataSize < sizeof(U32) * 2 + sizeof(U64))
	{
		FileIO::FreeData(data);
		return false;
	}

	DataReader reader(data);
	U32 magic = 0;
	U32 version = 0;
	reader.Read(magic);
	reader.Read(version);

	if (magic != kUIBinaryMagic || version != kUIBinaryVersion)
	{
		FileIO::FreeData(data);
		return false;
	}

	CompiledUILayout layout{};
	reader.Read(layout.sourceHash);
	if (outSourceHash) { *outSourceHash = layout.sourceHash; }

	U32 strCount = 0;
	reader.Read(strCount);
	layout.stringTable.Resize(strCount);
	for (U32 i = 0; i < strCount; ++i)
	{
		reader.Read(layout.stringTable[i]);
	}

	U32 nodeCount = 0;
	reader.Read(nodeCount);
	layout.nodes.Resize(nodeCount);
	if (nodeCount > 0)
	{
		reader.Read(layout.nodes.Data(), nodeCount * sizeof(CompiledUINode));
	}

	FileIO::FreeData(data);
	outLayout = Move(layout);
	return true;
}

bool UILayout::CompileFileToBinary(const Path& sourcePath, const Path& outputPath, String* outError)
{
	CompiledUILayout layout{};
	if (!CompileFile(sourcePath, layout, nullptr, outError))
	{
		return false;
	}
	return SaveBinary(outputPath, layout);
}

Path UILayout::GetDiskCachePath(StringView virtualPath)
{
	Path cacheRoot;
	if (ProjectManager::HasActiveProject())
	{
		cacheRoot = FileIO::ResolvePath("cache://ui");
	}
	if (cacheRoot.Empty())
	{
		Path engineDir = FileIO::ResolvePath("engine://shaders");
		if (!engineDir.Empty() && engineDir.HasParentPath())
		{
			cacheRoot = engineDir.ParentPath() / "cache" / "ui";
		}
	}
	if (cacheRoot.Empty()) { return {}; }

	String stem = Path(virtualPath).Stem().Str();
	if (stem.Empty()) { stem = "layout"; }
	const U64 pathHash = Hashing::XXHash64(virtualPath.Data(), virtualPath.Size());
	return cacheRoot / String(FORMAT, stem, "_", pathHash, ".nhuib");
}

U64 UILayout::ComputeFileFingerprint(const Path& mainPath, const Vector<Path>& deps)
{
	Hashing::XXHash64Stream hasher;
	if (!mainPath.Empty())
	{
		hasher.UpdateValue(FileSystem::LastWriteTime(mainPath));
	}
	for (const Path& d : deps)
	{
		hasher.UpdateValue(FileSystem::LastWriteTime(d));
	}
	return hasher.Digest();
}

