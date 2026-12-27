#include "Buffer.hpp"

#include "Renderer.hpp"

#include "vma/vk_mem_alloc.h"

#include <string.h>

void Buffer::Write(const void* data, U64 dataSize, U64 offset)
{
	if (mappedData)
	{
		memcpy(static_cast<U8*>(mappedData) + offset, data, dataSize);
	}

	vmaFlushAllocation(Renderer::vmaAllocator, allocation, offset, dataSize);
}