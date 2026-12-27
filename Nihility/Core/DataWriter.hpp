#pragma once

#include "Defines.hpp"

#include "Core/Containers.hpp"

struct NH_API DataWriter
{
public:
	template<typename T>
	void Write(const T& data);
	template<typename Ch>
	void Write(const StringBase<Ch>& str);
	void Write(const void* data, U64 size);
	void Append(const DataWriter& other);

	const U8* Data() const;
	U64 Size() const;

private:
	Vector<U8> buffer;
};

template<typename T>
inline void DataWriter::Write(const T& data)
{
	Write(&data, sizeof(T));
}

template<typename Ch>
inline void DataWriter::Write(const StringBase<Ch>& str)
{
	U64 length = (str.Size() + 1) * sizeof(Ch);
	Write(str.Data(), length);
}