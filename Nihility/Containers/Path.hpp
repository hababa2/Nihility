#pragma once

#include "Defines.hpp"
#include "Containers/StringView.hpp"
#include "Containers/String.hpp"
#include "Containers/Vector.hpp"

#include <compare>

struct Path;
struct DirectoryEntry;

class NH_API FileSystem
{
public:
	NH_NODISCARD static bool Exists(const Path& path);
	NH_NODISCARD static bool IsFile(const Path& path);
	NH_NODISCARD static bool IsDirectory(const Path& path);
	NH_NODISCARD static U64 FileSize(const Path& path);
	NH_NODISCARD static U64 LastWriteTime(const Path& path);
	NH_NODISCARD static bool TryGetEntry(const Path& path, DirectoryEntry& outEntry);

	NH_NODISCARD static Path CurrentPath();
	NH_NODISCARD static Path Absolute(const Path& path);
	NH_NODISCARD static Path WeaklyCanonical(const Path& path);
	NH_NODISCARD static Path Relative(const Path& path, const Path& base);
	NH_NODISCARD static bool Equivalent(const Path& a, const Path& b);

	static bool CreateDir(const Path& path);
	static bool CreateDirectories(const Path& path);
	static bool Remove(const Path& path);
	static bool RemoveAll(const Path& path);
	static bool Rename(const Path& from, const Path& to);
	static bool Copy(const Path& from, const Path& to, bool overwrite = true);

	NH_NODISCARD static Vector<DirectoryEntry> ListDirectory(const Path& dir);
	NH_NODISCARD static Vector<DirectoryEntry> WalkDirectory(const Path& dir, bool skipDotDirectories = false);

	STATIC_CLASS(FileSystem);
};

struct Path
{
#ifdef NH_PLATFORM_WINDOWS
	static constexpr C PreferredSeparator = '\\';
#else
	static constexpr C PreferredSeparator = '/';
#endif
	static constexpr C GenericSeparator = '/';

	NH_NODISCARD static constexpr bool IsSeparator(C c) noexcept
	{
		return c == '/' || c == '\\';
	}

	constexpr Path() noexcept = default;
	constexpr Path(NullPointer) noexcept {}

	Path(const C* str) : path(str) {}
	Path(StringView sv) : path(sv) {}
	Path(const String& str) : path(str) {}
	Path(String&& str) noexcept : path(Move(str)) {}

	Path(const CW* str) : path(ConvertString<C>(str)) {}
	Path(WStringView sv) : path(ConvertString<C>(sv)) {}
	Path(const WString& str) : path(ConvertString<C>(str)) {}

	Path(const C8* str) : path(ConvertString<C>(str)) {}
	Path(StringView8 sv) : path(ConvertString<C>(sv)) {}
	Path(const String8& str) : path(ConvertString<C>(str)) {}

	template <class StdStr>
		requires ForeignStdStringLike<StdStr, C> && (!IsStringType<StdStr>) && (!IsSame<RemoveQualsReference<StdStr>, Path>)
	Path(const StdStr& str) : path(str.data(), static_cast<U64>(str.size())) {}

	template <class StdWStr>
		requires ForeignStdStringLike<StdWStr, CW> && (!IsStringType<StdWStr>) && (!IsSame<RemoveQualsReference<StdWStr>, Path>)
	Path(const StdWStr& str) : path(ConvertString<C>(WStringView(str.data(), static_cast<U64>(str.size())))) {}

	Path(const Path&) = default;
	Path(Path&&) noexcept = default;
	Path& operator=(const Path&) = default;
	Path& operator=(Path&&) noexcept = default;

	Path& operator=(NullPointer) noexcept { path.Destroy(); return *this; }
	Path& operator=(const C* str) { path = str; return *this; }
	Path& operator=(StringView sv) { path = sv; return *this; }
	Path& operator=(const String& str) { path = str; return *this; }
	Path& operator=(String&& str) noexcept { path = Move(str); return *this; }
	Path& operator=(const CW* str) { path = ConvertString<C>(str); return *this; }
	Path& operator=(WStringView sv) { path = ConvertString<C>(sv); return *this; }
	Path& operator=(const WString& str) { path = ConvertString<C>(str); return *this; }

	Path& Append(const Path& rhs)
	{
		if (rhs.Empty())
		{
			if (!Empty() && !IsSeparator(path.Back()) && !IsRootNameOnly())
			{
				path.Push(GenericSeparator);
			}
			return *this;
		}

		if (rhs.IsAbsolute())
		{
			path = rhs.path;
			return *this;
		}

		const StringView rhsRootName = rhs.RootNameView();
		if (!rhsRootName.Empty() && !RootNamesEqual(rhsRootName, RootNameView()))
		{
			path = rhs.path;
			return *this;
		}

		if (rhs.HasRootDirectory())
		{
			const StringView myRoot = RootNameView();
			String combined;
			combined.Reserve(myRoot.Size() + rhs.path.Size());
			combined.AppendRaw(myRoot);
			combined.AppendRaw(rhs.path.View().SubString(rhsRootName.Size()));
			path = Move(combined);
			return *this;
		}

		const StringView rhsRel = rhs.path.View().SubString(rhsRootName.Size());
		if (Empty())
		{
			path = rhsRel;
			return *this;
		}

		if (!IsSeparator(path.Back()) && !IsRootNameOnly())
		{
			path.Push(GenericSeparator);
		}
		path.AppendRaw(rhsRel);
		return *this;
	}

	Path& Append(StringView rhs) { return Append(Path(rhs)); }
	Path& Append(const String& rhs) { return Append(Path(rhs)); }
	Path& Append(const C* rhs) { return Append(Path(rhs)); }
	Path& Append(WStringView rhs) { return Append(Path(rhs)); }
	Path& Append(const WString& rhs) { return Append(Path(rhs)); }
	Path& Append(const CW* rhs) { return Append(Path(rhs)); }

	Path& operator/=(const Path& rhs) { return Append(rhs); }
	Path& operator/=(StringView rhs) { return Append(rhs); }
	Path& operator/=(const String& rhs) { return Append(rhs); }
	Path& operator/=(const C* rhs) { return Append(rhs); }
	Path& operator/=(WStringView rhs) { return Append(rhs); }
	Path& operator/=(const WString& rhs) { return Append(rhs); }
	Path& operator/=(const CW* rhs) { return Append(rhs); }

	Path& Concat(StringView suffix) { path.AppendRaw(suffix); return *this; }
	Path& Concat(const Path& suffix) { path.AppendRaw(suffix.View()); return *this; }
	Path& Concat(C ch) { path.Push(ch); return *this; }

	Path& operator+=(StringView suffix) { return Concat(suffix); }
	Path& operator+=(const String& suffix) { return Concat(suffix.View()); }
	Path& operator+=(const C* suffix) { return Concat(StringView(suffix)); }
	Path& operator+=(const Path& suffix) { return Concat(suffix); }
	Path& operator+=(C ch) { return Concat(ch); }

	NH_NODISCARD friend Path operator/(const Path& lhs, const Path& rhs)
	{
		Path res(lhs);
		res.Append(rhs);
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, const Path& rhs)
	{
		lhs.Append(rhs);
		return Move(lhs);
	}

	NH_NODISCARD friend Path operator/(const Path& lhs, StringView rhs)
	{
		Path res(lhs);
		res.Append(rhs);
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, StringView rhs)
	{
		lhs.Append(rhs);
		return Move(lhs);
	}

	NH_NODISCARD friend Path operator/(const Path& lhs, const String& rhs)
	{
		Path res(lhs);
		res.Append(rhs.View());
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, const String& rhs)
	{
		lhs.Append(rhs.View());
		return Move(lhs);
	}

	NH_NODISCARD friend Path operator/(const Path& lhs, const C* rhs)
	{
		Path res(lhs);
		res.Append(StringView(rhs));
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, const C* rhs)
	{
		lhs.Append(StringView(rhs));
		return Move(lhs);
	}

	NH_NODISCARD friend Path operator/(const Path& lhs, WStringView rhs)
	{
		Path res(lhs);
		res.Append(rhs);
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, WStringView rhs)
	{
		lhs.Append(rhs);
		return Move(lhs);
	}

	NH_NODISCARD friend Path operator/(const Path& lhs, const WString& rhs)
	{
		Path res(lhs);
		res.Append(rhs.View());
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, const WString& rhs)
	{
		lhs.Append(rhs.View());
		return Move(lhs);
	}

	NH_NODISCARD friend Path operator/(const Path& lhs, const CW* rhs)
	{
		Path res(lhs);
		res.Append(WStringView(rhs));
		return res;
	}

	NH_NODISCARD friend Path operator/(Path&& lhs, const CW* rhs)
	{
		lhs.Append(WStringView(rhs));
		return Move(lhs);
	}

	NH_NODISCARD StringView RootNameView() const noexcept
	{
		const StringView v = path.View();
		const U64 len = v.Size();

		if (len >= 2 && Alphabetic(v[0]) && v[1] == ':')
		{
			return v.SubString(0, 2);
		}

		if (len >= 3 && IsSeparator(v[0]) && IsSeparator(v[1]) && !IsSeparator(v[2]))
		{
			U64 end = 2;
			while (end < len && !IsSeparator(v[end])) { ++end; }
			return v.SubString(0, end);
		}

		return {};
	}

	NH_NODISCARD StringView RootDirectoryView() const noexcept
	{
		const U64 rnLen = RootNameView().Size();
		const StringView v = path.View();
		if (rnLen < v.Size() && IsSeparator(v[rnLen]))
		{
			return v.SubString(rnLen, 1);
		}
		return {};
	}

	NH_NODISCARD StringView RootPathView() const noexcept
	{
		const U64 rnLen = RootNameView().Size();
		const U64 rdLen = RootDirectoryView().Size();
		return path.View().SubString(0, rnLen + rdLen);
	}

	NH_NODISCARD StringView RelativePathView() const noexcept
	{
		const U64 rootLen = RootPathView().Size();
		const StringView v = path.View();
		U64 pos = rootLen;
		while (pos < v.Size() && IsSeparator(v[pos])) { ++pos; }
		return v.SubString(pos);
	}

	NH_NODISCARD StringView FilenameView() const noexcept
	{
		const StringView v = path.View();
		const U64 rootLen = RootPathView().Size();
		if (v.Size() <= rootLen) { return {}; }
		if (IsSeparator(v.Back())) { return {}; }

		U64 i = v.Size();
		while (i > rootLen && !IsSeparator(v[i - 1])) { --i; }
		return v.SubString(i);
	}

	NH_NODISCARD StringView StemView() const noexcept
	{
		const StringView fn = FilenameView();
		if (fn.Empty() || fn == "." || fn == "..") { return fn; }

		const U64 dot = fn.FindLast('.');
		if (dot == StringView::Npos || dot == 0) { return fn; }
		return fn.SubString(0, dot);
	}

	NH_NODISCARD StringView ExtensionView() const noexcept
	{
		const StringView fn = FilenameView();
		if (fn.Empty() || fn == "." || fn == "..") { return {}; }

		const U64 dot = fn.FindLast('.');
		if (dot == StringView::Npos || dot == 0) { return {}; }
		return fn.SubString(dot);
	}

	NH_NODISCARD StringView ParentPathView() const noexcept
	{
		const StringView v = path.View();
		const U64 rootLen = RootPathView().Size();
		if (v.Size() <= rootLen) { return v; }

		U64 end = v.Size();
		if (IsSeparator(v[end - 1]))
		{
			while (end > rootLen && IsSeparator(v[end - 1])) { --end; }
			return v.SubString(0, end);
		}

		while (end > rootLen && !IsSeparator(v[end - 1])) { --end; }
		while (end > rootLen && IsSeparator(v[end - 1])) { --end; }
		return v.SubString(0, end);
	}

	NH_NODISCARD Path RootName() const { return Path(RootNameView()); }
	NH_NODISCARD Path RootDirectory() const { return Path(RootDirectoryView()); }
	NH_NODISCARD Path RootPath() const { return Path(RootPathView()); }
	NH_NODISCARD Path RelativePath() const { return Path(RelativePathView()); }
	NH_NODISCARD Path ParentPath() const { return Path(ParentPathView()); }
	NH_NODISCARD Path Filename() const { return Path(FilenameView()); }
	NH_NODISCARD Path Stem() const { return Path(StemView()); }
	NH_NODISCARD Path Extension() const { return Path(ExtensionView()); }

	NH_NODISCARD bool HasRootName() const noexcept { return !RootNameView().Empty(); }
	NH_NODISCARD bool HasRootDirectory() const noexcept { return !RootDirectoryView().Empty(); }
	NH_NODISCARD bool HasRootPath() const noexcept { return !RootPathView().Empty(); }
	NH_NODISCARD bool HasRelativePath() const noexcept { return !RelativePathView().Empty(); }
	NH_NODISCARD bool HasParentPath() const noexcept { return !ParentPathView().Empty(); }
	NH_NODISCARD bool HasFilename() const noexcept { return !FilenameView().Empty(); }
	NH_NODISCARD bool HasStem() const noexcept { return !StemView().Empty(); }
	NH_NODISCARD bool HasExtension() const noexcept { return !ExtensionView().Empty(); }

	NH_NODISCARD bool IsAbsolute() const noexcept
	{
#ifdef NH_PLATFORM_WINDOWS
		return HasRootName() && HasRootDirectory();
#else
		return HasRootDirectory();
#endif
	}

	NH_NODISCARD bool IsRelative() const noexcept { return !IsAbsolute(); }

	Path& ReplaceFilename(const Path& replacement)
	{
		const StringView fn = FilenameView();
		if (!fn.Empty())
		{
			path.Resize(path.Size() - fn.Size());
		}
		return Append(replacement);
	}

	Path& ReplaceExtension(const Path& replacement = {})
	{
		const StringView ext = ExtensionView();
		if (!ext.Empty())
		{
			path.Resize(path.Size() - ext.Size());
		}
		if (!replacement.Empty())
		{
			if (replacement.View().Front() != '.')
			{
				path.Push('.');
			}
			path.AppendRaw(replacement.View());
		}
		return *this;
	}

	NH_NODISCARD Path Normalize() const
	{
		if (Empty()) { return {}; }

		const StringView v = path.View();
		const StringView rootName = RootNameView();
		const bool hasRootDir = HasRootDirectory();
		const bool trailingSep = IsSeparator(v.Back());

		U64 pos = rootName.Size();
		while (pos < v.Size() && IsSeparator(v[pos])) { ++pos; }

		Vector<StringView> segments;
		bool endedWithDot = false;

		while (pos < v.Size())
		{
			U64 start = pos;
			while (pos < v.Size() && !IsSeparator(v[pos])) { ++pos; }
			const StringView seg = v.SubString(start, pos - start);
			while (pos < v.Size() && IsSeparator(v[pos])) { ++pos; }

			if (seg == ".")
			{
				endedWithDot = true;
				continue;
			}
			endedWithDot = false;

			if (seg == "..")
			{
				if (!segments.Empty() && segments.Back() != "..")
				{
					segments.Pop();
				}
				else if (!hasRootDir)
				{
					segments.Push(seg);
				}
			}
			else if (!seg.Empty())
			{
				segments.Push(seg);
			}
		}

		String result;
		result.Reserve(v.Size());

		if (!rootName.Empty())
		{
			for (C ch : rootName)
			{
				result.Push(IsSeparator(ch) ? GenericSeparator : ch);
			}
		}
		if (hasRootDir)
		{
			result.Push(GenericSeparator);
		}

		for (U64 i = 0; i < segments.Size(); ++i)
		{
			if (i > 0) { result.Push(GenericSeparator); }
			result.AppendRaw(segments[i]);
		}

		if (result.Empty())
		{
			result.Push('.');
		}
		else if ((trailingSep || endedWithDot) && !segments.Empty() && segments.Back() != ".." && !IsSeparator(result.Back()))
		{
			result.Push(GenericSeparator);
		}

		return Path(Move(result));
	}

	NH_NODISCARD Path StripTrailingSeparators() const
	{
		Path p = Normalize();
		const U64 rootLen = p.RootPathView().Size();
		while (p.path.Size() > rootLen && IsSeparator(p.path.Back()))
		{
			p.path.Pop();
		}
		return p;
	}

	Path& MakePreferred() noexcept
	{
		const U64 len = path.Size();
		C* buf = path.Data();
		for (U64 i = 0; i < len; ++i)
		{
			if (IsSeparator(buf[i])) { buf[i] = PreferredSeparator; }
		}
		return *this;
	}

	Path& MakeGeneric() noexcept
	{
		const U64 len = path.Size();
		C* buf = path.Data();
		for (U64 i = 0; i < len; ++i)
		{
			if (buf[i] == '\\') { buf[i] = GenericSeparator; }
		}
		return *this;
	}

	NH_NODISCARD Path Preferred() const
	{
		Path copy(*this);
		copy.MakePreferred();
		return copy;
	}

	NH_NODISCARD Path Generic() const
	{
		Path copy(*this);
		copy.MakeGeneric();
		return copy;
	}

	NH_NODISCARD Vector<StringView> Parts() const
	{
		Vector<StringView> parts;
		const StringView v = path.View();
		const StringView rn = RootNameView();
		const StringView rd = RootDirectoryView();

		if (!rn.Empty()) { parts.Push(rn); }
		if (!rd.Empty()) { parts.Push(rd); }

		U64 pos = rn.Size() + rd.Size();
		while (pos < v.Size() && IsSeparator(v[pos])) { ++pos; }

		while (pos < v.Size())
		{
			U64 start = pos;
			while (pos < v.Size() && !IsSeparator(v[pos])) { ++pos; }
			if (pos > start)
			{
				parts.Push(v.SubString(start, pos - start));
			}
			while (pos < v.Size() && IsSeparator(v[pos])) { ++pos; }
		}

		return parts;
	}

	NH_NODISCARD bool StartsWith(const Path& prefix) const
	{
		const Path normThis = StripTrailingSeparators();
		const Path normPrefix = prefix.StripTrailingSeparators();

		const Vector<StringView> myParts = normThis.Parts();
		const Vector<StringView> preParts = normPrefix.Parts();

		if (preParts.Size() > myParts.Size()) { return false; }

		for (U64 i = 0; i < preParts.Size(); ++i)
		{
			if (!SegmentsEqual(myParts[i], preParts[i])) { return false; }
		}
		return true;
	}

	NH_NODISCARD Path LexicallyRelative(const Path& base) const
	{
		const Path normSelf = StripTrailingSeparators();
		const Path normBase = base.StripTrailingSeparators();

		if (!RootNamesEqual(normSelf.RootNameView(), normBase.RootNameView()) ||
			normSelf.IsAbsolute() != normBase.IsAbsolute() ||
			(!normSelf.HasRootDirectory() && normBase.HasRootDirectory()))
		{
			return {};
		}

		const Vector<StringView> selfParts = normSelf.Parts();
		const Vector<StringView> baseParts = normBase.Parts();

		U64 common = 0;
		const U64 minCount = selfParts.Size() < baseParts.Size() ? selfParts.Size() : baseParts.Size();
		while (common < minCount && SegmentsEqual(selfParts[common], baseParts[common]))
		{
			++common;
		}

		I64 upCount = 0;
		for (U64 i = common; i < baseParts.Size(); ++i)
		{
			if (baseParts[i] == "..") { --upCount; }
			else if (baseParts[i] != ".") { ++upCount; }
		}

		if (upCount < 0) { return {}; }

		String result;
		auto pushSeg = [&](StringView seg)
		{
			if (!result.Empty()) { result.Push(GenericSeparator); }
			result.AppendRaw(seg);
		};

		for (I64 i = 0; i < upCount; ++i)
		{
			pushSeg("..");
		}

		for (U64 i = common; i < selfParts.Size(); ++i)
		{
			pushSeg(selfParts[i]);
		}

		if (result.Empty()) { return Path("."); }
		return Path(Move(result));
	}

	NH_NODISCARD const String& Str() const noexcept { return path; }
	NH_NODISCARD const String& ToString() const noexcept { return path; }

	NH_NODISCARD String GenericString() const
	{
		String out(path);
		C* buf = out.Data();
		const U64 len = out.Size();
		for (U64 i = 0; i < len; ++i)
		{
			if (buf[i] == '\\') { buf[i] = GenericSeparator; }
		}
		return out;
	}

	NH_NODISCARD WString ToWide() const
	{
		return ConvertString<CW>(path.View());
	}

	NH_NODISCARD StringView View() const noexcept { return path.View(); }
	NH_NODISCARD const C* CStr() const noexcept { return path.CStr(); }
	NH_NODISCARD const C* Data() const noexcept { return path.Data(); }
	NH_NODISCARD U64 Size() const noexcept { return path.Size(); }
	NH_NODISCARD bool Empty() const noexcept { return path.Empty(); }
	void Clear() noexcept { path.Clear(); }
	void Destroy() noexcept { path.Destroy(); }

	NH_NODISCARD explicit operator bool() const noexcept { return !path.Empty(); }

	NH_NODISCARD bool Exists() const { return FileSystem::Exists(*this); }
	NH_NODISCARD bool IsFile() const { return FileSystem::IsFile(*this); }
	NH_NODISCARD bool IsDirectory() const { return FileSystem::IsDirectory(*this); }
	NH_NODISCARD U64 FileSize() const { return FileSystem::FileSize(*this); }
	NH_NODISCARD U64 LastWriteTime() const { return FileSystem::LastWriteTime(*this); }

	NH_NODISCARD U64 Hash() const noexcept { return path.Hash(); }

	NH_NODISCARD friend bool operator==(const Path& lhs, const Path& rhs) noexcept
	{
		return lhs.path == rhs.path;
	}

	NH_NODISCARD friend bool operator==(const Path& lhs, StringView rhs) noexcept
	{
		return lhs.path == rhs;
	}

	NH_NODISCARD friend bool operator==(const Path& lhs, const String& rhs) noexcept
	{
		return lhs.path == rhs;
	}

	NH_NODISCARD friend bool operator==(const Path& lhs, const C* rhs) noexcept
	{
		return lhs.path == rhs;
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const Path& lhs, const Path& rhs) noexcept
	{
		return lhs.path <=> rhs.path;
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const Path& lhs, StringView rhs) noexcept
	{
		return lhs.path <=> rhs;
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const Path& lhs, const String& rhs) noexcept
	{
		return lhs.path <=> rhs;
	}

	NH_NODISCARD friend std::strong_ordering operator<=>(const Path& lhs, const C* rhs) noexcept
	{
		return lhs.path <=> rhs;
	}

private:
	NH_NODISCARD bool IsRootNameOnly() const noexcept
	{
		const U64 rnLen = RootNameView().Size();
		return rnLen > 0 && rnLen == path.Size();
	}

	NH_NODISCARD static bool RootNamesEqual(StringView a, StringView b) noexcept
	{
#ifdef NH_PLATFORM_WINDOWS
		return a.EqualsCI(b);
#else
		return a.Equals(b);
#endif
	}

	NH_NODISCARD static bool SegmentsEqual(StringView a, StringView b) noexcept
	{
		if (a.Size() == 1 && b.Size() == 1 && IsSeparator(a[0]) && IsSeparator(b[0]))
		{
			return true;
		}
#ifdef NH_PLATFORM_WINDOWS
		return a.EqualsCI(b);
#else
		return a.Equals(b);
#endif
	}

	String path;
};

struct DirectoryEntry
{
	Path path;
	U64 fileSize = 0;
	U64 lastWriteTime = 0;
	bool isDirectory = false;
	bool isRegularFile = false;
};

template <Character Ch>
struct StringFormatter<Path, Ch>
{
	static U64 EstimateLength(const Path& p, const FormatSpec& spec) noexcept
	{
		const U64 len = p.Size();
		return len > spec.width ? len : static_cast<U64>(spec.width);
	}

	static void FormatTo(StringBase<Ch>& out, const Path& p, const FormatSpec& spec)
	{
		StringDetail::AppendTranscoded(out, p.Data(), p.Size(), spec);
	}
};
