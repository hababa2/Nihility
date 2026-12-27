#include "Font.hpp"

#include "stb/stb_truetype.h"

#include "msdfgen/msdfgen.h"

void Font::LoadData(stbtt_fontinfo* info, U8 size)
{
	glyphSize = size;

	scale = stbtt_ScaleForMappingEmToPixels(info, (F32)glyphSize);
}

msdfgen::Shape Font::LoadGlyph(stbtt_fontinfo* info, C codepoint, F32* bitmap, Hashmap<I32, C>& glyphToCodepoint)
{
	msdfgen::Shape shape;

	Glyph& glyph = glyphs[codepoint - 32];

	I32 index = stbtt_FindGlyphIndex(info, codepoint);
	glyphToCodepoint.Insert(index, static_cast<C>(codepoint - 32));

	I32 advance, leftBearing;
	stbtt_GetGlyphHMetrics(info, index, &advance, &leftBearing);
	glyph.advance = advance * scale;

	I32 x0, y0, x1, y1;
	stbtt_GetGlyphBox(info, index, &x0, &y0, &x1, &y1);

	F32 translateX = glyphSize * 0.5f - ((x1 - x0) * scale) * 0.5f - x0 * scale;
	F32 translateY = glyphSize * 0.5f - ((y1 - y0) * scale) * 0.5f - y0 * scale;

	glyph.x = translateX;
	glyph.y = translateY;

	stbtt_vertex* verts;
	I32 vertexCount = stbtt_GetGlyphShape(info, index, &verts);

	I32 contourCount = 0;
	for (I32 i = 0; i < vertexCount; ++i)
	{
		if (verts[i].type == STBTT_vmove) { ++contourCount; }
	}

	if (contourCount == 0)
	{
		if (verts) { stbtt_FreeShape(info, verts); }
		return shape;
	}

	Indices* contours;
	Memory::Allocate(&contours, contourCount);

	I32 j = 0;
	for (I32 i = 0; i <= vertexCount; ++i)
	{
		if (verts[i].type == STBTT_vmove)
		{
			if (i > 0)
			{
				contours[j].end = i;
				++j;
			}

			contours[j].start = i;
		}
		else if (i >= vertexCount) { contours[j].end = i; }
	}

	msdfgen::Vector2 initial = { 0, 0 };

	for (I32 i = 0; i < contourCount; ++i)
	{
		msdfgen::Contour& contour = shape.addContour();

		for (U32 j = contours[i].start; j < contours[i].end; ++j)
		{
			stbtt_vertex* v = &verts[j];

			switch (v->type)
			{
			case STBTT_vmove: { initial = { v->x * scale, v->y * scale }; } break;
			case STBTT_vline: {
				msdfgen::Vector2 p = { v->x * scale, v->y * scale };

				contour.addEdge(msdfgen::EdgeHolder(initial, p));

				initial = p;
			} break;
			case STBTT_vcurve: {
				msdfgen::Vector2 p = { v->x * scale, v->y * scale };
				msdfgen::Vector2 c = { v->cx * scale, v->cy * scale };

				if ((initial.x == c.x && initial.y == c.y) || (c.x == p.x && c.y == p.y)) { c = (initial + p) * 0.5f; }

				contour.addEdge(msdfgen::EdgeHolder(initial, c, p));

				initial = p;
			} break;
			case STBTT_vcubic: {
				msdfgen::Vector2 p = { v->x * scale, v->y * scale };
				msdfgen::Vector2 c = { v->cx * scale, v->cy * scale };
				msdfgen::Vector2 c1 = { v->cx1 * scale, v->cy1 * scale };

				contour.addEdge(msdfgen::EdgeHolder(initial, c, c1, p));

				initial = p;
			} break;
			}
		}
	}

	stbtt_FreeShape(info, verts);
	Memory::Free(&contours);

	return shape;
}

void Font::CreateKerning(stbtt_fontinfo* info, Hashmap<I32, C>& glyphToCodepoint)
{
	I32 length = stbtt_GetKerningTableLength(info);
	if (length <= 0) { return; }

	stbtt_kerningentry* kerningTable = nullptr;
	Memory::Allocate(&kerningTable, length);

	stbtt_GetKerningTable(info, kerningTable, length);

	for (I32 i = 0; i < length; ++i)
	{
		const stbtt_kerningentry& entry = kerningTable[i];

		const C* cp1 = glyphToCodepoint.Get(entry.glyph1);
		if (!cp1) { continue; }
		U8 idx1 = static_cast<U8>(*cp1);
		if (idx1 >= 96) { continue; }

		const C* cp2 = glyphToCodepoint.Get(entry.glyph2);
		if (!cp2) { continue; }
		U8 idx2 = static_cast<U8>(*cp2);
		if (idx2 >= 96) { continue; }

		C ch2 = static_cast<C>(idx2 + 32);
		if (ch2 >= '0' && ch2 <= '9') { continue; }

		glyphs[idx1].kerning[idx2] = static_cast<F32>(entry.advance) * scale;
	}

	Memory::Free(&kerningTable);
}