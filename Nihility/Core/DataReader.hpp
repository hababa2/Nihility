#pragma once

#include "Defines.hpp"

#include "Containers.hpp"

struct FileData;

struct NH_API DataReader
{
	DataReader(void* buffer, U64 size);
	DataReader(FileData& data);

	template<class Type> U64 Read(Type& value);
	template<typename Ch> U64 Read(StringBase<Ch>& value);
	U64 Read(void* buffer, U64 size);

	template<typename Ch = C>
	StringBase<Ch> ReadString();

	template<typename Ch = C>
	StringBase<Ch> ReadLine();

	void Reset();
	void Seek(I64 offset);
	void SeekFromStart(I64 offset);

	U8* Data();
	U8* Data() const;
	U8* Pointer() const;
	U64 Position() const;
	I64 Size();

private:
	U8* data;
	U8* pointer;
	U64 size;
};

template<class Type>
inline U64 DataReader::Read(Type& value)
{
	return Read(&value, sizeof(Type));
}

template<typename Ch>
inline U64 DataReader::Read(StringBase<Ch>& value)
{
	U64 startPos = Position();
	value = ReadString<Ch>();
	return Position() - startPos;
}

template<typename Ch>
inline StringBase<Ch> DataReader::ReadString()
{
	StringBase<Ch> str((Ch*)pointer);
	pointer += (str.Size() + 1) * sizeof(Ch);

	return str;
}

template<typename Ch>
inline StringBase<Ch> DataReader::ReadLine()
{
	Ch* it = (Ch*)pointer;

	while (static_cast<U64>((U8*)it - data) < size && *it != '\n' && *it != '\r') { ++it; }

	StringBase<Ch> str((Ch*)pointer, static_cast<U64>(it - (Ch*)pointer));
	pointer = (U8*)(it + 1);

	return str;
}