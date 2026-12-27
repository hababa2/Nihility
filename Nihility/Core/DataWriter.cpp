#include "DataWriter.hpp"

#include <cstring>

void DataWriter::Write(const void* data, U64 size)
{
	if (!data || size == 0) { return; }
	U64 oldSize = buffer.Size();
	buffer.Resize(oldSize + size);
	std::memcpy(buffer.Data() + oldSize, data, size);
}

void DataWriter::Append(const DataWriter& other)
{
	buffer.Merge(other.buffer);
}

const U8* DataWriter::Data() const
{
	return buffer.Data();
}

U64 DataWriter::Size() const
{
	return buffer.Size();
}